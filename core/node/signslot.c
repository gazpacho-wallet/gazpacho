/* The signing engine in the composite (docs/notes/composite-node.md P4.3):
 * core/signing's engine behind the composite's engine interface (area Round,
 * 0x0002), with the hooks the composite fills.
 *
 *   KEYS (2.5, 12.2). The key hook finds a scope's (epoch, index) in its slot,
 *   or, for a lobby that has ended, in the table of keyed scopes the node part
 *   keeps (np.keyed). The contribution key is the slot's (a member) or the
 *   host's long-term key; the factory key is the pair's second. Under AT_JOIN
 *   a member's factory key exists only while its lobby's gate is open: it is
 *   derived when the person readies with the passphrase, bound to the values
 *   digest the person readied for, and wiped when the gate closes. The hook
 *   gives it only for a round whose frozen terms digest is that digest.
 *
 *   THE BUILDER (9.2, 13). A member checks a proposal only against what its
 *   lobby accepted (gz_lobby_member_accepted): a check it did not answer, a
 *   withdrawn, unchosen or spent one is ignored, unanswered. Then the
 *   safe-to-sign checks (gz_tree_member_check, with the imported builder the
 *   program plugs in) against the lobby's stored terms and the member's own
 *   limits. The host builds the round it proposes from the lobby's terms
 *   (gz_tree_params, gz_tree_build), the same rules its members check. A
 *   round saved at a start is rebuilt from the proposal and the lobby's terms
 *   alone (no time or tip checks).
 *
 *   OUTCOMES (9.3, rule 2). The engine reports right after its own save; the
 *   outcome reaches the slot's lobby at once, inside the same call, so that
 *   the lobby's save joins the engine's batch by adjacency. When the lobby is
 *   the one calling (a refused begin, a member that left), the outcome waits
 *   in a small queue and is given in a bracket of its own as soon as that
 *   call has returned (gz_sg_drain): no engine is entered from its own hook
 *   (U1).
 *
 *   THE FUNDING PLAN (P4.6). The host's funding transaction is the funding
 *   engine's plan of the attempt (fundslot.c, 9.2 step 1), through the
 *   program's wallet port. Only a test-build node with no wallet port keeps
 *   the old stand-in: one made-up input named by the scope, the check and
 *   the attempt, never broadcast.
 *
 * THE ENGINE RULE. Nothing here returns an error for what a peer, the key
 * port, the person or the chain can cause: a builder refusal is a refusal, a
 * key the port does not give is no key, an outcome for a lobby that has ended
 * is counted and dropped. */
#include "gazpacho/rules.h"
#include "internal.h"
#include <stdint.h>
#include <string.h>

static void sg_join_saves(gz_node_t *c, gz_action_list_t *out, size_t from);
static int sg_tree(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t);
static int sg_exit_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34]);
#ifdef GZ_SOLO_TEST_BUILD
static gz_zb_why_t sg_build_in_solo(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p,
                                    gz_tree_params_t *prm, gz_tree_build_in_t *bi);
#endif

/* ---- small helpers -------------------------------------------------------- */

static int sg_same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static void sg_wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

static const gz_tree_crypto_t *sg_crypto(const gz_node_t *c) { return (const gz_tree_crypto_t *)c->cfg.tree_crypto; }

static void put_hex4(char *p, size_t cap, size_t *at, const uint8_t *b)
{
    static const char H[] = "0123456789abcdef";
    for (int i = 0; i < 4 && *at + 2 < cap; i++) {
        p[(*at)++] = H[b[i] >> 4];
        p[(*at)++] = H[b[i] & 15];
    }
    p[*at] = 0;
}

static void put_txt(char *p, size_t cap, size_t *at, const char *s)
{
    while (*s && *at + 1 < cap) p[(*at)++] = *s++;
    p[*at] = 0;
}

static void put_num(char *p, size_t cap, size_t *at, uint64_t v)
{
    char d[24];
    int n = 0;
    do {
        d[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n > 0 && *at + 1 < cap) p[(*at)++] = d[--n];
    p[*at] = 0;
}

/* A log line: "<what> scope=<4 bytes> check=<4 bytes> <k>=<v> [<k2>=<v2>]". */
static gz_status_t sg_line(gz_node_t *c, gz_action_list_t *out, const char *what, const uint8_t *scope,
                           const uint8_t *check, const char *k, uint64_t v, const char *k2, uint64_t v2)
{
    char t[160];
    size_t at = 0;
    t[0] = 0;
    put_txt(t, sizeof t, &at, what);
    put_txt(t, sizeof t, &at, " scope=");
    put_hex4(t, sizeof t, &at, scope);
    if (check) {
        put_txt(t, sizeof t, &at, " check=");
        put_hex4(t, sizeof t, &at, check);
    }
    if (k) {
        put_txt(t, sizeof t, &at, k);
        put_num(t, sizeof t, &at, v);
    }
    if (k2) {
        put_txt(t, sizeof t, &at, k2);
        put_num(t, sizeof t, &at, v2);
    }
    return np_log(c, out, t);
}

/* The slot whose lobby has this scope, Open, or -1. */
static int sg_slot(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    return i >= 0 && c->slots[i].kind == SLOT_KIND_LOBBY && c->slots[i].state == SLOT_OPEN ? i : -1;
}

/* ---- keyed scopes (ended lobbies whose rounds may still need their keys) -- */

void gz_sg_keyed_add(gz_node_t *c, const slot_t *s)
{
    np_keyed_t *k = NULL;
    for (int i = 0; i < NP_MAX_ENDED; i++) {
        np_keyed_t *e = &c->np.keyed[i];
        if (e->used && sg_same(e->scope, s->scope, 32)) { k = e; break; }
        if (!e->used) { if (!k || k->used) k = e; continue; }
        if (!k || (k->used && e->seq < k->seq)) k = e;
    }
    memset(k, 0, sizeof *k);
    k->used = 1;
    k->seq = ++c->np.keyed_seq;
    k->host = s->host;
    memcpy(k->scope, s->scope, 32);
    k->epoch = s->key_epoch;
    k->index = s->key_index;
}

/* The scope's keys: (host, epoch, index), and its slot if Open (-1 if not). 0 if the node knows none. */
static int sg_scope_keys(const gz_node_t *c, const uint8_t scope[32], int *host, uint32_t *epoch, uint32_t *index, int *slot)
{
    int i = sg_slot(c, scope);
    *slot = i;
    if (i >= 0) {
        *host = c->slots[i].host; *epoch = c->slots[i].key_epoch; *index = c->slots[i].key_index;
        return 1;
    }
    for (int k = 0; k < NP_MAX_ENDED; k++) {
        const np_keyed_t *e = &c->np.keyed[k];
        if (!e->used || !sg_same(e->scope, scope, 32)) continue;
        *host = e->host; *epoch = e->epoch; *index = e->index;
        return 1;
    }
    return 0;
}

/* ---- the engine's hooks ------------------------------------------------------- */

/* Whether this node gives a key of (host, epoch) at all, the key hook and the round signer alike: its own
 * role, and BD2's epoch rules. */
static int sg_keys_given(const gz_node_t *c, int host, uint32_t epoch)
{
    if (host != (c->cfg.host != 0)) return 0;
    /* BD2 (review A of #98, M1; review A of #115, H1): a member's keys of an older epoch than the node's are
     * never given, for a slot or an ended lobby's entry alike: nothing is derived under a saved epoch that a
     * restore has replaced. The host's are not of this rule (its key is its long-term one). */
    if (!host) {
        if (!c->loaded) {
            /* While the journal loads, the node's epoch is the one of the records walked so far, which a later
             * restore batch has replaced: only the journal's final epoch counts (found before the walk), and
             * a restored journal's keys are all of an epoch its restore batch, not yet run, replaces. */
            if (c->restored || epoch != c->load_epoch) return 0;                       /* RULE-NODE:KEYS_LOAD_EPOCH */
        } else if (epoch != (c->np.have_epoch ? c->np.epoch : 0)) {
            return 0;                                                                  /* RULE-NODE:KEYS_CURRENT_EPOCH */
        }
        /* ... and none before the restore batch has drawn the new epoch. */
        if (c->restored && !c->resume_restore_done) return 0;                          /* RULE-NODE:KEYS_NOT_BEFORE_RESTORE */
    }
    return 1;
}

/* AT_JOIN (composite-node.md 12.2): a member's factory key only while its lobby's gate is open for exactly
 * the round's terms digest, the one the person's ready opened it for. */
static int sg_gate_ok(const gz_node_t *c, int slot, const uint8_t *terms_digest)
{
    const slot_t *s = slot >= 0 ? &c->slots[slot] : NULL;
    return s && s->gate_have && terms_digest && sg_same(terms_digest, s->gate_digest, 32);
}

/* BD5 (messages.md 6.4, signing-round.md 2): a member's factory key derived now must be the seat's saved
 * one (seat_key). A different one (another seed or passphrase than at the first ready) gives no key: the
 * engine aborts with reason 12 before any nonce, the lobby keeps the seat (a Retry), and the person is told
 * plainly, once per derivation. 1 if `pub` may be used. */
static int sg_bd5(gz_node_t *c, int slot, const uint8_t scope[32], const uint8_t pub[33])
{
    if (slot < 0 || !c->slots[slot].lobby.m.seat_key_saved) return 1;
    if (sg_same(pub, c->slots[slot].lobby.m.factory_key, 33)) return 1;                /* RULE-NODE:BD5_SEAT_KEY */
    c->slots[slot].bd5_mismatch = 1;              /* the seat is unreadied after this step (B of #98, L-2) */
    if (c->sg_out && c->sg_line_st == GZ_OK)
        c->sg_line_st = sg_line(c, c->sg_out, "attention factory-key-mismatch", scope, NULL, " reason=", 12, NULL, 0);
    return 0;
}

/* THE KEY HOOK. With the round signer set (gz_node_config_t.round_signer), the engine asks it for
 * cooperative-close rounds only (signing.h, close_on_keys): INTERIM until A1b moves the close to the
 * signer and this hook goes (D-s1a1b-13); and for the contribution key of the ack of a creation round
 * read back at a start after its partials went out (rebuilt_ack_on_keys): INTERIM until A4
 * (D-s1a1b-19). The hook itself then gives a factory key only for a scope with a close basis. Without
 * one, for every round (tests, the simulator). */
int gz_sg_keys(void *ctx, const uint8_t scope[32], const uint8_t *terms_digest, secp256k1_keypair *f,
               secp256k1_keypair *kc)
{
    gz_node_t *c = ctx;
    const secp256k1_context *secp = c->cfg.secp;
    uint8_t sec[32];
    uint32_t epoch, index;
    int host, slot, ok = 1;
    if (!sg_scope_keys(c, scope, &host, &epoch, &index, &slot)) {
        /* a close of a factory whose lobby has left memory: the keys its basis names (closeslot.c) */
        slot = -1;
        if (!gz_cl_scope_keys(c, scope, &host, &epoch, &index)) return 0;
    }
    if (!sg_keys_given(c, host, epoch)) return 0;
    /* With the round signer set, a factory key only for a scope with a close basis (the cooperative close, until
     * A1b): a creation round's factory key is the signer's alone, whatever the engine's routing asks (defence in
     * depth; review A of #329, L1). The rebuilt ack (D-s1a1b-19) takes the contribution key only. */
    if (f && c->cfg.round_signer.open) {
        int bh;
        uint32_t be, bi;
        if (!gz_cl_scope_keys(c, scope, &bh, &be, &bi)) return 0;                      /* RULE-NODE:HOOK_FACTORY_CLOSE_ONLY */
    }
    if (kc) {
        /* the host's long-term key, or the member's contribution key of the lobby */
        int got = host ? (c->cfg.keys.host_secret && c->cfg.keys.host_secret(c->cfg.keys.ctx, sec) == 1)
                       : (c->cfg.keys.secret && c->cfg.keys.secret(c->cfg.keys.ctx, epoch, index, sec) == 1);
        ok = got && secp256k1_keypair_create(secp, kc, sec);
        sg_wipe(sec, sizeof sec);
    }
    if (ok && f) {
        if (!host && c->cfg.member_signing == GZ_MEMBER_SIGNING_AT_JOIN) {
            /* AT_JOIN: only the scoped secret the person's ready made, and only for its digest. */
            ok = sg_gate_ok(c, slot, terms_digest) &&                                    /* RULE-NODE:AT_JOIN_SCOPED */
                 secp256k1_keypair_create(secp, f, c->slots[slot].gate_secret);
        } else {
            ok = c->cfg.keys.secret && c->cfg.keys.secret(c->cfg.keys.ctx, epoch, index + 1, sec) == 1 &&
                 secp256k1_keypair_create(secp, f, sec);
            sg_wipe(sec, sizeof sec);
        }
        /* BD5: the seat's saved factory key (sg_bd5) */
        if (ok && !host && slot >= 0 && c->slots[slot].lobby.m.seat_key_saved) {
            secp256k1_pubkey pk;
            uint8_t pub[33];
            size_t pl = sizeof pub;
            ok = secp256k1_keypair_pub(secp, &pk, f) && secp256k1_ec_pubkey_serialize(secp, pub, &pl, &pk, SECP256K1_EC_COMPRESSED) &&
                 sg_bd5(c, slot, scope, pub);
            if (!ok) memset(f, 0, sizeof *f);
        }
    }
    return ok;
}

/* ---- the engine's signer port, filled from the round signer (S1-A A1a part 2, step 2) ---- */

/* The lobby of a creation round's scope (open, or an ended lobby's keyed entry) and its keys, under the same
 * rules as the key hook (sg_keys_given). Never a close's basis (gz_cl_scope_keys): closes stay on the key
 * hook until A1b. */
static int sgp_scope(const gz_node_t *c, const uint8_t scope[32], int *host, uint32_t *epoch, uint32_t *index, int *slot)
{
    return sg_scope_keys(c, scope, host, epoch, index, slot) && sg_keys_given(c, *host, *epoch);   /* RULE-NODE:PORT_KEYS_GIVEN */
}

static int sgp_pubs(void *ctx, const uint8_t scope[32], const uint8_t *terms_digest, uint8_t contribution[33],
                    uint8_t *factory)
{
    gz_node_t *c = ctx;
    const gz_node_round_signer_t *p = &c->cfg.round_signer;
    uint32_t epoch, index;
    int host, slot, ok;
    memset(contribution, 0, 33);
    if (factory) memset(factory, 0, 33);
    if (!sgp_scope(c, scope, &host, &epoch, &index, &slot)) return 0;
    /* AT_JOIN: the factory key only for the terms the person's ready opened the gate for, as the key hook */
    if (factory && !host && c->cfg.member_signing == GZ_MEMBER_SIGNING_AT_JOIN && !sg_gate_ok(c, slot, terms_digest))
        return 0;                                                                      /* RULE-NODE:PORT_AT_JOIN_SCOPED */
    ok = p->pubs(p->ctx, host, epoch, index, scope, contribution, factory) == 1 &&
         (!factory || host || sg_bd5(c, slot, scope, factory));                       /* RULE-NODE:PORT_BD5 */
    if (!ok) {
        memset(contribution, 0, 33);
        if (factory) memset(factory, 0, 33);
    }
    return ok;
}

static int sgp_sign_msg(void *ctx, const uint8_t scope[32], uint16_t kind, const uint8_t *records, size_t len, uint8_t sig[64])
{
    gz_node_t *c = ctx;
    const gz_node_round_signer_t *p = &c->cfg.round_signer;
    uint32_t epoch, index;
    int host, slot;
    memset(sig, 0, 64);
    if (!sgp_scope(c, scope, &host, &epoch, &index, &slot)) return 0;
    if (p->sign_msg(p->ctx, host, epoch, index, scope, kind, records, len, sig) == 1) return 1;
    memset(sig, 0, 64);
    return 0;
}

/* A creation round, opened in the signer with what it checks it against: the lobby's own terms records and
 * signatures (a member's: those its lobby accepted this check and attempt under, the same the member's own
 * checks used), the proposal's bytes and host random value, and a member's tip, conditions and payout index.
 * Refused without its open lobby, or, under AT_JOIN, with the gate closed for the round's terms. */
static int sgp_open(void *ctx, const gz_sign_round_t *r, uint32_t *handle)
{
    gz_node_t *c = ctx;
    const gz_node_round_signer_t *p = &c->cfg.round_signer;
    gz_node_round_open_t in;
    gz_lobby_handoff_t h;
    gz_tree_conditions_t cond;
    gz_rmsg_propose_t *m = &((sg_mem_t *)c->cfg.sign_mem)->open_prop;
    const uint8_t *scope, *recs;
    size_t rl;
    uint16_t kind;
    uint32_t epoch, index;
    int host, slot;
    *handle = 0;
    if (r->def.purpose != GZ_SIGN_PURPOSE_CREATION) return 0;                          /* RULE-NODE:PORT_CREATION_ONLY */
    if (!sgp_scope(c, r->def.outer_digest, &host, &epoch, &index, &slot) || slot < 0) return 0;   /* RULE-NODE:PORT_OPEN_LOBBY */
    if (gz_rmsg_open(r->proposal, r->proposal_len, &kind, &scope, &recs, &rl) != GZ_RMSG_OK || kind != GZ_SIGN_MSG_PROPOSE ||
        gz_rmsg_propose_decode(recs, rl, m) != GZ_RMSG_OK)
        return 0;
    memset(&in, 0, sizeof in);
    in.propose = r->proposal; in.propose_len = r->proposal_len;
    in.def = &r->def;
    in.round_id = r->id;
    in.host_random = m->host_random;
    in.round = r;
    if (host) {
        const gz_lobby_host_t *lh = &c->slots[slot].lobby.h;
        in.outer = lh->outer; in.outer_len = lh->outer_len; in.outer_sig = lh->outer_sig;
        in.current = lh->current; in.current_len = lh->current_len; in.current_sig = lh->current_sig;
    } else {
        const gz_lobby_member_t *lm = &c->slots[slot].lobby.m;
        if (c->cfg.member_signing == GZ_MEMBER_SIGNING_AT_JOIN && !sg_gate_ok(c, slot, r->def.terms_digest))
            return 0;                                                                  /* RULE-NODE:PORT_OPEN_AT_JOIN */
        memset(&h, 0, sizeof h);                      /* never an unset hand-off past this line (review A of #329, L3) */
        if (!gz_lobby_member_accepted(lm, r->check_id, r->attempt, &h)) return 0;     /* RULE-NODE:PORT_OPEN_ACCEPTED */
        gz_node_sign_conditions(&h, &cond);
        in.outer = h.outer; in.outer_len = h.outer_len; in.outer_sig = h.outer_sig;
        in.current = h.current; in.current_len = h.current_len; in.current_sig = h.current_sig;
        in.tip = c->tip;
        in.cond = &cond;
        in.payout_index = lm->payout_index;
    }
    if (p->open(p->ctx, host, epoch, index, r->def.outer_digest, &in, handle) == 1 && *handle) return 1;
    *handle = 0;
    return 0;
}

static int sgp_nonce(void *ctx, uint32_t handle, uint16_t item, uint8_t pubnonce[66], uint8_t attest[64])
{
    const gz_node_round_signer_t *p = &((gz_node_t *)ctx)->cfg.round_signer;
    return p->nonce(p->ctx, handle, item, pubnonce, attest);
}

static int sgp_partial(void *ctx, uint32_t handle, uint16_t item, const uint8_t (*nonces)[66], uint8_t n, uint8_t psig[32])
{
    const gz_node_round_signer_t *p = &((gz_node_t *)ctx)->cfg.round_signer;
    return p->partial(p->ctx, handle, item, nonces, n, psig);
}

static int sgp_final(void *ctx, uint32_t handle, uint16_t item, const uint8_t sig[64])
{
    const gz_node_round_signer_t *p = &((gz_node_t *)ctx)->cfg.round_signer;
    return p->final(p->ctx, handle, item, sig);
}

static void sgp_close(void *ctx, uint32_t handle)
{
    const gz_node_round_signer_t *p = &((gz_node_t *)ctx)->cfg.round_signer;
    p->close(p->ctx, handle);
}

static int sg_guard(void *ctx, gz_record_t *rec)
{
    gz_node_t *c = ctx;
    rec->type = GZ_RECORD_GUARD;
    rec->bytes.data = c->sg_guard;
    rec->bytes.len = np_guard_for_round(c, c->sg_guard);
    return rec->bytes.len != 0;
}

/* Slice 1's conditions for the exit-time checks (safety-rule.md 12). */
static void sg_exit_conditions(gz_tree_conditions_t *cond)
{
    memset(cond, 0, sizeof *cond);
    cond->exit = gz_exit_signet();
    cond->funding_deadline_blocks = 36;
    cond->end_window = 6;
}

/* The member's ack-time check (gz_tree_may_ack) at its tip: 1 to ack, 0 not to, -1 not yet; the depth it
 * judged with into *depth (GZ_SIGN_DEPTH_UNKNOWN when it did not judge). The leaf's
 * depth is the round's own: from its lobby's terms and the member's place in the round, never something a
 * builder left in the slot, which a start does not restore and a second attempt overwrites (review B of
 * PR 52, M1). No tip yet (after a start, before the chain reports): not yet, so that the host's next
 * round_complete is judged (L4). */
int gz_sg_may_ack(void *ctx, const gz_sign_round_t *r, uint32_t *ack_tip, uint8_t *depth)
{
    gz_node_t *c = ctx;
    gz_tree_conditions_t cond;
    gz_tree_params_t prm;
    int i = sg_slot(c, r->def.outer_digest);
    sg_exit_conditions(&cond);
    *ack_tip = c->tip;
    *depth = GZ_SIGN_DEPTH_UNKNOWN;
    if (i < 0) return 0;                    /* no lobby: no ack (Abandoned at its deadline) */
    if (!c->tip) return -1;                 /* RULE-NODE:ACK_WAITS_FOR_TIP */
    const slot_t *s = &c->slots[i];
    if (s->host || !s->lobby.m.have_terms || r->me < 1 || r->me >= r->def.n_participants ||
        gz_tree_params(&s->lobby.m.terms, (uint32_t)r->def.n_participants - 1, &prm) != GZ_TREE_P_OK)
        return 0;
    /* Never refused for room (re-reviews of #137, round 4, ruling 2): the place is checked at the proposal
     * (gz_sg_may_take), and at the ack an Abandoned factory is dropped for it if need be (fundslot.c). */
    /* B9c (d2-open.md 8): the depth the channel's dates were worked out at, saved at R3 with its reservation */
    if (r->def.design2 && !gz_ct_ack_depth(c, r, prm.depth[r->me - 1])) return 0;   /* RULE-NODE:ACK_SAVED_DEPTH */
    *depth = prm.depth[r->me - 1];          /* saved with the ack (round_completed), for after the lobby */
    return gz_tree_may_ack(r->def.end_height, prm.depth[r->me - 1], c->tip, &cond);   /* RULE-NODE:ACK_OWN_DEPTH */
}

/* The watch budget at the proposal and again before the first partial signature (safety-rule.md C7; re-reviews
 * of #137, round 4, ruling 2): a member takes a creation round only while its factory, once acked, will have a
 * place in the funding engine's table, free or held by an Abandoned factory of another lobby none of whose
 * creations is in progress (dropped at the ack, fundslot.c; in progress as the signing engine also knows it,
 * gz_fd_scope_busy: round 5, ruling 1), beyond the places its other creation rounds in flight will take (each
 * round of another lobby Active or Unfinished, which a valid late result can bring back to be acked: round 5,
 * ruling 2; and one of this lobby with partial signatures out). Else
 * refused, reason 129, before any partial signature leaves, and the person told (watch_budget_full, `all`). Only
 * the funding engine's one table is counted; C7's per-host and overall lobby counts come with the v6 code. */
int gz_sg_may_take(void *ctx, const gz_sign_round_t *r)
{
    gz_node_t *c = ctx;
    size_t places, busy = 0;
    int i;
    if (!c->cfg.host && r->def.design2 && gz_op_member_full(c, r->def.outer_digest)) {   /* RULE-NODE:OP_FULL_NOT_TAKEN */
        if ((i = sg_slot(c, r->def.outer_digest)) >= 0) c->sg_touched |= 1u << i;       /* its view: watch_budget_full */
        if (c->sg_out && c->sg_line_st == GZ_OK)
            c->sg_line_st = sg_line(c, c->sg_out, "chan-places-full", r->def.outer_digest, NULL, " places=",
                                    (uint64_t)GZ_NODE_MAX_CHANNELS, NULL, 0);
        return 0;
    }
    if (!c->fund_on || c->cfg.host) return 1;
    places = gz_fund_member_places_if(c->fund, r->def.outer_digest, gz_fd_scope_busy, c);   /* RULE-NODE:BUDGET_PLACES_BUSY */
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *o = &c->sign->rounds[k];
        if (o == r || o->def.purpose != 1) continue;
        if (o->state != GZ_SIGN_ROUND_ACTIVE && o->state != GZ_SIGN_ROUND_UNFINISHED) continue;   /* RULE-NODE:BUDGET_UNFINISHED_IN_FLIGHT */
        if (sg_same(o->def.outer_digest, r->def.outer_digest, 32) && !o->ever_partial) continue;   /* superseded by r */
        busy++;                                                                        /* RULE-NODE:BUDGET_IN_FLIGHT */
    }
    i = sg_slot(c, r->def.outer_digest);
    if (places > busy) {                                                               /* RULE-NODE:BUDGET_PLACE */
        if (i >= 0 && c->slots[i].budget_full) {   /* a place again: its item goes */
            c->slots[i].budget_full = 0;
            c->sg_touched |= 1u << i;
        }
        return 1;
    }
    if (i >= 0) {
        c->slots[i].budget_full = 1;                                                   /* RULE-NODE:BUDGET_FULL_TOLD */
        c->sg_touched |= 1u << i;   /* its view after the step: watch_budget_full */
    }
    if (c->sg_out && c->sg_line_st == GZ_OK)
        c->sg_line_st = sg_line(c, c->sg_out, "watch-budget-full", r->def.outer_digest, NULL, " places=", (uint64_t)places,
                                " busy=", busy);
    return 0;
}

/* A member's leaf depth in round r, worked out as gz_sg_may_ack does: the round's own, from its lobby's
 * terms and the member's place, never a slot's leftover (review B of PR 52, M1). 1 with *depth set, or 0
 * when it cannot be had. For the funding engine's member side (P4.6, F12). */
int gz_sg_own_depth(const gz_node_t *c, const gz_sign_round_t *r, uint8_t *depth)
{
    gz_tree_params_t prm;
    int i = r ? sg_slot(c, r->def.outer_digest) : -1;
    if (i < 0) return 0;
    const slot_t *s = &c->slots[i];
    if (s->host || !s->lobby.m.have_terms || r->me < 1 || r->me >= r->def.n_participants ||
        gz_tree_params(&s->lobby.m.terms, (uint32_t)r->def.n_participants - 1, &prm) != GZ_TREE_P_OK)
        return 0;
    *depth = prm.depth[r->me - 1];
    return 1;
}

static int sg_solo(const gz_tree_t *t) { return t->leaf_form == GZ_TREE_LEAF_FORM_SOLO; }

/* The tree of a proposal this member holds signed: a leaf pair's (sg_tree), or a solo tree's in a build that loads one
 * (gz_ct_solo_held); a design-2 one's payouts in c->sg_d2->ps. 1; 0; or GZ_CT_HELD_TERMS, a solo tree whose figures
 * are not the frozen terms'. */
static int sg_held_tree(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t)
{
    int solo = gz_ct_solo_held(c, o, p, t);
    return solo == GZ_CT_HELD_NOT_SOLO ? sg_tree(c, o, p, t) : solo;
}

/* The last transaction of member m's (from 0) path: its leaf transaction, or in a solo tree the one its channel is an
 * output of (exit.md 3.1a). -1: none. */
static int sg_last(const gz_tree_t *t, uint32_t m)
{
    if (sg_solo(t)) return m < t->n_members && t->leaf_state[m] < t->n_nodes ? (int)t->leaf_state[m] : -1;
    for (uint32_t k = 0; k < t->n_nodes; k++)
        if (t->node[k].kind == GZ_NODE_LEAF_STATE && t->node[k].first == m) return (int)k;
    return -1;
}

/* B9-2 (DESIGN-2-BUILD.md 4.1 G2; exit.md 3.3 and 6.6; d2-open.md 3.2 R6), the signing engine's `held`
 * hook, member: the payouts of its path and its leaf transaction, each with its final signature from r,
 * checked against what it spends (gz_xe_held_make), as the payouts_held record that joins round_completed's
 * batch before round_ack leaves. The tree and the payouts are rebuilt from the saved proposal and the
 * lobby's terms (sg_tree), never taken from the host. The program rewrites the bundle in the save of that
 * batch (executor.c, bun_note), so the payouts are in the bundle before the ack. 0 records: no ack. */
static size_t sg_held(void *ctx, const gz_sign_round_t *r, gz_record_t *recs, size_t cap)
{
    gz_node_t *c = ctx;
    sg_d2_t *d = c->sg_d2;
    const gz_tree_proposal_t *p;
    const slot_t *s;
    size_t len;
    int i, leaf = -1, got;
    uint32_t own;
    if (c->cfg.host || !d || cap < 1 || !c->sg_tree || r->me < 1 || r->me >= r->def.n_participants) return 0;
    if ((i = sg_slot(c, r->def.outer_digest)) < 0) return 0;
    s = &c->slots[i];
    if (s->host || !s->lobby.m.have_terms) return 0;
    if (!gz_sign_decode(r->proposal, r->proposal_len, &d->msg) || d->msg.kind != GZ_KIND_ROUND_PROPOSE ||
        !sg_same(d->msg.scope, r->def.outer_digest, 32) ||
        gz_rmsg_propose_decode(d->msg.records, d->msg.records_len, &d->prop) != GZ_RMSG_OK)
        return 0;
    p = &d->prop.p;
    if (!p->has_distribution) return 0;
    if ((got = sg_held_tree(c, &s->lobby.m.terms, p, c->sg_tree)) == GZ_CT_HELD_TERMS && c->sg_out && c->sg_line_st == GZ_OK)
        c->sg_line_st = sg_line(c, c->sg_out, "payouts-refused-terms", r->def.outer_digest, NULL, NULL, 0, NULL, 0);
    if (got != 1 ||
        (size_t)c->sg_tree->n_nodes + d->ps.n != r->def.n_items)
        return 0;
    own = (uint32_t)r->me - 1u;
    leaf = sg_last(c->sg_tree, own);
    if (leaf < 0 || !r->have_final[leaf]) return 0;
    if (gz_xe_held_make(r->def.outer_digest, c->sg_tree, &d->ps, p->payout_scripts, own,
                        (const uint8_t(*)[64])r->final_sig[c->sg_tree->n_nodes], sg_solo(c->sg_tree) ? NULL : r->final_sig[leaf], sg_exit_verify,
                        (void *)(uintptr_t)c->cfg.secp, &d->xh) != GZ_XE_HELD_OK)        /* RULE-NODE:D2_HELD_CHECKED */
        return 0;
    if ((len = gz_xe_held_encode(&d->xh, d->xh_rec, sizeof d->xh_rec)) == 0) return 0;
    if (!gz_xs_hold_attempt(c, &d->xh)) return 0;                                       /* RULE-NODE:ATTEMPT_HELD */
    recs[0].type = GZ_XE_REC_PAYOUTS_HELD;
    recs[0].bytes.data = d->xh_rec;
    recs[0].bytes.len = len;
    return 1;
}

/* B9-2 (d2-open.md 3.2 R3, 4.1; journal.md 9.2), the signing engine's `reserve` hook, member: its channel's
 * index reserved (chp_index_reserve) in the batch of its first partial signatures, for the channel of its
 * own leaf in the tree it checked at R1, rebuilt now from the saved proposal and its lobby's terms: field 2
 * the leaf's txid (CN-1), field 20 its leaf depth d (as gz_sg_may_ack judges it), the slot's epoch and key
 * index. 1 reserved (or the same channel's already), 0 refused, -1 a node fault. */
static int sg_reserve(void *ctx, const gz_sign_round_t *r, gz_action_list_t *out)
{
    gz_node_t *c = ctx;
    sg_d2_t *d = c->sg_d2;
    const slot_t *s;
    chp_idx_t want;
    uint32_t ci = 0, own;
    uint8_t depth = 0;
    int i, leaf = -1, why = CHP_IDX_FULL;
    if (c->cfg.host || !d || !c->sg_tree || !c->chp || r->me < 1 || r->me >= r->def.n_participants) return 0;
    if ((i = sg_slot(c, r->def.outer_digest)) < 0) return 0;
    s = &c->slots[i];
    if (s->host || !s->lobby.m.have_terms || !gz_sg_own_depth(c, r, &depth)) return 0;
    if (!gz_sign_decode(r->proposal, r->proposal_len, &d->msg) || d->msg.kind != GZ_KIND_ROUND_PROPOSE ||
        !sg_same(d->msg.scope, r->def.outer_digest, 32) ||
        gz_rmsg_propose_decode(d->msg.records, d->msg.records_len, &d->prop) != GZ_RMSG_OK ||
        !d->prop.p.has_distribution || !sg_tree(c, &s->lobby.m.terms, &d->prop.p, c->sg_tree))
        return 0;
    own = (uint32_t)r->me - 1u;
    for (uint16_t k = 0; k < c->sg_tree->n_nodes; k++)
        if (c->sg_tree->node[k].kind == GZ_NODE_LEAF_STATE && c->sg_tree->node[k].first == own) leaf = (int)k;
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 9, the test builds' node alone: a solo tree has no leaf transaction; the member's channel
     * is an output of the last transaction of its path, which is the item compared below */
    if (sg_solo(c->sg_tree)) leaf = sg_last(c->sg_tree, own);                           /* RULE-NODE:SOLO_RESERVE_LAST */
#endif
    /* the leaf the member signs is item `leaf` of the round, byte for byte (C1 at R1) */
    if (leaf < 0 || leaf >= r->def.n_items || r->def.items[leaf].tx_len != c->sg_tree->node[leaf].tx_len ||
        !sg_same(gz_sign_item_tx(&r->def, (uint16_t)leaf), c->sg_tree->node[leaf].tx, c->sg_tree->node[leaf].tx_len))
        return 0;
    /* SL2-B9 B9b, TH-3 (d2-open.md 7): the signer holds the tree of this round, built by itself from the saved
     * proposal and the lobby's terms, before the member's first partial signature; with no hold the channel
     * of this factory could never bind, so nothing is signed (fail closed, D-b9b-1). Its line comes first,
     * so the reservation's save stays the last action and joins the batch of the partial signatures */
    {
        int held = 0;
        if (gz_chp_hold(c, r, s->key_epoch, s->key_index, "r3", &held, out) != GZ_OK) return -1;
        if (!held) return 0;   /* RULE-NODE:D2_HOLD_AT_R3 */
    }
    memset(&want, 0, sizeof want);
#ifdef GZ_SOLO_TEST_BUILD
    if (sg_solo(c->sg_tree)) {
        /* CN-1a, CN-6 (D-solochan-5): the id of the member's own output, as gz_ct_leaf_id names it (the same two
         * calls on the tree rebuilt above; gz_ct_leaf_id itself rebuilds, which the signing engine's own call
         * does not allow). The transaction's id alone is its neighbour's too. */
        uint8_t txid[32];
        uint32_t vout = 0;
        uint64_t amount = 0;
        int node = -1;
        if (!gz_ct_place(c->sg_tree, own, &node, txid, &vout, &amount) || node != leaf ||
            !gz_ct_channel_id(txid, vout, want.channel_id))                             /* RULE-NODE:SOLO_RESERVE_OUTPUT */
            return 0;
    } else
#endif
    gz_tx_txid(c->sg_tree->node[leaf].tx, c->sg_tree->node[leaf].tx_len, want.channel_id);   /* RULE-NODE:D2_RESERVE_LEAF */
    memcpy(want.scope, r->def.outer_digest, 32);
    memcpy(want.round_id, r->id, 32);
    want.epoch = s->key_epoch;
    want.key_index = s->key_index;
    want.d = depth;                                                                     /* RULE-NODE:D2_RESERVE_DEPTH */
    if (chp_index_reserve(c, &want, &ci, &why, out) != GZ_OK) return -1;
    return why == CHP_IDX_OK || why == CHP_IDX_SAME;
}

/* Give an outcome to slot i's lobby, inside the current call. */
static gz_status_t sg_deliver(gz_node_t *c, int i, int kind, const uint8_t *check, const uint8_t *blamed, size_t n_blamed,
                              gz_action_list_t *out)
{
    slot_t *s = &c->slots[i];
    gz_status_t st;
    if (s->host) {
        int o = kind == GZ_SIGN_OUTCOME_FUNDING ? GZ_LOBBY_ROUND_FUNDING
              : kind == GZ_SIGN_OUTCOME_FAILED  ? GZ_LOBBY_ROUND_FAILED : GZ_LOBBY_ROUND_RETRY;
        st = gz_lobby_host_round_result(&s->lobby.h, o, o == GZ_LOBBY_ROUND_RETRY ? blamed : NULL,
                                        o == GZ_LOBBY_ROUND_RETRY ? n_blamed : 0, out);
    } else {
        if (kind == GZ_SIGN_OUTCOME_FAILED) return GZ_OK;   /* a member waits for the host's cancel */
        st = gz_lobby_member_round_result(&s->lobby.m, kind == GZ_SIGN_OUTCOME_FUNDING ? GZ_LOBBY_ROUND_FUNDING
                                                                                         : GZ_LOBBY_ROUND_RETRY,
                                          check, out);
    }
    if (st != GZ_OK) return st;
    return sg_line(c, out, "sign-outcome", s->scope, check, " outcome=", (uint64_t)kind, " blamed=", n_blamed);
}

static int sg_queue(gz_node_t *c, const gz_sign_outcome_t *o)
{
    sg_queued_t *q;
    if (c->n_sq == SG_MAX_QUEUED) return 0;
    q = &c->sq[c->n_sq++];
    memset(q, 0, sizeof *q);
    q->kind = (int)o->kind;
    memcpy(q->scope, o->scope, 32);
    memcpy(q->check, o->check_id, 32);
    q->attempt = o->attempt;
    for (size_t k = 0; k < o->n_blamed && k < GZ_SIGN_MAX_PARTICIPANTS; k++) memcpy(q->blamed + 33 * k, o->blamed[k], 33);
    q->n_blamed = o->n_blamed < GZ_SIGN_MAX_PARTICIPANTS ? o->n_blamed : GZ_SIGN_MAX_PARTICIPANTS;
    return 1;
}

static gz_status_t sg_outcome(void *ctx, const gz_sign_outcome_t *o, gz_action_list_t *out)
{
    gz_node_t *c = ctx;
    int i = sg_slot(c, o->scope), eng;
    size_t start = out->count, used = out->used;
    gz_status_t st;
    /* A close's outcome (purpose 4): the close's, in the exit area (closeslot.c) */
    if (gz_cl_outcome_ours(c, o)) return gz_cl_outcome(c, o, NULL, out);
    /* A member's Funding that does not reach its slot now: the acked factory is given at a tip after
     * (gz_fd_acked_arm; review A of #137, M1) */
    if (i < 0) {   /* the lobby has ended: nothing to tell it */
        c->sg_lost++;
        if (o->kind == GZ_SIGN_OUTCOME_FUNDING && c->fund_on) gz_fd_acked_arm(c);   /* RULE-NODE:ARM_LOST_FUNDING */
        return GZ_OK;
    }
    eng = ENG_SLOT0 + i;
    if (c->busy[eng] || c->sg_defer) {
        if (o->kind == GZ_SIGN_OUTCOME_FUNDING && c->fund_on) gz_fd_acked_arm(c);   /* RULE-NODE:ARM_QUEUED_FUNDING */
        return sg_queue(c, o) ? GZ_OK : gz_c_bug(c, ENG_SIGN);
    }
    for (size_t k = 0; k < o->n_blamed && k < GZ_SIGN_MAX_PARTICIPANTS; k++) memcpy(c->sg_blamed + 33 * k, o->blamed[k], 33);
    int kind = (int)o->kind, plan_refused = 0;
    /* D33: the host's own exit engine plans the signed tree BEFORE H1, which signs the funding in AUTO mode
     * (exit.md 6.8, "before it signs the funding"); a refusal (no slot, a tree it refuses) fails the lobby
     * and drops the funding's plan below, so no factory is signed or broadcast without a recovery plan. */
    if (c->cfg.host && c->fund_on && kind == GZ_SIGN_OUTCOME_FUNDING) {
        size_t from = out->count;
        const char *why = gz_xs_check(c, o->scope, gz_fd_round(c, o->round_id, o->scope), out, &st);   /* RULE-NODE:EXIT_PLAN_BEFORE_FUNDING */
        if (st != GZ_OK) return st;
        /* exit_hold is the exit engine's own save, not the lobby's (handoff.c: owners) */
        for (size_t k = from; k < out->count; k++) {
            if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, ENG_EXIT);
            c->owner[k - c->base] = (int8_t)ENG_EXIT;
        }
        /* only the chain view's answer is missing: nothing is signed and nobody is told; asked again (gz_rec_after) */
        if (gz_rec_waits(why)) return sg_line(c, out, why, o->scope, o->check_id, NULL, 0, NULL, 0);   /* RULE-NODE:EXIT_PLAN_WAITS */
        if (why) {
            kind = GZ_SIGN_OUTCOME_FAILED;
            plan_refused = 1;
            if ((st = sg_line(c, out, why, o->scope, o->check_id, NULL, 0, NULL, 0)) != GZ_OK) return st;
        }
    }
    /* H1 before the lobby saves Funding (14.2); a failed H1 gives the lobby Failed. */
    if (c->cfg.host && c->fund_on && kind == GZ_SIGN_OUTCOME_FUNDING) {
        int h1 = gz_fd_h1(c, o);
        if (h1 != 0) {
            kind = GZ_SIGN_OUTCOME_FAILED;
            if ((st = sg_line(c, out, "fund-h1-refused", o->scope, o->check_id, " verdict=", (uint64_t)h1, NULL, 0)) != GZ_OK)
                return st;
        }
    }
    if (c->cfg.host && kind != GZ_SIGN_OUTCOME_FUNDING && o->released) c->fd_released[i] = 1;   /* H11 */
    c->busy[eng] = 1;
    st = sg_deliver(c, i, kind, o->check_id, c->sg_blamed, o->n_blamed, out);
    c->busy[eng] = 0;
    if (st != GZ_OK) {
        if (!c->err_area) c->err_area = gz_c_area(c, eng);
        return st;
    }
    /* What the lobby appended is its own (its seats, its timers, its generation). */
    for (size_t k = start; k < out->count; k++) {
        if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, eng);
        if (c->owner[k - c->base] < 0) c->owner[k - c->base] = (int8_t)eng;
    }
    c->nested_bytes += out->used - used;
    c->sg_touched |= 1u << i;
    /* Funding, after the lobby's save and in the same bracket: the host applies H1's verdict (AUTO signs,
     * saves, broadcasts), or, its exit plan refused, drops the funding's plan (released, Failed; nothing
     * signed or sent; rev162 H1); a member starts to watch the funding from its ack (P4.6). */
    /* A member's exit plan, made now from its ack, in the ack's own batch (the engine calls this after its
     * round_completed save and before the ack leaves): exit.md 3.3 and 6.6 want the path journaled and in
     * the bundle before round_ack (rev207b M-1). The lobby and the round are held now (crypto re-check of
     * #135); a plan that cannot be made here is tried again at every tip (H3). */
    if (!c->cfg.host && o->kind == GZ_SIGN_OUTCOME_FUNDING) {
        size_t from = out->count;
        if ((st = gz_xs_plan_at_ack(c, o->scope, out)) != GZ_OK) return st;
        for (size_t k = from; k < out->count; k++) {   /* exit_plan is the exit engine's save (handoff.c: owners) */
            if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, ENG_EXIT);
            c->owner[k - c->base] = (int8_t)ENG_EXIT;
        }
        sg_join_saves(c, out, from);
    }
    if (c->fund_on && o->kind == GZ_SIGN_OUTCOME_FUNDING) {
        if (!c->cfg.host) return gz_fd_member_acked(c, o, out);
        return plan_refused ? gz_fd_host_drop(c, o->scope, out) : gz_fd_apply(c, o->scope, out);   /* RULE-NODE:EXIT_REFUSED_DROPS */
    }
    return GZ_OK;
}

#ifdef GZ_TEST_KINDS
gz_status_t gz_sg_outcome(gz_node_t *c, const gz_sign_outcome_t *o, gz_action_list_t *out) { return sg_outcome(c, o, out); }
#endif

/* The saves from `from` on moved up, in order, to just after the last save before them, so the bracket's
 * merge (handoff.c) puts them in that save's batch: the member's exit_plan in its ack's batch, with
 * round_completed and the lobby's Funding (rev207b M-1). An action they pass waits for them as well
 * (runner rule 2), which only delays it. */
static void sg_join_saves(gz_node_t *c, gz_action_list_t *out, size_t from)
{
    size_t s = from;
    while (s > c->base && out->slots[s - 1].kind != GZ_ACTION_SAVE) s--;
    if (s == c->base) return;                                   /* no save before them: nothing to join */
    for (size_t i = from; i < out->count; i++) {
        gz_action_t a;
        int8_t o;
        if (out->slots[i].kind != GZ_ACTION_SAVE) continue;
        if (i != s) {
            a = out->slots[i];
            o = c->owner[i - c->base];
            memmove(&out->slots[s + 1], &out->slots[s], (i - s) * sizeof out->slots[0]);
            memmove(&c->owner[s + 1 - c->base], &c->owner[s - c->base], (i - s) * sizeof c->owner[0]);
            out->slots[s] = a;
            c->owner[s - c->base] = o;
        }
        s++;
    }
}

static gz_status_t sg_enter(gz_node_t *c, int what, const void *arg, const uint8_t *scope, const uint8_t *key,
                            gz_action_list_t *out);

/* After a call of the signing engine: each lobby an outcome reached takes its after-step (its gates, its
 * line, its end), as after any step of its own. */
gz_status_t gz_sg_after(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    /* An ack whose Funding no lobby was told (its lobby cancelled): its acked factory from a tip after (review
     * A of #137, L5) */
    if (c->sign_on && c->sign->acked_unreported) {
        c->sign->acked_unreported = 0;
        if (c->fund_on) gz_fd_acked_arm(c);                                             /* RULE-NODE:ARM_SWALLOWED_FUNDING */
    }
    /* a drop under the watch budget in this call: its attempts archived, in the drop's batch, before the slots'
     * ends (fundslot.c) */
    if ((st = gz_fd_archive_dropped(c, out)) != GZ_OK) return st;
    for (int i = 0; i < GZ_NODE_MAX_SLOTS && st == GZ_OK; i++) {
        if (c->sg_cancel_due >> i & 1u) st = sg_enter(c, 1, NULL, c->slots[i].scope, NULL, out);
        if (st == GZ_OK && c->sg_touched >> i & 1u) st = gz_ls_after(c, i, out);
    }
    c->sg_touched = c->sg_cancel_due = 0;
    return st;
}

/* The queued outcomes, each in a bracket of its own. */
static gz_status_t sg_deliver_queued(gz_node_t *c, int eng, gz_action_list_t *out)
{
    const sg_queued_t *q = &c->sq[c->sq_cur];
    return sg_deliver(c, eng - ENG_SLOT0, q->kind, q->check, q->blamed, q->n_blamed, out);
}

gz_status_t gz_sg_drain(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    for (size_t k = 0; k < c->n_sq && st == GZ_OK; k++) {
        int i = sg_slot(c, c->sq[k].scope);
        if (i < 0) { c->sg_lost++; continue; }
        c->sq_cur = k;
        st = gz_c_slot_bracket(c, ENG_SLOT0 + i, sg_deliver_queued, out);
    }
    c->n_sq = 0;
    return st;
}

/* ---- the builder (9.2, 13) ------------------------------------------------------ */

/* The tree a proposal names, from the lobby's terms and the rules (the same
 * inputs gz_tree_member_check rebuilds from). 0 if the rules do not give one.
 * B9-2 (docs/notes/d2-open.md 3.2; DESIGN-2-BUILD.md 4.1 G1): a proposal with
 * record 44 is a design-2 one: its tree is built under the D2 profile (the
 * held set decides, never the terms: d2-open.md 2 item 3), and its payouts,
 * at E and the tree's rate, go to c->sg_d2->ps. */
static int sg_build_in(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_params_t *prm,
                       gz_tree_build_in_t *bi)
{
    uint32_t n;
    uint8_t prof = p->has_distribution ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM;   /* RULE-NODE:D2_BUILD_FROM_44 */
    uint8_t rule;
    if (!sg_crypto(c) || p->n_participants < 2 || p->n_participants > GZ_NODE_MAX_PARTICIPANTS) return 0;
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 7, the test builds' node alone: the solo branch of the one shared rebuild, for every
     * user of it. A design-2 proposal that names record 54 or 56 is the solo tree by sg_build_in_solo (the records
     * of terms.md 4.2b and nothing else; the rate, the fixed levels and the funding amount the frozen terms', row
     * 1's comparisons), or no tree; it never falls through to the leaf pair's rule. */
    if (p->has_distribution && (p->has_leaf_form || p->has_slot_kinds))                  /* RULE-NODE:SOLO_BUILD_FROM_54 */
        return sg_build_in_solo(c, o, p, prm, bi) == GZ_ZBW_OK;
#endif
    n = (uint32_t)p->n_participants - 1;
    /* B0-3: the spare rule from the saved, signed proposal's record 52 (absent: rule 0, a design-2 factory
     * saved before rule 1), never from a software default (terms.md 4.2a) */
    if (!gz_tree_proposal_rule(p, prof, &rule)) return 0;                                 /* RULE-NODE:R1_RULE_FROM_52 */
    if (gz_tree_params_rule(o, n, prof, rule, prm) != GZ_TREE_P_OK) return 0;
    for (uint32_t i = 0; i < n; i++) memcpy(c->sg_keys[i], p->participants[i + 1].factory_key, 33);
    memset(bi, 0, sizeof *bi);
    bi->profile = prof;
    bi->levels = prm->levels;                 /* points into the caller's prm, which must outlive bi */
    bi->n_levels = prm->n_levels;
    bi->fixed_levels = p->fixed_levels;
    bi->n_members = n;
    bi->host_key = p->participants[0].factory_key;
    bi->member_keys = (const uint8_t(*)[33])c->sg_keys;
    bi->end_height = p->end_height;
    bi->tree_feerate = p->tree_feerate;
    bi->lstock_csv = p->lstock_delay;
    memcpy(bi->funding_txid, p->funding_txid, 32);
    bi->funding_vout = p->funding_vout;
    bi->funding_amount = p->funding_amount;
    memcpy(bi->funding_script, p->funding_script, 34);
    bi->spare_rule = prm->spare_rule;
    bi->capacity = prm->capacity;
    return 1;
}

static int sg_tree(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t)
{
    gz_tree_build_in_t bi;
    gz_tree_params_t prm;
    if (!sg_build_in(c, o, p, &prm, &bi) || gz_tree_build(&bi, sg_crypto(c), t) != GZ_TREE_B_OK) return 0;
    if (!p->has_distribution) return 1;
    /* design 2: its payouts, with record 64's scripts, one per member */
    return c->sg_d2 && p->payout_scripts && p->n_payout_scripts == bi.n_members &&
           gz_tree_payouts(t, p->end_height, p->tree_feerate, &c->sg_d2->ps) == GZ_PAYOUT_OK;
}

int gz_sg_tree(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t)
{
    return sg_tree(c, o, p, t);
}

/* P4 (safety-rule.md 3a; terms.md 4.2b): the rules' inputs of the solo tree a saved proposal names, as the
 * signer's hold builds them (signer/hold.c rebuild_solo): the records the solo tree's and nothing else, the
 * shape, D and c from the lobby's terms, the funding R_S(root), spare rule 0, leaf form SOLO. The proposal's
 * fee rate, fixed levels and funding amount must be the frozen terms' too, as the signing check asks (3a C8): a
 * set built and signed at another rate agrees with itself, and pays the member less than the terms say.
 * GZ_ZBW_OK, or why not. */
static gz_zb_why_t sg_build_in_solo(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p,
                                    gz_tree_params_t *prm, gz_tree_build_in_t *bi)
{
    uint32_t n;
    uint8_t form = GZ_TREE_FORM_NONE;
    uint32_t version = 0;
    if (!sg_crypto(c) || p->n_participants < 2 || p->n_participants - 1u > GZ_NODE_MAX_PARTICIPANTS - 1u)
        return GZ_ZBW_RECORDS;
    n = (uint32_t)p->n_participants - 1;
    if (!gz_tree_saved_form(p, GZ_TREE_PROFILE_D2, &form, &version) || form != GZ_TREE_FORM_SOLO) return GZ_ZBW_RECORDS;   /* RULE-NODE:ZB_SOLO_FROM_54 */
    if (gz_tree_solo_records(p) != GZ_CHK_OK) return GZ_ZBW_RECORDS;                    /* RULE-NODE:ZB_SOLO_RECORDS */
    switch (gz_ct_solo_terms(o, n, p->tree_feerate, p->fixed_levels, p->funding_amount, prm)) {
    case GZ_CT_TERMS_SAME: break;
    case GZ_CT_TERMS_DIFFER: return GZ_ZBW_TERMS;                                       /* RULE-NODE:ZB_SOLO_TERMS */
    default: return GZ_ZBW_REBUILD;
    }
    for (uint32_t i = 0; i < n; i++) memcpy(c->sg_keys[i], p->participants[i + 1].factory_key, 33);
    memset(bi, 0, sizeof *bi);
    bi->profile = GZ_TREE_PROFILE_D2;
    bi->levels = prm->levels;                 /* points into the caller's prm, which must outlive bi */
    bi->n_levels = prm->n_levels;
    bi->fixed_levels = p->fixed_levels;
    bi->n_members = n;
    bi->host_key = p->participants[0].factory_key;
    bi->member_keys = (const uint8_t(*)[33])c->sg_keys;
    bi->end_height = 0;                       /* as under D2: E enters only the payouts */
    bi->tree_feerate = p->tree_feerate;
    bi->lstock_csv = p->lstock_delay;
    memcpy(bi->funding_txid, p->funding_txid, 32);
    bi->funding_vout = p->funding_vout;
    bi->funding_amount = p->funding_amount;
    memcpy(bi->funding_script, p->funding_script, 34);
    bi->spare_rule = GZ_TREE_SPARE_RULE_0;
    bi->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    bi->capacity = prm->capacity;        /* c: every channel output exactly it */
    return GZ_ZBW_OK;
}

/* Why the held set of a design-2 round cannot be read, for the gate's answer: 0, always. */
static int sg_held_no(gz_zb_why_t *why, gz_zb_why_t w)
{
    *why = w;
    return 0;
}

int gz_sg_d2_held(gz_node_t *c, const gz_sign_round_t *r, uint32_t seat, size_t *n_nodes, gz_zb_why_t *why)
{
    sg_d2_t *d = c->sg_d2;
    const gz_tree_proposal_t *p;
    const gz_terms_outer_t *o;
    const slot_t *s;
    gz_zb_why_t w;
    uint8_t rule;
    int i, solo;
    *why = GZ_ZBW_NOT_HELD;
    if (!d || !r || !r->def.design2 || seat < 1 || seat >= r->def.n_participants || r->def.n_items > GZ_NODE_MAX_TREE) return 0;
    if ((i = sg_slot(c, r->def.outer_digest)) < 0) return 0;
    s = &c->slots[i];
    if (r->me != (s->host ? 0u : seat)) return 0;                                            /* RULE-NODE:ZB_SEAT */
    if (!s->host && (!s->lobby.m.have_terms || !s->lobby.m.payout_records)) return 0;
    o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
    if (!gz_sign_decode(r->proposal, r->proposal_len, &d->msg) || d->msg.kind != GZ_KIND_ROUND_PROPOSE ||
        !sg_same(d->msg.scope, r->def.outer_digest, 32) ||
        gz_rmsg_propose_decode(d->msg.records, d->msg.records_len, &d->prop) != GZ_RMSG_OK)
        return sg_held_no(why, GZ_ZBW_RECORDS);                                         /* RULE-NODE:ZB_WHY_UNREADABLE */
    p = &d->prop.p;
    /* P4: a proposal with record 54 or 56 is the solo tree's or no tree at all; every other is read as before */
    solo = p->has_leaf_form || p->has_slot_kinds;
    if (!p->has_distribution) return sg_held_no(why, GZ_ZBW_RECORDS);
    if (s->host && !solo) return sg_held_no(why, GZ_ZBW_RECORDS);   /* a host answers for a solo tree alone */   /* RULE-NODE:ZB_HOST_SOLO_ONLY */
    if (solo) {
        if ((w = sg_build_in_solo(c, o, p, &d->prm, &d->bi)) != GZ_ZBW_OK) return sg_held_no(why, w);
        /* the round is this proposal's: as many participants, and the payouts' lock time E (record 24) */
        if (p->n_participants != r->def.n_participants) return sg_held_no(why, GZ_ZBW_RECORDS);   /* RULE-NODE:ZB_SOLO_PARTICIPANTS */
        if (p->end_height != r->def.end_height) return sg_held_no(why, GZ_ZBW_RECORDS);           /* RULE-NODE:ZB_SOLO_END_HEIGHT */
        /* the key at this side's own seat is the one it holds for this lobby, as the exit's start asks (sg_exit_round) */
        if (!sg_same(p->participants[r->me].factory_key, s->host ? s->lobby.h.me.factory_key : s->lobby.m.factory_key, 33))
            return sg_held_no(why, GZ_ZBW_OWN_KEY);                                     /* RULE-NODE:ZB_SOLO_OWN_KEY */
    } else if (!sg_build_in(c, o, p, &d->prm, &d->bi)) {
        /* records that name no rule, or a rule that gives no tree under these terms */
        return sg_held_no(why, gz_tree_proposal_rule(p, GZ_TREE_PROFILE_D2, &rule) ? GZ_ZBW_REBUILD : GZ_ZBW_RECORDS);
    }
    /* the keys the rules' inputs name, out of the shared scratch */
    for (uint32_t k = 0; k < d->bi.n_members; k++) memcpy(d->keys[k], c->sg_keys[k], 33);
    d->bi.member_keys = (const uint8_t(*)[33])d->keys;
    if (gz_tree_build(&d->bi, sg_crypto(c), &d->t2) != GZ_TREE_B_OK) return sg_held_no(why, GZ_ZBW_REBUILD);
    if (d->t2.n_nodes >= r->def.n_items) return sg_held_no(why, GZ_ZBW_COUNT);          /* no payout held at all */
    /* the funding output the saved proposal names is locked to the key the root is signed under (C2) */
    if (solo && (p->funding_script_len != 34 || !sg_same(d->t2.node[0].spent_script, p->funding_script, 34)))
        return sg_held_no(why, GZ_ZBW_REBUILD);                                         /* RULE-NODE:ZB_SOLO_FUNDING_SCRIPT */
    *n_nodes = d->t2.n_nodes;
    for (uint16_t k = 0; k < r->def.n_items; k++) {
        d->held_tx[k] = gz_sign_item_tx(&r->def, k);
        d->held_len[k] = r->def.items[k].tx_len;
    }
    memset(&d->held, 0, sizeof d->held);
    d->held.bi = &d->bi;
    d->held.crypto = sg_crypto(c);
    d->held.end_height = r->def.end_height;
    d->held.own = seat - 1u;
    /* the member's own script; at the host, the script record 64 names for that member (gz_tree_solo_records: one each) */
    d->held.own_script = s->host ? p->payout_scripts[seat - 1u] : s->lobby.m.payout_script;   /* RULE-NODE:ZB_HOST_SCRIPT */
    d->held.held_tx = d->held_tx;
    d->held.held_len = d->held_len;
    d->held.n_held = r->def.n_items;
    d->held.t = &d->t2;
    d->held.ps = &d->ps2;
    d->held.scripts = d->scripts;
    d->held.buf = d->buf;
    d->held.cap = sizeof d->buf;
    return solo ? GZ_SG_HELD_SOLO : GZ_SG_HELD_PAIR;
}

/* The items to sign, one per tree transaction (tree_import.h): index i, tier 0, key path; the merkle
 * root if any; signers participant 0, then participants 1 + first .. first + count; what it spends.
 * B9-2 (G1; exit.md 3.3): a design-2 proposal's payouts follow the tree's items in the same tier, in
 * gz_tree_payouts' order (the distribution first), each signed by the host and the members under the
 * output it spends, with record 64's scripts; c->sg_d2->ps holds them (sg_tree). */
static int sg_def(gz_node_t *c, const gz_terms_outer_t *o, const uint8_t scope[32], const gz_tree_t *t,
                  const gz_tree_proposal_t *p, gz_sign_def_t *d)
{
    const gz_payouts_t *ps = p->has_distribution && c->sg_d2 ? &c->sg_d2->ps : NULL;
    size_t n_pay = ps ? ps->n : 0;
    if (p->has_distribution && !ps) return 0;
    if (t->n_nodes < 1 || t->n_nodes > GZ_NODE_MAX_TREE || (size_t)t->n_nodes + n_pay > GZ_NODE_MAX_TREE) return 0;
    memcpy(d->chain, o->chain, 32);
    memcpy(d->host_key, o->host_key, 33);
    memcpy(d->outer_digest, scope, 32);
    d->n_tiers = 1;
    d->n_items = (uint16_t)(t->n_nodes + n_pay);
    for (uint16_t i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        gz_sign_item_t *it = &d->items[i];
        if (1u + nd->count > GZ_SIGN_MAX_SIGNERS || nd->tx_len > GZ_SIGN_MAX_TX) return 0;
        it->tier = 0;
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = nd->has_merkle ? 1 : 0;
        if (nd->has_merkle) memcpy(it->merkle_root, nd->merkle, 32);
        it->n_signers = (uint8_t)(1u + nd->count);
        it->signers[0] = 0;
        for (uint16_t k = 0; k < nd->count; k++) it->signers[1 + k] = (uint8_t)(1u + nd->first + k);
        it->spent_amount = nd->spent_amount;
        memcpy(it->spent_script, nd->spent_script, 34);
        if (!gz_sign_item_set_tx(d, i, nd->tx, nd->tx_len)) return 0;
    }
    for (size_t k = 0; k < n_pay; k++) {                                               /* RULE-NODE:D2_PAYOUT_ITEMS */
        const gz_payout_t *q = &ps->p[k];
        gz_sign_item_t *it = &d->items[t->n_nodes + k];
        uint8_t txid[32], sh[32];
        size_t len = 0;
        if (q->count < 1 || 1u + q->count > GZ_SIGN_MAX_SIGNERS || (uint32_t)q->first + q->count > t->n_members) return 0;
        if (gz_payout_tx(ps, q, p->payout_scripts, c->sg_d2->buf, sizeof c->sg_d2->buf, &len, txid, sh) != GZ_PAYOUT_OK ||
            len > GZ_SIGN_MAX_TX)
            return 0;
        it->tier = 0;
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = q->has_merkle ? 1 : 0;
        if (q->has_merkle) memcpy(it->merkle_root, q->merkle, 32);
        it->n_signers = (uint8_t)(1u + q->count);
        it->signers[0] = 0;
        for (uint16_t m = 0; m < q->count; m++) it->signers[1 + m] = (uint8_t)(1u + q->first + m);
        it->spent_amount = q->spent_amount;
        memcpy(it->spent_script, q->spent_script, 34);
        if (!gz_sign_item_set_tx(d, (uint16_t)(t->n_nodes + k), c->sg_d2->buf, len)) return 0;
    }
    return 1;
}

/* ---- the exit's tree at Live (P4; docs/notes/p4-exit-wiring.md) ---------------- */

/* The node's own check of a signed tree transaction: BIP 340 over the
 * transaction's key-path sighash (gz_sign_tx_verify), with its context. */
static int sg_exit_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    return gz_sign_tx_verify((const secp256k1_context *)ctx, tx, len, amount, script);
}

/* One round's tree input for the member (gz_sg_exit_input): 0, or why not
 * (GZ_SG_EXIT_*). The member's own key is its seat's (the lobby's saved
 * factory key), never the round's word for it (review of #135, M2); a member
 * holds final signatures only for the items it signs, so only its path's are
 * required (H1). */
static int sg_exit_round(gz_node_t *c, const gz_sign_round_t *r, const uint8_t scope[32], const slot_t *s,
                         const gz_outpoint_t *funding, gz_xe_tree_in_t *in, uint32_t *member, uint8_t own_key[33])
{
    const gz_tree_proposal_t *p = &c->xs_prop.p;
    uint32_t m = 0, n;
    int leaf, got;
    if (!gz_sign_decode(r->proposal, r->proposal_len, &c->xs_msg) || c->xs_msg.kind != GZ_KIND_ROUND_PROPOSE ||
        !sg_same(c->xs_msg.scope, scope, 32) ||
        gz_rmsg_propose_decode(c->xs_msg.records, c->xs_msg.records_len, &c->xs_prop) != GZ_RMSG_OK)
        return GZ_SG_EXIT_PROPOSAL;
    if (p->n_participants < 2) return GZ_SG_EXIT_PROPOSAL;
    /* The round whose funding went Live, never an older attempt still held
     * (review of #137, H2; as gz_fd_round_of_funding chooses). */
    if (funding && (!sg_same(r->def.funding_txid, funding->txid, 32) || r->def.funding_vout != funding->vout))
        return GZ_SG_EXIT_OTHER_FUNDING;
    n = (uint32_t)p->n_participants - 1;
    while (m < n && !sg_same(p->participants[m + 1].factory_key, s->lobby.m.factory_key, 33)) m++;
    if (m == n || r->me != m + 1) return GZ_SG_EXIT_NOT_OURS;
    /* The tree the proposal names, rebuilt as C1 rebuilt it to sign. */
    if (!c->sg_tree) return GZ_SG_EXIT_TREE;
    if ((got = sg_held_tree(c, &s->lobby.m.terms, p, c->sg_tree)) == GZ_CT_HELD_TERMS) return GZ_SG_EXIT_TERMS;   /* RULE-NODE:EXIT_SOLO_TERMS */
    if (got != 1 ||
        (size_t)c->sg_tree->n_nodes + (p->has_distribution ? c->sg_d2->ps.n : 0u) != r->def.n_items)   /* B9-2: G1's payouts after */
        return GZ_SG_EXIT_TREE;
    if ((leaf = sg_last(c->sg_tree, m)) < 0) return GZ_SG_EXIT_TREE;
    {
        uint32_t steps = 0;
        for (int k = leaf; k >= 0; k = c->sg_tree->node[k].parent) {
            if (++steps > GZ_NODE_EXIT_MAX_DEPTH + 2u) return GZ_SG_EXIT_TOO_DEEP;   /* L3: refused here, not at the start */
            if (!r->have_final[k]) return GZ_SG_EXIT_FINALS;
        }
    }
    memset(in, 0, sizeof *in);
    memcpy(in->scope, scope, 32);
    in->tree = c->sg_tree;
    in->sigs = (const uint8_t(*)[64])r->final_sig;
    in->member_keys = (const uint8_t(*)[33])c->sg_keys;
    in->n_members = n;
    in->end_height = p->end_height;
    in->d2 = p->has_distribution != 0;   /* its payouts pay the member at E: a channel or a balance is no refusal (W1) */   /* RULE-NODE:EXIT_D2_PLANNED */
#if GZ_CT_SOLO
    in->solo = sg_solo(c->sg_tree);
#endif
    in->c = gz_exit_signet();
    in->verify = sg_exit_verify;
    in->verify_ctx = (void *)(uintptr_t)c->cfg.secp;
#ifdef GZ_TEST_KINDS
    if (c->xs_test_verify) in->verify = c->xs_test_verify;
#endif
    *member = m;
    memcpy(own_key, s->lobby.m.factory_key, 33);
    return 0;
}

int gz_sg_exit_input(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_xe_tree_in_t *in,
                     uint32_t *member, uint8_t own_key[33])
{
    int i = sg_slot(c, scope), why = GZ_SG_EXIT_NO_ROUND;
    const slot_t *s;
    if (c->cfg.host || !c->sign) return GZ_SG_EXIT_NO_ROUND;
    if (i < 0) return GZ_SG_EXIT_NO_LOBBY;
    s = &c->slots[i];
    if (s->host || !s->lobby.m.have_terms || !s->lobby.m.seat_key_saved) return GZ_SG_EXIT_NO_LOBBY;
    /* The member's Complete or Live rounds of the scope; the first that gives its path. */
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        int w;
        if (r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_LIVE) continue;
        if (!sg_same(r->def.outer_digest, scope, 32) || r->def.n_items == 0) continue;
        if ((w = sg_exit_round(c, r, scope, s, funding, in, member, own_key)) == 0) return 0;
        if (why == GZ_SG_EXIT_NO_ROUND || w != GZ_SG_EXIT_OTHER_FUNDING) why = w;
    }
    return why;
}

/* A member's conditions for the safe-to-sign checks, from its lobby's limits (terms.md 9). */
void gz_node_sign_conditions(const gz_lobby_handoff_t *h, gz_tree_conditions_t *cond)
{
    sg_exit_conditions(cond);
    cond->min_own_channel_sat = h->limits ? h->limits->min_channel_sat : 0;
    cond->max_tree_feerate = h->limits ? h->limits->max_tree_feerate : 0;
    /* terms.md 9 (S3): a proposal below the member's floor max(100, min_tree_feerate) is refused
     * at signing (C8, reason 9), not only by the lobby's comparison (rev2nd194 M2). */
    cond->min_tree_feerate = gz_terms_floor(h->limits);
    /* Slice 1: the spare-liquidity delay is the import's default on both sides. */
    cond->min_lstock_delay = cond->max_lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    cond->min_members = h->min_members;
    cond->max_members = GZ_TREE_MAX_MEMBERS;
}

/* The program's imported builder, called through its own type. */
static int sg_import(void *ctx, const gz_tree_build_in_t *in, gz_tree_import_t *out)
{
    gz_node_t *c = ctx;
    return c->cfg.tree_import(c->cfg.tree_import_ctx, in, out);
}

/* The program's import of the distribution transaction (design 2), through its own type. */
static int sg_import_dist(void *ctx, const gz_tree_build_in_t *in, const uint8_t (*scripts)[34], uint32_t E, uint8_t *tx,
                          size_t cap, size_t *len, uint8_t sighash[32])
{
    gz_node_t *c = ctx;
    return c->cfg.tree_import_dist(c->cfg.tree_import_ctx, in, scripts, E, tx, cap, len, sighash);
}

static uint16_t sg_build(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    gz_node_t *c = ctx;
    const gz_tree_proposal_t *p = &in->msg->p;
    const uint8_t *scope = in->scope ? in->scope : c->sg_begin_scope;
    if (p->purpose == GZ_SIGN_PURPOSE_CLOSE) return gz_cl_build(c, in, out);   /* RULE-NODE:CLOSE_BUILDER */
    /* A round of more participants than the node's (internal.h): refused before any nonce, reason 9. */
    if (p->n_participants > GZ_NODE_MAX_PARTICIPANTS) return 9;                 /* RULE-NODE:NODE_PARTICIPANTS */
    int i = sg_slot(c, scope);
    if (i < 0) return in->replay || c->cfg.host ? 1 : GZ_SIGN_BUILD_IGNORE;   /* no lobby for it: a member ignores it */
    slot_t *s = &c->slots[i];
    if (s->host != (c->cfg.host != 0)) return 1;
    if (s->host || in->replay) {
        const gz_terms_outer_t *o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
        if (!s->host && !s->lobby.m.have_terms) return 1;
        if (!sg_tree(c, o, p, c->sg_tree) || !sg_def(c, o, scope, c->sg_tree, p, out)) return 1;
        return 0;
    }
    /* A member: only what its lobby accepted (13), then the safe-to-sign checks. */
    gz_lobby_handoff_t h;
    gz_tree_member_in_t mi;
    gz_tree_conditions_t cond;
    gz_tree_verdict_t v;
    if (!gz_lobby_member_accepted(&s->lobby.m, in->msg->check_id, in->msg->attempt, &h)) return GZ_SIGN_BUILD_IGNORE;   /* RULE-NODE:ACCEPTED_ONLY */
    if (!sg_crypto(c) || !c->cfg.tree_import) return 9;
    gz_node_sign_conditions(&h, &cond);
    memset(&mi, 0, sizeof mi);
    mi.outer = h.terms;
    mi.outer_digest = h.scope;
    mi.frozen = h.values;
    mi.frozen_digest = h.current_digest;
    mi.outer_rec = h.outer; mi.outer_rec_len = h.outer_len; mi.outer_sig = h.outer_sig;
    mi.frozen_rec = h.current; mi.frozen_rec_len = h.current_len; mi.frozen_sig = h.current_sig;
    mi.host_pinned_key = h.pinned_key;
    mi.policy = gz_lobby_policy();
    mi.ready_outer_digest = h.scope;
    mi.ready_version = h.version;
    mi.ready_current_digest = h.current_digest;
    mi.own_factory_key = in->own_factory_key;
    mi.own_contribution_key = in->own_contribution_key;
    mi.cond = &cond;
    mi.profile = gz_tree_member_profile(h.terms);   /* term 40 alone (docs/notes/d2-open.md 2 item 3) */
    /* B9-2 (d2-open.md 2 item 3): a design-2 lobby signs only a design-2 proposal (records 44 and 64), and an
     * INTERIM lobby none, each refused with reason 9 before any nonce; a design-2 check needs the member's own
     * payout script (its ready's record 64), the payouts' work space and the import's distribution builder,
     * or it is refused the same way (fail closed). */
    {
        int d2 = mi.profile == GZ_TREE_PROFILE_D2;
        int any = p->has_distribution || p->n_payout_scripts, both = p->has_distribution && p->n_payout_scripts;
        /* both records or neither (review A of #282, L-3): one alone is refused here, before the rules */
        if (any != both || d2 != both || (d2 && (!h.payout_script || !c->sg_d2 || !c->cfg.tree_import_dist))) {   /* RULE-NODE:D2_PROFILE_MATCH */
            c->sg_refused++;
            if (c->sg_out && c->sg_line_st == GZ_OK)
                c->sg_line_st = sg_line(c, c->sg_out, "sign-refused-design2", scope, in->msg->check_id, " reason=", 9,
                                        " profile=", mi.profile);
            return 9;
        }
        if (d2) {
            mi.own_payout_script = h.payout_script;
            mi.payouts_out = &c->sg_d2->ps;
            mi.import_distribution = sg_import_dist;
        }
    }
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 4, the test builds' node alone (D-switch7-2): a NEW design-2 proposal is the solo tree,
     * record 54 = 1, or it is refused with reason 9 before any nonce and before the rules. (The rules refuse
     * record 52 beside record 54, gz_tree_solo_records.) A round being replayed returned above: a leaf-pair
     * factory signed before stays what it is. */
    if (mi.profile == GZ_TREE_PROFILE_D2 && !(p->has_leaf_form && p->leaf_form == GZ_TREE_LEAF_FORM_SOLO)) {   /* RULE-NODE:SOLO_REQUIRED */
        c->sg_refused++;
        if (c->sg_out && c->sg_line_st == GZ_OK)
            c->sg_line_st = sg_line(c, c->sg_out, "sign-refused-not-solo", scope, in->msg->check_id, " reason=", 9,
                                    " record54=", (uint64_t)p->has_leaf_form);
        return 9;
    }
#endif
    /* The join rule again, on the rate the host now asks to sign, before any nonce: what the member read when it
     * joined is not relied on (terms.md 9). A round being replayed returned above and is not judged. */
    if (!gz_join_rate_ok(h.terms->chain, p->tree_feerate)) {                    /* RULE-NODE:JOIN_MIN_RATE_SIGN */
        c->sg_refused++;
        if (c->sg_out && c->sg_line_st == GZ_OK)
            c->sg_line_st = sg_line(c, c->sg_out, "sign-refused-join-rate", scope, in->msg->check_id, " offered=",
                                    p->tree_feerate, " minimum=", gz_join_min_rate(h.terms->chain));
        return 9;
    }
    /* The claim delay the same way (terms.md 9): the proposal has no D of its own, so it is the one in the signed
     * terms the round is for. Refused before any nonce, so no factory is made whose channel would sign another. */
    if (!gz_claim_delay_ok(h.terms)) {                                          /* RULE-NODE:CLAIM_DELAY_SIGN */
        c->sg_refused++;
        if (c->sg_out && c->sg_line_st == GZ_OK)
            c->sg_line_st = sg_line(c, c->sg_out, "sign-refused-claim-delay", scope, in->msg->check_id, " offered=",
                                    h.terms->claim_delay, " bound=", gz_claim_delay_bound(h.terms));
        return 9;
    }
    mi.tip = c->tip;
    mi.exposures = in->exposures; mi.n_exposures = in->n_exposures;
    mi.unresolved = in->unresolved; mi.n_unresolved = in->n_unresolved;
    mi.import_build = sg_import;
    mi.import_ctx = c;
    mi.import_out = c->sg_imp;
    mi.crypto = sg_crypto(c);
    gz_tree_member_check(&mi, p, c->sg_tree, &v);
    if (v.check != GZ_CHK_OK) {
        /* Refused: the engine answers round_abort with the reason. The person is told which rule.
         * The reason is the rule's own (spec/rules.md), whatever the diagnostic mode; the
         * explanation names the rule while the side list is set (DG-2, X1). */
        uint16_t reason = gz_x_refused_by(c->sg_out, gz_rule_of_chk(v.check), scope, 0);
        c->sg_refused++;
        c->sg_refused_check = (uint32_t)v.check;
        if (c->sg_out && c->sg_line_st == GZ_OK)
            c->sg_line_st = sg_line(c, c->sg_out, "sign-refused", scope, in->msg->check_id, " rule=", (uint64_t)v.check,
                                    " reason=", reason ? reason : 1);
        return reason ? reason : 1;
    }
    /* Passed: the gate tree.checks, with how many of the checks registered for
     * the profile it checked under ran, and that profile (6.3 item 4). */
    gz_x_tree_checks(c->sg_out, scope, 0, v.ran, v.ran_profile);
    return sg_def(c, h.terms, scope, c->sg_tree, p, out) ? 0 : 1;
}

/* ---- the lobby's side of the hand-off (lobby_handoff.h) ------------------------- */

/* A call into the signing engine from inside a lobby's step: never while the engine's own call runs
 * (U1); what it appends is its own; an outcome it reports waits for the lobby to return. */
static gz_status_t sg_enter(gz_node_t *c, int what, const void *arg, const uint8_t *scope, const uint8_t *key,
                            gz_action_list_t *out)
{
    size_t start = out->count, used = out->used;
    gz_status_t st;
    if (c->busy[ENG_SIGN]) return gz_c_bug(c, ENG_SIGN);
    c->busy[ENG_SIGN] = 1;
    c->sg_defer = 1;
    c->sg_out = out; c->sg_line_st = GZ_OK;
    switch (what) {
    case 0: st = gz_sign_begin(c->sign, (const gz_sign_begin_t *)arg, out); break;
    case 1: st = gz_sign_cancel(c->sign, scope, out); break;
    default: st = gz_sign_member_left(c->sign, scope, key, out); break;
    }
    if (st == GZ_OK) st = c->sg_line_st;
    c->sg_out = NULL;
    c->sg_defer = 0;
    c->busy[ENG_SIGN] = 0;
    if (st != GZ_OK) {
        if (!c->err_area) c->err_area = gz_c_area(c, ENG_SIGN);
        return st;
    }
    for (size_t k = start; k < out->count; k++) {
        if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, ENG_SIGN);
        if (c->owner[k - c->base] < 0) c->owner[k - c->base] = (int8_t)ENG_SIGN;
    }
    c->nested_bytes += out->used - used;
    return GZ_OK;
}

/* ---- the cooperative close's calls and basis (closeslot.c) ------------------------ */

gz_status_t gz_sg_close_enter(gz_node_t *c, int what, const void *arg, const uint8_t *scope, const uint8_t *id,
                              uint8_t outcome, gz_action_list_t *out)
{
    size_t start = out->count, used = out->used;
    gz_status_t st;
    if (c->busy[ENG_SIGN]) return gz_c_bug(c, ENG_SIGN);
    if (what == 0) memcpy(c->sg_begin_scope, scope, 32);
    c->busy[ENG_SIGN] = 1;
    gz_cl_in_call(c, 1);
    c->sg_out = out; c->sg_line_st = GZ_OK;
    switch (what) {
    case 0: st = gz_sign_begin(c->sign, (const gz_sign_begin_t *)arg, out); break;
    case 1: st = gz_sign_cancel(c->sign, scope, out); break;
    default: st = gz_sign_resolve(c->sign, id, outcome, out); break;
    }
    if (st == GZ_OK) st = c->sg_line_st;
    c->sg_out = NULL;
    gz_cl_in_call(c, 0);
    c->busy[ENG_SIGN] = 0;
    if (st != GZ_OK) {
        if (!c->err_area) c->err_area = gz_c_area(c, ENG_SIGN);
        return st;
    }
    for (size_t k = start; k < out->count; k++) {
        if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, ENG_SIGN);
        if (c->owner[k - c->base] < 0) c->owner[k - c->base] = (int8_t)ENG_SIGN;
    }
    c->nested_bytes += out->used - used;
    /* what the engine reported meanwhile: the close's own, now (U1) */
    start = out->count;
    if ((st = gz_cl_drain(c, out)) != GZ_OK) return st;
    for (size_t k = start; k < out->count; k++) {
        if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, ENG_EXIT);
        if (c->owner[k - c->base] < 0) c->owner[k - c->base] = (int8_t)ENG_EXIT;
    }
    return GZ_OK;
}

/* The round's own facts, shared by both roles' basis. */
static int sg_basis_round(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, cl_basis_t *b)
{
    if (!r || r->def.purpose != 1 || r->def.n_participants < 2 || r->def.n_participants > GZ_NODE_MAX_PARTICIPANTS) return 0;
    memset(b, 0, sizeof *b);
    memcpy(b->scope, scope, 32);
    memcpy(b->funding.txid, r->def.funding_txid, 32);
    b->funding.vout = r->def.funding_vout;
    b->amount = r->def.funding_amount;
    memcpy(b->script, r->def.funding_script, 34);
    b->n_parts = r->def.n_participants;
    memcpy(b->parts, r->def.participants, sizeof b->parts[0] * b->n_parts);
    b->me = r->me;
    b->end_height = r->def.end_height;
    memcpy(b->terms_digest, r->def.terms_digest, 32);
    memcpy(b->chain, r->def.chain, 32);
    b->rate_floor = 100;
    b->rate_ceiling = 5000;
    /* the terms' version the creation was proposed under */
    if (!gz_sign_decode(r->proposal, r->proposal_len, &c->xs_msg) || c->xs_msg.kind != GZ_KIND_ROUND_PROPOSE ||
        gz_rmsg_propose_decode(c->xs_msg.records, c->xs_msg.records_len, &c->xs_prop) != GZ_RMSG_OK)
        return 0;
    b->terms_version = c->xs_prop.p.terms_version;
    return 1;
}

int gz_sg_close_basis_host(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, cl_basis_t *b)
{
    int i = sg_slot(c, scope);
    if (!c->cfg.host || !sg_basis_round(c, scope, r, b) || r->me != 0) return 0;
    b->host = 1;
    memcpy(b->host_key.key, b->parts[0].contribution_key, 33);
    if (i >= 0 && c->slots[i].host) {
        b->key_epoch = c->slots[i].key_epoch;   /* the host's factory key is the slot's pair's second */
        b->key_index = c->slots[i].key_index;
        const gz_terms_outer_t *o = &c->slots[i].lobby.h.terms;
        gz_tree_params_t prm;
        if (gz_tree_params(o, (uint32_t)b->n_parts - 1, &prm) == GZ_TREE_P_OK && prm.tree_feerate) b->rate_floor = prm.tree_feerate;
    }
    return 1;
}

int gz_sg_close_basis_member(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, cl_basis_t *b)
{
    int i = sg_slot(c, scope);
    const slot_t *s;
    gz_tree_params_t prm;   /* at function scope: no block-scope buffer for the checkers to poison */
    if (c->cfg.host || !c->sign || i < 0) return 0;
    s = &c->slots[i];
    if (s->host || !s->lobby.m.have_terms || !s->lobby.m.seat_key_saved) return 0;
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        if (r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_LIVE) continue;
        if (!sg_same(r->def.outer_digest, scope, 32) || r->def.purpose != 1) continue;
        if (funding && (!sg_same(r->def.funding_txid, funding->txid, 32) || r->def.funding_vout != funding->vout)) continue;
        if (r->me < 1 || r->me >= r->def.n_participants ||
            !sg_same(r->def.participants[r->me].factory_key, s->lobby.m.factory_key, 33))
            continue;
        if (!sg_basis_round(c, scope, r, b)) continue;
        {
            if (gz_tree_params(&s->lobby.m.terms, (uint32_t)b->n_parts - 1, &prm) == GZ_TREE_P_OK && prm.tree_feerate)
                b->rate_floor = prm.tree_feerate;
            if (s->cond.limits.max_tree_feerate) b->rate_ceiling = s->cond.limits.max_tree_feerate;
        }
        b->host = 0;
        b->host_key = s->link.remote;
        b->key_epoch = s->key_epoch;
        b->key_index = s->key_index;
        b->addr_len = s->address_len <= sizeof b->addr ? s->address_len : 0;
        memcpy(b->addr, s->address, b->addr_len);
        return 1;
    }
    return 0;
}

#ifdef GZ_TEST_KINDS
/* The test funding plan (a host node without a wallet port, in tests only): one made-up input named by the scope, check and attempt, and one
 * output of `amount` to `script`. Returns its length. */
static size_t sg_test_funding(const uint8_t scope[32], const uint8_t check[32], uint32_t attempt, uint64_t amount,
                              const uint8_t script[34], uint8_t *out)
{
    gz_sign_sha256_t s;
    uint8_t prev[32], a[4];
    size_t n = 0;
    gz_put_u32(a, attempt);
    gz_sign_tagged_init(&s, "gazpacho/test-funding");
    gz_sign_sha256_write(&s, scope, 32);
    gz_sign_sha256_write(&s, check, 32);
    gz_sign_sha256_write(&s, a, 4);
    gz_sign_sha256_done(&s, prev);
    out[n++] = 2; out[n++] = 0; out[n++] = 0; out[n++] = 0;   /* version */
    out[n++] = 1;                                               /* one input */
    memcpy(out + n, prev, 32); n += 32;
    memset(out + n, 0, 4); n += 4;                              /* its vout */
    out[n++] = 0;                                               /* no script */
    memset(out + n, 0xff, 4); n += 4;                           /* sequence */
    out[n++] = 1;                                               /* one output */
    for (int b = 0; b < 8; b++) out[n++] = (uint8_t)(amount >> (8 * b));
    out[n++] = 34; memcpy(out + n, script, 34); n += 34;
    memset(out + n, 0, 4); n += 4;                              /* lock time */
    return n;
}
#endif

/* The host's largest step for a tree (internal.h, SG_MAX_STEP_BYTES): the nonce sets of a tier to every
 * member at once, each member's message holding, for each of its items, every signer's nonce and its
 * signature (130 bytes a signer), with the message's own overhead; the saves of the step are well below
 * the margin left. A round whose step could pass the bound is not begun. */
_Static_assert(sizeof ((gz_node_t *)0)->sg_ftx == GZ_SIGN_MAX_FUNDING_TX, "the node holds any funding the engine takes");

int gz_sg_set_funding(gz_node_t *c, gz_tree_proposal_t *p, const uint8_t *tx, size_t len, const uint8_t txid[32],
                      uint32_t vout)
{
    if (!tx || len == 0 || len > sizeof c->sg_ftx) return 0;
    memcpy(c->sg_ftx, tx, len);
    p->funding_tx = c->sg_ftx;
    p->funding_tx_len = len;
    memcpy(p->funding_txid, txid, 32);
    p->funding_vout = vout;
    return 1;
}

static size_t sg_step_bytes(const gz_tree_t *t, const gz_payouts_t *ps, uint32_t n_members)
{
    size_t total = 0;
    for (uint32_t j = 0; j < n_members; j++) {
        size_t m = 256;
        for (uint16_t i = 0; i < t->n_nodes; i++)
            if (j >= t->node[i].first && j < (uint32_t)t->node[i].first + t->node[i].count)
                m += 6u + (1u + t->node[i].count) * 130u;
        for (uint16_t i = 0; ps && i < ps->n; i++)   /* B9-2: a design-2 round's payouts as well */
            if (j >= ps->p[i].first && j < (uint32_t)ps->p[i].first + ps->p[i].count)
                m += 6u + (1u + ps->p[i].count) * 130u;
        total += m + 64u;
    }
    return total;
}

/* A begin the host cannot propose: the outcome Failed, after the lobby's call (8.1). */
static gz_status_t sg_refuse_begin(gz_node_t *c, const gz_lobby_handoff_t *h, const char *why, gz_action_list_t *out)
{
    gz_sign_outcome_t o;
    memset(&o, 0, sizeof o);
    o.kind = GZ_SIGN_OUTCOME_FAILED; o.scope = h->scope; o.check_id = h->check_id; o.attempt = (uint16_t)h->attempt;
    if (!sg_queue(c, &o)) return gz_c_bug(c, ENG_SIGN);
    return sg_line(c, out, why, h->scope, h->check_id, NULL, 0, NULL, 0);
}

static gz_status_t sg_begin(void *ctx, const gz_lobby_handoff_t *h, gz_action_list_t *out)
{
    slot_t *s = ctx;
    gz_node_t *c = s->node;
    const gz_terms_outer_t *o = h->terms;
    gz_tree_proposal_t *p = &c->sg_prop;
    gz_tree_params_t prm;
    gz_sign_begin_t b;
    uint8_t internal[32], outk[32];
    size_t n;
    int d2;
    /* A member's round begins with the host's proposal; its hand-off is the accepted record (9.2). */
    if (!c->cfg.host || !s->host || h->role != 1) return GZ_OK;
    if (!h->participants || h->n_participants < 2 || h->n_participants > GZ_NODE_MAX_PARTICIPANTS || !o)
        return sg_refuse_begin(c, h, "sign-begin-refused-participants", out);
    if (h->resume && gz_rec_wait_resume(c, h->scope, h->check_id, h->attempt)) return GZ_OK;   /* RULE-NODE:REC_WAIT_RESUMED */
    /* B9-2 (docs/notes/d2-open.md 2 item 4, 3.2 R1): a design-2 lobby (term 40) proposes a design-2 tree through
     * gz_tree_d2_propose, its payouts to the seats' record-64 scripts; it never forms an INTERIM factory. */
    d2 = gz_tree_member_profile(o) == GZ_TREE_PROFILE_D2;                                  /* RULE-NODE:D2_HOST_FROM_TERM40 */
    n = (size_t)h->n_participants - 1;
    if (d2 && (!c->sg_d2 || h->n_participants < 4))
        return sg_refuse_begin(c, h, "sign-begin-refused-design2", out);
    /* B9b: a round whose channels could not all be opened would only cost its members their partial signatures */
    if (d2 && c->chp_on && gz_op_room(c, NULL) < n) return sg_refuse_begin(c, h, "sign-begin-refused-channels", out);   /* RULE-NODE:OP_ROOM */
#ifdef GZ_SOLO_TEST_BUILD
    /* SOLO-SWITCHES.md row 3, the test builds' node alone: a new design-2 factory is the solo tree, so its funding
     * is R_S(root) (terms.md 4.2b), here and in the proposal below together */
    if (d2) {
        if (gz_tree_params_solo(o, (uint32_t)n, &prm) != GZ_TREE_P_OK)                   /* RULE-NODE:SOLO_HOST_FUNDING */
            return sg_refuse_begin(c, h, "sign-begin-refused-terms", out);
    } else
#endif
    /* B0-3: a new design-2 factory is spare rule 1, so its funding is R1(root) (terms.md 4.2a) */
    if (gz_tree_params_rule(o, (uint32_t)n, d2 ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM,
                            d2 ? GZ_TREE_SPARE_RULE_1 : GZ_TREE_SPARE_RULE_0, &prm) != GZ_TREE_P_OK)   /* RULE-NODE:R1_HOST_FUNDING */
        return sg_refuse_begin(c, h, "sign-begin-refused-terms", out);
    if (!c->tip) return sg_refuse_begin(c, h, "sign-begin-refused-no-tip", out);
    for (size_t k = 0; k < h->n_participants; k++) {
        gz_tree_participant_t *q = &c->sg_parts[k];
        memcpy(q->factory_key, h->participants[k].factory_key, 33);
        memcpy(q->contribution_key, h->participants[k].contribution_key, 33);
        memcpy(q->bind_by_contribution, h->participants[k].bind_by_contribution, 64);
        if (k) memcpy(c->sg_keys[k - 1], h->participants[k].factory_key, 33);
        if (k) memcpy(c->sg_pscripts[k - 1], h->participants[k].payout_script, 34);   /* B9-2: record 64, member order */
    }
    memset(p, 0, sizeof *p);
    p->funding_script[0] = 0x51; p->funding_script[1] = 0x20;
    if (!sg_crypto(c) || !sg_crypto(c)->agg_tweak(sg_crypto(c)->ctx, c->sg_parts[0].factory_key, (const uint8_t(*)[33])c->sg_keys, n,
                                                 NULL, internal, outk))
        return sg_refuse_begin(c, h, "sign-begin-refused-keys", out);
    memcpy(p->funding_script + 2, outk, 32);
    p->purpose = 1;
    p->terms_version = h->version;
    memcpy(p->terms_digest, h->current_digest, 32);
    p->funding_amount = prm.funding_amount;
    p->funding_script_len = 34;
    if (c->fund_on) {
        /* The attempt's plan, first in the bracket (9.2 step 1): H11's `released` from the last
         * attempt's outcome. */
        gz_fund_plan_in_t pi;
        gz_fund_plan_out_t po;
        gz_status_t fst;
        int si = sg_slot(c, h->scope);
        memset(&pi, 0, sizeof pi);
        memcpy(pi.scope, h->scope, 32);
        memcpy(pi.check, h->check_id, 32);
        pi.attempt = (uint16_t)h->attempt;
        pi.amount = prm.funding_amount;
        memcpy(pi.script, p->funding_script, 34);
        pi.released = si >= 0 && c->fd_released[si];
        if ((fst = gz_fd_plan(c, &pi, out, &po)) != GZ_OK) return fst;
        if (!po.ok || !gz_sg_set_funding(c, p, po.tx, po.tx_len, po.funding.txid, po.funding.vout))
            return sg_refuse_begin(c, h, "sign-begin-refused-funding", out);
        if (si >= 0) c->fd_released[si] = 0;
    } else {
#ifdef GZ_TEST_KINDS
        /* A test-build host with no wallet port: the stand-in plan. */
        uint8_t ftx[128], txid[32];
        size_t flen = sg_test_funding(h->scope, h->check_id, h->attempt, prm.funding_amount, p->funding_script, ftx);
        gz_tx_txid(ftx, flen, txid);
        if (!gz_sg_set_funding(c, p, ftx, flen, txid, 0)) return sg_refuse_begin(c, h, "sign-begin-refused-funding", out);
#else
        return sg_refuse_begin(c, h, "sign-begin-refused-no-wallet", out);
#endif
    }
    p->participants = c->sg_parts;
    p->n_participants = h->n_participants;
    /* Each step deadline the terms' step timeout (C8 bounds both by it on the member). */
    p->nonces_due_ms = o->step_timeout_ms;
    p->sigs_due_ms = o->step_timeout_ms;
    if (d2) {
        /* B9-2: the design-2 proposal, self-checked as every member checks its path (gz_tree_d2_propose: E, the
         * tree, its payouts and record 44; one tier, the tree's items then the payouts', G1). B0-3 (owner
         * approval of 2026-12-17): spare rule 1, record 52 = 1, the funding planned above at R1(root). */
        gz_tree_d2_host_in_t di;
        gz_tree_conditions_t fc;
        sg_exit_conditions(&fc);
        memset(&di, 0, sizeof di);
        di.outer = o;
        di.tip = c->tip;
        di.consts = gz_exit_signet();
        di.funding_deadline_blocks = fc.funding_deadline_blocks;
        di.payout_scripts = (const uint8_t(*)[34])c->sg_pscripts;
        di.crypto = sg_crypto(c);
        di.tree = c->sg_tree;
        di.payouts = &c->sg_d2->ps;
        di.rec44 = c->sg_d2->rec44; di.rec44_cap = sizeof c->sg_d2->rec44;
        di.buf = c->sg_d2->buf; di.buf_cap = sizeof c->sg_d2->buf;
#ifdef GZ_SOLO_TEST_BUILD
        if (gz_tree_solo_propose(&di, p) != GZ_D2H_OK)                                   /* RULE-NODE:SOLO_HOST_PROPOSES */
            return sg_refuse_begin(c, h, "sign-begin-refused-tree", out);
#else
        if (gz_tree_d2_propose(&di, p) != GZ_D2H_OK) return sg_refuse_begin(c, h, "sign-begin-refused-tree", out);
#endif
        goto built;
    }
    p->n_tiers = 1;
    p->end_height = c->tip + o->lifetime_blocks + o->winddown_blocks;
    p->tree_anchors = 1;
    p->tree_feerate = prm.tree_feerate;
    p->lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    p->fixed_levels = prm.D;
    p->k = 1;
    p->layer_step = GZ_TREE_SLICE1_STEP;
    p->layer_states = GZ_TREE_SLICE1_STATES;
    if (!sg_tree(c, o, p, c->sg_tree)) return sg_refuse_begin(c, h, "sign-begin-refused-tree", out);
built:
    /* exit.md 4.3 (Slice 3, S3-R1): CLOSE_ANSWER_BLOCKS fits the deepest leaf's whole path and commitment;
     * refused here as the member's C8 refuses it (gz_tree_check) */
    {
        gz_exit_consts_t xc = gz_exit_signet();
        uint32_t deepest = 0, blocks = GZ_EXIT_CLOSE_ANSWER_BLOCKS;
#ifdef GZ_TEST_KINDS
        if (c->cfg.test_close_answer_blocks) blocks = c->cfg.test_close_answer_blocks;
#endif
        for (size_t dk = 0; dk < n; dk++) if (prm.depth[dk] > deepest) deepest = prm.depth[dk];
        if (!gz_exit_close_answer_ok(deepest, &xc, blocks))   /* RULE-NODE:S3_CLOSE_ANSWER_HOST */
            return sg_refuse_begin(c, h, "sign-begin-refused-close-answer", out);
    }
    if (!d2) p->tier_sizes[0] = c->sg_tree->n_nodes;
    if ((size_t)p->tier_sizes[0] > GZ_NODE_MAX_TREE) return sg_refuse_begin(c, h, "sign-begin-refused-size", out);
    if (sg_step_bytes(c->sg_tree, d2 ? &c->sg_d2->ps : NULL, (uint32_t)n) > SG_MAX_STEP_BYTES - 128u * 1024u)
        return sg_refuse_begin(c, h, "sign-begin-refused-size", out);
    memset(&b, 0, sizeof b);
    b.p = p;
    b.scope = h->scope;
    b.check_id = h->check_id;
    b.has_attempt = 1;
    b.attempt = (uint16_t)h->attempt;
    b.budget_end_ms = h->budget_end_ms;
    memcpy(c->sg_begin_scope, h->scope, 32);
    gz_status_t st = sg_line(c, out, "sign-begin", h->scope, h->check_id, " members=", n, " resume=", (uint64_t)h->resume);
    if (st != GZ_OK) return st;
    return sg_enter(c, 0, &b, NULL, NULL, out);
}

static gz_status_t sg_cancel(void *ctx, const uint8_t scope[32], uint16_t reason, gz_action_list_t *out)
{
    slot_t *s = ctx;
    gz_node_t *c = s->node;
    (void)reason;
    /* The engine's own outcome ended the lobby (the host's plan or H1 refused, D33): its round is cancelled when the
     * engine has returned, in the same bracket (gz_sg_after) */
    if (c->busy[ENG_SIGN] && !c->sg_defer) {
        c->sg_cancel_due |= 1u << (s - c->slots);                                       /* RULE-NODE:CANCEL_AFTER_OUTCOME */
        return GZ_OK;
    }
    return sg_enter(c, 1, NULL, scope, NULL, out);
}

static gz_status_t sg_left(void *ctx, const uint8_t scope[32], const uint8_t ckey[33], gz_action_list_t *out)
{
    slot_t *s = ctx;
    return sg_enter(s->node, 2, NULL, scope, ckey, out);
}

void gz_sg_signing(slot_t *s, gz_lobby_signing_t *sg)
{
    memset(sg, 0, sizeof *sg);
    sg->begin = sg_begin;
    sg->cancel = sg_cancel;
    sg->member_left = sg_left;
    sg->ctx = s;
}

/* ---- the engine interface ---------------------------------------------------------- */

static gz_status_t sg_ops_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    return gz_sign_load(((gz_node_t *)e)->sign, rec, at);
}

/* Each call of the engine with the list its builder's notices go to. */
static gz_status_t sg_ops_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    c->sg_out = out; c->sg_line_st = GZ_OK;
    gz_status_t st = gz_sign_resume(c->sign, out, more);
    c->sg_out = NULL;
    return st == GZ_OK ? c->sg_line_st : st;
}

#ifdef GZ_TEST_KINDS
/* Slice 1.5 P6e (test builds only, test_abort_after_partials). On a host, the partial signatures that
 * would complete a round (the last tier's, from the one participant still missing, on its own link)
 * are not delivered. The round is cancelled instead (gz_sign_cancel) and its lobby is told Retry,
 * with the attempt released and nobody blamed. The actions keep the order of the engine's own failed
 * attempt with a retry (host_fail_as): round_ended saved, then the lobby's outcome, then the aborts,
 * with nothing outward between the two saves. Once per incarnation (the node's memory starts again
 * at each restart from storage). 1 if it did so. */
static void sg_test_move(gz_node_t *c, gz_action_list_t *out, size_t from, size_t to)
{
    gz_action_t a = out->slots[from];
    int8_t o = c->owner[from - c->base];
    memmove(&out->slots[to + 1], &out->slots[to], (from - to) * sizeof out->slots[0]);
    memmove(&c->owner[to + 1 - c->base], &c->owner[to - c->base], (from - to) * sizeof c->owner[0]);
    out->slots[to] = a;
    c->owner[to - c->base] = o;
}

static int sg_test_abort(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out, gz_status_t *st)
{
    gz_pset_t miss;
    int last = 0, j = 0;
    gz_sign_round_t *r = NULL;
    size_t n0, n1, n2, first_out;
    if (!c->cfg.test_abort_after_partials || c->sg_test_aborted || ev->kind != GZ_EVENT_MESSAGE_RECEIVED ||
        ev->u.message.kind != GZ_KIND_ROUND_PARTIAL_SIGS ||
        !gz_sign_partials_missing(c->sign, ev->u.message.scope, &miss, &last) || !last ||
        gz_pset_count(&miss) != 1)
        return 0;
    j = gz_pset_lowest(&miss);
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS && !r; k++)
        if (c->sign->rounds[k].state == GZ_SIGN_ROUND_ACTIVE &&
            memcmp(c->sign->rounds[k].def.outer_digest, ev->u.message.scope, 32) == 0)
            r = &c->sign->rounds[k];
    /* the missing participant's own message, on its link: not a resend from one already counted. Its bytes are
     * not parsed: a malformed round_partial_sigs from that participant cancels the round as well (test builds
     * only; no check is skipped for a message that is processed, as this one never is; review A of #123, N1) */
    if (!r || j >= r->def.n_participants ||
        memcmp(ev->u.message.link.remote.key, r->def.participants[j].contribution_key, 33) != 0)
        return 0;
    c->sg_test_aborted = 1;
    n0 = out->count;
    if ((*st = gz_sign_cancel(c->sign, ev->u.message.scope, out)) != GZ_OK) return 1;
    n1 = out->count;
    for (first_out = n0; first_out < n1 && !gz_action_is_outward(&out->slots[first_out]); first_out++) {}
    if (r->state == GZ_SIGN_ROUND_FAILED && r->why == GZ_SIGN_WHY_CANCELLED) {
        gz_sign_outcome_t o;
        r->reported = 1;   /* told once, here, as report() marks it, Retry included (RULE:RETRY_TOLD) */
        r->retry_told = 1;
        memset(&o, 0, sizeof o);
        o.kind = GZ_SIGN_OUTCOME_RETRY;
        o.scope = r->def.outer_digest;
        o.check_id = r->check_id;
        o.attempt = r->attempt;
        o.round_id = r->id;
        /* the tier's nonce sets were out, every partial but one in: H11. Value 2 is a host that breaks H11 and
         * says none were, so its funding engine reuses the old plan and outpoint for the next attempt */
        o.released = c->cfg.test_abort_after_partials != 2;
        if ((*st = sg_outcome(c, &o, out)) != GZ_OK) return 1;
        n2 = out->count;
        if (n2 - c->base > GZ_NODE_LIST_ACTIONS) { *st = gz_c_bug(c, ENG_SIGN); return 1; }
        /* the lobby's actions before the aborts */
        for (size_t i = 0; i < n2 - n1; i++) sg_test_move(c, out, n1 + i, first_out + i);
        *st = sg_line(c, out, "test-abort-after-partials retry", ev->u.message.scope, r->check_id, " attempt=",
                      r->attempt, NULL, 0);
    }
    if (*st == GZ_OK)
        *st = sg_line(c, out, "test-abort-after-partials cancel", ev->u.message.scope, NULL, " missing=",
                      j < 64 ? (uint64_t)1 << j : 0, " index=", (uint64_t)j);
    return 1;
}
#endif

static gz_status_t sg_ops_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
#ifdef GZ_TEST_KINDS
    {
        gz_status_t tst = GZ_OK;
        if (sg_test_abort(c, ev, out, &tst)) return tst;
    }
#endif
    c->sg_out = out; c->sg_line_st = GZ_OK;
    gz_status_t st = gz_sign_handle(c->sign, ev, out);
    c->sg_out = NULL;
    return st == GZ_OK ? c->sg_line_st : st;
}

static const gz_engine_ops_t SG_OPS = {
    GZ_AREA_ROUND, sg_ops_load, sg_ops_resume, sg_ops_handle, SG_MAX_STEP_ACTIONS, SG_MAX_STEP_BYTES, 1,
};

const gz_engine_ops_t *gz_sg_ops(void)
{
    return &SG_OPS;
}

/* At a start, after the engine's resume: no Closing survives a start, so a kept host round is kept
 * only while its scope's lobby is Open (review A of PR 52, L3). */
static int sg_scope_open(void *ctx, const uint8_t scope[32])
{
    return sg_slot((const gz_node_t *)ctx, scope) >= 0;
}

void gz_sg_started(gz_node_t *c)
{
    if (c->sign_on) gz_sign_forget_kept_unless(c->sign, sg_scope_open, c);
}

/* The engine, at the node's init: only with a secp256k1 context (node.h). */
/* G2 (docs/notes/d2-open.md 3.2 R6; SL2-B9 B9-5): the channel part says whether commitment 0 is stored. */
static int sg_commit0(void *ctx, const gz_sign_round_t *r, gz_pset_t *missing)
{
    gz_node_t *c = ctx;
    gz_pset_t miss;
    int ok;
    memset(&miss, 0, sizeof miss);
    ok = gz_chp_commit0(c, r, &miss);
    if (missing) *missing = miss;
    /* B9-2 (d2-open.md 3.2 R4 to R6): the host holds every final signature back while a member's commitment 0
     * is missing; said once per round, with the members missing (bit j: participant j) */
    if (c->cfg.host && ok != 1 && !sg_same(c->sg_rh_round, r->id, 32) && c->sg_out && c->sg_line_st == GZ_OK) {
        uint64_t bits = 0;
        for (unsigned j = 1; j < r->def.n_participants && j < 64; j++)
            if (gz_pset_has(&miss, j)) bits |= (uint64_t)1 << j;
        memcpy(c->sg_rh_round, r->id, 32);
        c->sg_line_st = sg_line(c, c->sg_out, "release-held commit0", r->def.outer_digest, r->check_id, " missing=", bits,
                                " attempt=", r->attempt);
    }
    if (c->cfg.host && ok != 1) gz_op_due(c, r);                                          /* RULE-NODE:OP_AFTER_PARTIALS */
    return ok;
}

static int sg_commit0_saved(void *ctx, const gz_sign_round_t *r)
{
    return gz_chp_commit0_saved((const gz_node_t *)ctx, r);
}

gz_status_t gz_sg_init(gz_node_t *c)
{
    gz_sign_config_t sc;
    uint64_t tick = c->cfg.sign_tick_ms ? c->cfg.sign_tick_ms : SG_TICK_MS;
    c->sign_on = 0;
    c->sign = NULL; c->sg_tree = NULL; c->sg_imp = NULL; c->sg_d2 = NULL;
    if (!c->cfg.secp || !c->cfg.sign_mem || c->cfg.sign_mem_size < sizeof(sg_mem_t)) return GZ_OK;
    c->sign = &((sg_mem_t *)c->cfg.sign_mem)->sign;
    c->sg_d2 = &((sg_mem_t *)c->cfg.sign_mem)->d2;
    c->sg_tree = &((sg_mem_t *)c->cfg.sign_mem)->tree;
    c->sg_imp = &((sg_mem_t *)c->cfg.sign_mem)->imp;
    memset(&sc, 0, sizeof sc);
    sc.host = c->cfg.host;
    sc.ctx = c->cfg.secp;
    sc.build = sg_build;
    sc.retry = NULL;   /* every new attempt is the lobby's decision (9.2) */
    sc.build_ctx = c;
    sc.tick_ms = tick;
    sc.resend_ticks = (uint32_t)(SG_RESEND_MS / tick ? SG_RESEND_MS / tick : 1);
    sc.deadline_ticks = (uint32_t)(SG_STEP_MS / tick ? SG_STEP_MS / tick : 1);
    sc.status_ticks = sc.resend_ticks;
    sc.unfinished_ticks = (uint32_t)(SG_UNFINISHED_MS / tick ? SG_UNFINISHED_MS / tick : 1);
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_unfinished_ms)   /* tests only: a shorter unfinished deadline (Slice 1.5 S9) */
        sc.unfinished_ticks = (uint32_t)(c->cfg.test_unfinished_ms / tick ? c->cfg.test_unfinished_ms / tick : 1);
#endif
    {
        gz_tree_conditions_t fc;
        sg_exit_conditions(&fc);
        sc.funding_deadline_blocks = fc.funding_deadline_blocks;   /* C11, the deadline may_ack judged the ack at */
    }
    sc.keys = gz_sg_keys;
    if (c->cfg.round_signer.open) {
        /* The round signer (node.h): creation rounds sign through it alone; the cooperative close stays on the
         * key hook until A1b (INTERIM, D-s1a1b-13). A round signer with some hooks only: no node. */
        const gz_node_round_signer_t *p = &c->cfg.round_signer;
        if (!(p->pubs && p->sign_msg && p->nonce && p->partial && p->final && p->close)) return GZ_ERR_ARGUMENT;   /* RULE-NODE:PORT_WHOLE */
        sc.signer.pubs = sgp_pubs; sc.signer.sign_msg = sgp_sign_msg; sc.signer.open = sgp_open;
        sc.signer.nonce = sgp_nonce; sc.signer.partial = sgp_partial; sc.signer.final = sgp_final;
        sc.signer.close = sgp_close; sc.signer.ctx = c;
        sc.close_on_keys = 1;                                                          /* RULE-NODE:PORT_CLOSE_ON_KEYS */
        sc.rebuilt_ack_on_keys = 1;                                                    /* RULE-NODE:PORT_REBUILT_ACK */
    }
    sc.may_ack = gz_sg_may_ack;
    sc.damaged = gz_vs_round_damaged;   /* a start goes on, the factory is kept to its exit (journal.md 9.4) */   /* RULE-NODE:VS_DAMAGED_ROUND */
    sc.may_take = gz_sg_may_take;
    sc.guard = sg_guard;
    sc.outcome = sg_outcome;
    sc.may_sign = gz_cl_may_sign;   /* without close memory it refuses every close (reason 9) */
    sc.commit0_saved = sg_commit0_saved;   /* OF-6: the host's start at K-H3 */
    sc.commit0 = sg_commit0;        /* G2 (B9-5): the channel part's answer; design-2 rounds only */
    sc.held = sg_held;              /* G2 (B9-2): payouts_held in the ack's batch; design-2 rounds only */
    sc.reserve = sg_reserve;        /* R3 (B9-2): the channel's index in the first partial signatures' batch */
#ifdef GZ_TEST_KINDS
    sc.keep = gz_chp_keeps_round;   /* a channel's factory stays readable for the zero-balance gate (D-fix462-1) */
#endif
    sc.hook_ctx = c;
    if (gz_sign_init(c->sign, &sc, &c->ports, c->incarnation) != GZ_OK) return GZ_ERR_ARGUMENT;
    c->sign_on = 1;
    return GZ_OK;
}
