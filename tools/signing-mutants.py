#!/usr/bin/env python3
"""Rule-removed runs and mutation testing of the signing engine.

usage:
  signing-mutants.py rules   SRC BUILD...     each safety rule removed in turn: the tests must fail (a rule
                                              triaged in tools/signing-mutants.d/ as "# harmless NAME: why",
                                              tools/mutant_lists.py's form, prints TRIAGED, not SURVIVOR)
  signing-mutants.py mutants SRC BUILD... [--limit N] [--file F] [--names FILE]
                                              (--names: only the mutants named, one per line, e.g. earlier survivors;
                                              a survivor proven in tools/signing-mutants.d/ as "# proven KEY: why"
                                              prints TRIAGED, not SURVIVOR: generated_keys())
  signing-mutants.py keys    SRC [--names FILE]   the key of each mutant, for such a line; nothing is built

SRC is a checkout; each BUILD is a configured CMake build directory of its own
copy of SRC (one per parallel worker: the copy is given as BUILD/../src).
Every variant is written into a worker's copy, the engine's tests (test_signing,
its white-box and vector tests, test_close_round for the cooperative
close's round, purpose 4, and test_signing_wide, the engine at 65 participants) are rebuilt and run, and the original is put back. A
variant that does not compile is reported apart. Wrong versions live only
here, never in the library.

GZ_RUN_WRAP, if set, is a command prefix (split on spaces) put before every
build and test command, e.g. the server's load gate.
"""
import os, re, subprocess, sys, threading, queue, time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

ENGINE = ["core/signing/signing.c", "core/signing/sign_tx.c", "core/signing/round_msg.c"]
WRAP = os.environ.get("GZ_RUN_WRAP", "").split()

# rule -> (file, text on the marked line, replacement). The line is found by
# its RULE marker; the text must occur in it.
RULES = {
    "S1_SAVE_FIRST": ("emit_batch(em, recs, n);", "{}"),
    "S2_KNOWN_ROUND": ("if (r) {", "if (0) {"),
    "H11_MEMBER": ("if (!shares_input((const uint8_t (*)[36])o->fin, o->n_fin, r)) return 1;", "(void)o;"),
    "H11_EXPOSED": ("if (!shares_input((const uint8_t (*)[36])x->fin, x->n_fin, r)) return 1;", "(void)x;"),
    "ACKED_ABORT_RETRY": ("report_of(e, GZ_SIGN_OUTCOME_RETRY, r->def.outer_digest, r->check_id, r->attempt, r, 1, em);", "{}"),
    "S2_ONE_NONCE": ("if (s < 0 || r->secnonce_serial[i] || slot_has(r, i, s, GZ_SIGN_SLOT_NONCE)) return 0;", "if (s < 0) return 0;"),
    "S2_ONE_PARTIAL": ("if (s < 0 || !r->secnonce_serial[i] || slot_has(r, i, s, GZ_SIGN_SLOT_PSIG)) return 0;", "if (s < 0) return 0;"),
    "S2_PARTIAL_NEEDS_SECRET": ("if (s < 0 || !r->secnonce_serial[i] ||", "if (s < 0 ||"),   # review B, L5
    "S3_RESEND_SAVED": ("send_host_r(em, r, r->nonces_msg, r->nonces_len, GZ_RULE_SIGNING_RESEND_SAVED);", "{}"),
    "S4_FRESH_ID": ("gz_sign_sha256_write(&s, host_random, 32);", "(void)host_random;"),
    "HOST_RANDOM_MIX": ("hw.n = 32; put64(&hw, e->incarnation); put64(&hw, e->attempt_counter++);", "hw.n = 32;"),
    "RESTART_ANSWERS_ABORT": ("member_fail(e, r, GZ_SIGN_WHY_RESTARTED, &em);", "member_begin_tier(e, r, r->tier, &em);"),
    "ABORT_ONLY_BEFORE_PARTIAL": ("if (!r->ever_partial) {", "if (1) {"),
    "SIGNED_NEVER_ABORTED": ("r->state = GZ_SIGN_ROUND_UNFINISHED;", "r->state = GZ_SIGN_ROUND_ABORTED;"),
    "NONCE_SIG_COVERS_ITEM": ("gz_rmsg_nonce_hash(r->id, it->tier, (uint32_t)i, r->nonce[SLOT(r, i, s)], d);", "gz_rmsg_nonce_hash(r->id, 0, 0, r->nonce[SLOT(r, i, s)], d);"),
    "CHECK_NONCE_SIGS": ("if (!verify33(e, r->def.participants[it->signers[s]].contribution_key, nd, sig)) {", "if ((void)nd, (void)sig, 0) {"),
    "SLOT_NONCE": ("if (slot_has(r, (int)i, s, GZ_SIGN_SLOT_NONCE)) {", "if (0) {"),
    "SLOT_PSIG": ("if (slot_has(r, (int)i, s, GZ_SIGN_SLOT_PSIG)) {", "if (0) {"),
    "PARSE_NONCE_FIRST": ("!secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pn, nonce)) {", "((void)pn, 0)) {"),
    "PARSE_PSIG_FIRST": ("!secp256k1_musig_partial_sig_parse(e->cfg.ctx, &ps, p + 4) ||", ""),
    "VERIFY_PARTIAL": ("!secp256k1_musig_partial_sig_verify(e->cfg.ctx, &ps, &pn, &pk, &r->cache[i], &r->session[i])) {", "0) {"),
    "VERIFY_FINAL": ("if (!n || !gz_sign_tx_verify(e->cfg.ctx, e->work_tx, n, it->spent_amount, it->spent_script)) return 0;", "if (!n) return 0;"),
    "C10_UNRESOLVED": ("return GZ_SIGN_WHY_BUSY;", "{}"),
    "C7_OTHER_TREE": ("if (!same(e->exposures[i].tree_digest, r->def.tree_digest, 32)) return 1;", ""),
    "EXPOSURE_FIRST": ("save_exposure(e, r, t, em);", "if (0) save_exposure(e, r, t, em);"),
    "MAY_ACK": ("if (!may) {", "if (0) {"),
    # review B of PR 52, L4: no tip is not yet, never a no
    "ACK_WAITS_FOR_TIP": ("if (may < 0) return;", "{}"),
    # Slice 1 blocker C1: the partials-out fact
    "PARTIALS_OUT_HELD": ("same(r->def.outer_digest, scope, 32)) return GZ_SIGN_OUT_THIS;", "same(r->def.outer_digest, scope, 32)) return GZ_SIGN_OUT_NONE;"),
    # reviews A and B of PR 81
    "PARTIALS_OUT_HELD_SCOPE": ("unresolved_state(r->state) && same(r->def.outer_digest, scope, 32))", "unresolved_state(r->state))"),
    "PARTIALS_OUT_EVER_PARTIAL": ("if (r->ever_partial && unresolved_state(r->state)", "if (unresolved_state(r->state)"),
    "PARTIALS_OUT_FAIL_CLOSED": ("if (!x->has_scope) unknown = 1;", "if (!x->has_scope) {}"),
    "PARTIALS_OUT_EVICTED": ("else if (same(x->scope, scope, 32)) return GZ_SIGN_OUT_THIS;", "else if (same(x->scope, scope, 32)) {}"),
    "PARTIALS_OUT_EVICTED_SCOPE": ("else if (same(x->scope, scope, 32)) return", "else if (1) return"),
    "UNRESOLVED_STATES": ("|| s == GZ_SIGN_ROUND_COMPLETE;", ";"),
    "UNRESOLVED_ENDED": ("return s == GZ_SIGN_ROUND_ACTIVE ||", "return s == GZ_SIGN_ROUND_ABANDONED || s == GZ_SIGN_ROUND_LIVE || s == GZ_SIGN_ROUND_DEAD || s == GZ_SIGN_ROUND_ACTIVE ||"),
    "UNFINISHED_SAVED_TIME": ("return now > x->since_ms &&", "return 0 && now > x->since_ms &&"),
    "REPLAY_UNHELD_COMPLETE": ("x->state = GZ_SIGN_ROUND_COMPLETE;", "(void)0;"),
    "FUNDING_DEADLINE_HELD": ("r->state = GZ_SIGN_ROUND_ABANDONED;", "(void)0;"),
    "FUNDING_DEADLINE_EVICTED": ("x->state = GZ_SIGN_ROUND_ABANDONED;", "(void)0;"),
    # B-6: past the deadline, as C11, not at it
    "FUNDING_DEADLINE_PAST": ("(uint64_t)tip <= (uint64_t)r->ack_tip", "(uint64_t)tip < (uint64_t)r->ack_tip"),
    "FUNDING_DEADLINE_PAST_EVICTED": ("(uint64_t)tip <= (uint64_t)x->ack_tip", "(uint64_t)tip < (uint64_t)x->ack_tip"),
    # Slice 1.5 P6e: the read-only query of the host's missing partial signatures
    "PARTIALS_MISSING_HOST": ("if (!e || !scope || !missing || !last_tier || !e->cfg.host) return 0;", "if (!e || !scope || !missing || !last_tier) return 0;"),
    "PARTIALS_MISSING_ACTIVE": ("if (r->state != GZ_SIGN_ROUND_ACTIVE || !same(r->def.outer_digest, scope, 32)) continue;", "if (!same(r->def.outer_digest, scope, 32)) continue;"),
    "PARTIALS_MISSING_SIGNED": ("if (r->tier_state[r->tier] != GZ_SIGN_TIER_SIGNED) return 0;", "{}"),
    "PARTIALS_MISSING_LAST": ("*last_tier = r->tier + 1 == r->def.n_tiers;", "*last_tier = 1;"),
    "OLD_EPOCH_REFUSED": ("return refuse_id(e, id);", "return 1;"),
    "UNFINISHED_ABANDONED": ("r->state = GZ_SIGN_ROUND_ABANDONED;", "r->state = GZ_SIGN_ROUND_UNFINISHED;"),
    "PER_ITEM_ANSWER": ("wr32(q, (uint32_t)i); q += 4;", "wr32(q, 0u); q += 4;"),
    "HOST_VERIFY_FINAL": ("if (!len || !gz_sign_tx_verify(e->cfg.ctx, tx, len, it->spent_amount, it->spent_script)) {", "if (!len) {"),
    "DUPLICATE_KEYS": ("for (int j = 0; j < i; j++)", "for (int j = 0; j < 0; j++)"),
    "DUPLICATE_SIGNERS": ("if (s > 0 && it->signers[s] <= it->signers[s - 1]) return GZ_SIGN_WHY_INVALID_ROUND;", ""),
    "FIXED_MODE": ("if (it->mode != GZ_SIGN_MODE_KEYPATH || it->has_merkle_root > 1) return GZ_SIGN_WHY_INVALID_ROUND;", "if (it->has_merkle_root > 1) return GZ_SIGN_WHY_INVALID_ROUND;"),
    "SCRIPT_MATCH": ("if (it->spent_script[0] != 0x51 || it->spent_script[1] != 0x20 || !same(it->spent_script + 2, ser, 32)) return GZ_SIGN_WHY_INVALID_ROUND;", ""),
    "WIPE_ON_ABORT": ("wipe(r->secnonce, sizeof r->secnonce);", ""),
    "WIPE_AFTER_SIGN": ("wipe(&r->secnonce[i], sizeof r->secnonce[i]);", ""),
    "INCARNATION_MIX": ("put(&w, rnd, 32); put64(&w, e->incarnation); put64(&w, counter);", "put(&w, rnd, 32); (void)counter;"),
    "S5_CURRENT_KEY": ("if (me < 0 || (me == 0) != (e->cfg.host != 0)) return GZ_SIGN_WHY_NOT_MY_KEY;", "if (me < 0) me = e->cfg.host ? 0 : 1;"),
    "FUNDING_MATCH": ("if (it->spent_amount != d->funding_amount || !same(it->spent_script, d->funding_script, 34)) return GZ_SIGN_WHY_INVALID_ROUND;", ""),
    "HOST_SIG": ("if (!verify33(e, pr->p.participants[0].contribution_key, d32, pr->sig)) return GZ_SIGN_WHY_BAD_HOST_SIG;", ""),
    "FUNDING_TX": ("if (!same(d32, pr->p.funding_txid, 32) ||", "if (0 ||"),
    "NO_UNSET_SLOT": ("if (!slots_full(r, i, GZ_SIGN_SLOT_NONCE)) return 0;", ""),
    # review A: F2 (refused identifiers beyond the exact list), F3 (eviction order), F1 (failed until a start)
    "KNOWN_FILTER": ("for (int k = 0; k < GZ_SIGN_KNOWN_FILTER_K; k++)", "for (int k = 0; k < GZ_SIGN_KNOWN_FILTER_K; k++) if (k >= 0) return 0; else"),
    # D-fix462-1: a round the embedding still reads (keep) keeps its place; a start has room all the same
    "KEEP_ROUND": ("if (e->cfg.keep && e->cfg.keep(e->cfg.hook_ctx, r)) {", "if (0) {"),
    "KEEP_START_HAS_ROOM": ("best = running ? running : kept;", "best = running;"),
    "EVICT_SETTLED_FIRST": ("settled(r) > settled(best) ||", "0 ||"),
    "FAIL_ON_ERROR": ("e->failed = 1;", "(void)0;"),
    # review A: F7 (C1: the root needs everyone), F4 (who a member's abort blames)
    "C1_ROOT_ALL": ("if (it->n_signers != d->n_participants) return GZ_SIGN_WHY_INVALID_ROUND;", ""),
    "BLAME_FALSE_SUPERSEDED": ("return gz_pset_one(j);", "return none();"),
    # review A: F1 (the C7 set follows the save), F2 (room, never dropped), F3 (rounds that left memory)
    "C7_AFTER_SAVE": ("if (em->st == GZ_OK && !add_exposure(", "if (!add_exposure("),
    "EXPOSURE_ROOM": ("if (!exposure_room(e, r)) return GZ_SIGN_WHY_CAPACITY;", ""),
    "EXPOSURE_NOT_DROPPED": ("{ e->exposures_lost = 1; return 0; }", "return 0;"),
    "KEEP_EVICTED": ("e->exposed[i].state = state; e->exposed[i].why = r->why; e->exposed[i].ticks = 0; e->exposed[i].ack_tip = r->ack_tip;", "(void)state;"),
    "C10_EVICTED": ("if (s == GZ_SIGN_ROUND_UNFINISHED || s == GZ_SIGN_ROUND_COMPLETE || s == GZ_SIGN_ROUND_ACTIVE)", "if (s && 0)"),
    "DECODE_FIRST": ("if (!len || !gz_sign_decode(b, len, &m))", "if (!len || (gz_sign_decode(b, len, &m), 0))"),
    "WIPE_NONCE_INPUTS": ("wipe(rnd, sizeof e->work_rnd); ", ""),
    "RESOLVE_EVICTED": ("if (!(r = find(e, round_id)) && !(x = evicted(e, round_id)))", "if (!(r = find(e, round_id)))"),
    # review B: B6 (C6: children before parents), B5 (a start leaves a superseded round Unfinished)
    "C6_CHILDREN_FIRST": ("if (it->tier > d->items[j].tier) return GZ_SIGN_WHY_INVALID_ROUND;", ""),
    "REPLAY_SUPERSEDES": ("{ o->state = GZ_SIGN_ROUND_UNFINISHED; o->why = GZ_SIGN_WHY_SUPERSEDED; }", "{ }"),
    # review B: B3 and B4 (blame), B9 (resends)
    "EXCUSE_ONLY_RELEASED": ("may_have_released(o, o->why) &&", ""),
    "BLAME_EARLY_DEADLINE": ("if (reason == 4) return gz_pset_one(j);", "if (reason == 4) return none();"),
    "NONCE_MARGIN": ("if (!e->cfg.host) t += e->cfg.deadline_ticks;", ""),
    "NONCE_DUE_FROM_PROPOSAL": ("(psigs ? e->cfg.deadline_ticks : r->nonce_ticks)", "e->cfg.deadline_ticks"),
    "ANSWER_RATE": ("if (r->status_tick[j] &&", "if (0 &&"),
    # review B: B1 (what is saved is read back), B10 (a filter hit at a start), B5 (rounds that left memory,
    # across a start), B8 (Dead leaves C7), B11 (a failed start wipes)
    "ACK_BOUND": ("if (GZ_RMSG_HEADER + m->records_len > GZ_SIGN_MAX_SMALL_MSG) { e->counters[GZ_SIGN_COUNT_REJECTED]++; return; }", ""),
    "REPLAY_EXACT": ("if (known_exactly(e, id))", "if (is_known(e, id))"),
    "REPLAY_UNHELD_UNFINISHED": ("x->state = GZ_SIGN_ROUND_UNFINISHED;", "x->state = GZ_SIGN_ROUND_FREE;"),
    "EVICTED_ABANDONED": ("x->state = GZ_SIGN_ROUND_ABANDONED;", "x->state = GZ_SIGN_ROUND_COMPLETE;"),
    "DEAD_LEAVES_C7": ("if (state == GZ_SIGN_ROUND_DEAD) drop_exposure(e, round_id);", ""),
    # HH-27 (safety-rule.md C7): Dead alone leaves C7; a creation funded, not live keeps its record, live and at a
    # start (held, or left memory), and its outpoint is refused at the proposal, whatever the tree
    "DEAD_LEAVES_C7_ALONE": ("state == GZ_SIGN_ROUND_DEAD", "(state == GZ_SIGN_ROUND_DEAD || state == GZ_SIGN_ROUND_NOT_LIVE)"),
    "REPLAY_NOT_LIVE_KEPT": ("x->state = GZ_SIGN_ROUND_NOT_LIVE;", "drop_exposure(e, g[0].v);"),
    "REPLAY_NOT_LIVE_HELD": ("r->state = GZ_SIGN_ROUND_NOT_LIVE;", "r->state = GZ_SIGN_ROUND_NOT_LIVE; drop_exposure(e, r->id);"),
    "C7_NOT_LIVE_CLOSED": ("entry_state(e, i) == GZ_SIGN_ROUND_NOT_LIVE) return GZ_SIGN_OUTPUT_CLOSED;", "(entry_state(e, i), 0)) return GZ_SIGN_OUTPUT_CLOSED;"),
    # review of #434: records lost never read as open, and C7 (and records lost) asked again before the ack
    "C7_LOST_UNKNOWN": ("if (e->exposures_lost) return GZ_SIGN_OUTPUT_UNKNOWN;", ""),
    "C7_AT_ACK": ("if (closed_outpoint(e, r)) { member_refuse_ack(e, r, GZ_SIGN_WHY_OTHER_TREE, em); return; }", ""),
    "C7_LOST_AT_ACK": ("if (e->exposures_lost) { member_refuse_ack(e, r, GZ_SIGN_WHY_CAPACITY, em); return; }", ""),
    "C7_AT_PROPOSAL": ("if (closed_outpoint(e, r)) return GZ_SIGN_WHY_OTHER_TREE;", ""),
    "H11_NOT_LIVE_PASSED": ("st == GZ_SIGN_ROUND_ACTIVE;", "st == GZ_SIGN_ROUND_ACTIVE || st == GZ_SIGN_ROUND_NOT_LIVE;"),
    "FAILED_START_WIPES": ("return fail_engine(e, em.st); }", "return em.st; }"),
    "REPLAY_REVIVES": ("if (!e->cfg.host && r->state == GZ_SIGN_ROUND_UNFINISHED) r->state = GZ_SIGN_ROUND_ACTIVE;", ""),
    # P4.3 (notes/p4-3-signing-changes.md): keys through the hook, outcomes, the check and its attempts,
    # links, the budget, results kept, the hand-off's begin/cancel/left
    "WIPE_KEYS": ("wipe(&e->work_fkp, sizeof e->work_fkp);", ""),
    "KEYS_FOR_PROPOSAL": ("!take_keys(e, m->scope, e->prop.p.terms_digest, 1, purpose)) {", "0) {"),
    "KEYS_STILL_ROUNDS": ("{ drop_keys(e); return 0; }", "{ }"),
    # each half of the comparison alone (test_keys_still_rounds: the factory key, the contribution key)
    "KEYS_SAME_CONTRIBUTION": ("if (!same(e->work_ckey, r->def.participants[r->me].contribution_key, 33) ||", "if (0 ||"),
    # review B of #115: a message signed with a key taken for it alone is signed by the round's own key only
    "KEYS_SAME_CONTRIBUTION_SIGN": ("if (expect && !same(e->work_ckey, expect, 33)) {", "if ((void)expect, 0) {"),
    "KEYS_SAME_FACTORY": ("(factory && !same(e->work_fkey, r->def.participants[r->me].factory_key, 33))", "(factory && 0)"),
    "IGNORE_UNACCEPTED": ("if (why == GZ_SIGN_WHY_IGNORE) {", "if (0) {"),
    "ATTEMPT_REQUIRED": ("if (!pr->has_attempt || !pr->check_id) return GZ_SIGN_WHY_INVALID_ROUND;", ""),
    "PROPOSAL_LINK": ("return GZ_SIGN_WHY_INVALID_ROUND;", "{}"),
    "MEMBER_LINK": ("if (!r || !is_link_of(r, 0, link) || !same(m->scope, r->def.outer_digest, 32)) return;", "if (!r) return;"),
    "HOST_LINK": ("if (is_link_of(r, q, link)) j = q;", "if (q == 1) j = q;"),
    "MEMBER_REPORTS": ("if (why != GZ_SIGN_WHY_SUPERSEDED) report(", "if (0) report("),
    "MEMBER_REPORTS_FUNDING": ("report(e, GZ_SIGN_OUTCOME_FUNDING, r, 1, em);", "(void)0;"),
    "REPORT_ONCE": ("if (r->reported) return;", ""),
    # review of #133: a round given up (Retry told) and then acked still tells its lobby Funding
    "REVIVED_REPORTS_FUNDING": ("if (r->retry_told)", "if (0)"),
    # S1-A A1a part 2 (D-s1a1b-7): the engine on the signer port (test_signing_port)
    # the reason a signer refusal sends: the registry row's 1 (signing.signer, 732), through its helper (DG-2 X5)
    "SIGNER_REFUSED_IS_1": ("gz_x_signing_signer(em->out, m->scope, 0)", "4"),
    "PORT_PUBLIC_ONLY": ("if (via_port(e, purpose)) {", "if ((void)purpose, 0) {"),
    "PORT_SAME_CONTRIBUTION": ("ok = (!expect || same(e->work_ckey, expect, 33)) &&", "ok = (!expect || 1) &&"),
    "PORT_CLOSE_ON_WIPE": ("if (PORT(e)) e->cfg.signer.close(e->cfg.signer.ctx, r->sg_handle);", "(void)e;"),
    "PORT_OPEN_REFUSES": ("if (e->cfg.signer.open(e->cfg.signer.ctx, r, &h) != 1 || !h) return 0;", "e->cfg.signer.open(e->cfg.signer.ctx, r, &h);"),
    "PORT_NONCE": ("e->cfg.signer.nonce(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, own, att) != 1) {", "(e->cfg.signer.nonce(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, own, att), 0)) {"),
    "PORT_NONCE_CHECKED": ("if (!secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pub, own) || !verify33(e, ck, d, att)) {", "if (!secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pub, own) || !ck) {"),
    "PORT_PARTIAL": ("r->def.items[i].n_signers, out32) == 1 &&", "r->def.items[i].n_signers, out32) + 1 &&"),
    "PORT_PARTIAL_CHECKED": ("secp256k1_musig_partial_sig_verify(e->cfg.ctx, &ps, &pn, &fpk, &r->cache[i], &r->session[i]);", "1;"),
    "PORT_NONCE_REFUSED": ("if (e->port_refused) {", "if (0) {"),
    "PORT_MEMBER_OPEN": ("if (!port_open(e, r)) {", "if ((port_open(e, r), 0)) {"),
    "PORT_PARTIAL_REFUSED": ("e->port_refused ? GZ_SIGN_WHY_SIGNER : GZ_SIGN_WHY_BAD_NONCE", "GZ_SIGN_WHY_BAD_NONCE"),
    "PORT_REOPEN_FOR_NONCE": ("if (!port_open(e, r) || !r->sg_handle || i > 0xffff ||", "if (!r->sg_handle || i > 0xffff ||"),
    "PORT_REOPEN_FOR_ACK": ("int fin = port_open(e, r) && r->sg_handle != 0;", "int fin = r->sg_handle != 0;"),
    "PORT_FINALS_BEFORE_ACK": ("e->cfg.signer.final(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, r->final_sig[i]) != 1) fin = 0;", "(e->cfg.signer.final(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, r->final_sig[i]), 0)) fin = 0;"),
    # Equivalent, triaged in tools/signing-mutants.d/harmless.txt with its row in tools/mutant-triage-allowed.txt
    # (TRIAGED in a rules run): sign_env zeroes the signature it refuses, and the host's read-back of its own
    # proposal (load_round, as a member reads it) verifies that signature under the host's key, so the round is
    # refused there too. The check stays as the first word; test_port_refused (the host's signer refusing with a
    # good signature written out) holds the behaviour, and test_signing_wb's test_sign_env_zeroes_refused holds
    # the premise (every failing path of sign_env leaves the signature zero; review A of #383, M1).
    "HOST_PROPOSE_SIGNED": ("if (!sign_env(e, r->def.outer_digest, GZ_SIGN_MSG_PROPOSE, e->scratch + h, n, sig, 0, NULL, r->def.purpose)) {", "if ((sign_env(e, r->def.outer_digest, GZ_SIGN_MSG_PROPOSE, e->scratch + h, n, sig, 0, NULL, r->def.purpose), 0)) {"),
    "PORT_HOST_OPEN": ("if (!port_open(e, r)) {", "if ((port_open(e, r), 0)) {"),
    "PORT_WHOLE": ("if (port ? !(sp->pubs && sp->sign_msg && sp->nonce && sp->partial && sp->final && sp->close)", "if (port ? !(sp->pubs)"),
    # S1-A A1a part 2, step 2 (D-s1a1b-13, the coordinator's ruling): routing by purpose, close_on_keys (INTERIM until
    # A1b): creation rounds on the port, the cooperative close on the key hook (test_signing_route, test_close_round_route)
    "ROUTE_CLOSE_ON_KEYS": ("!(e->cfg.close_on_keys && purpose == GZ_SIGN_PURPOSE_CLOSE) &&", ""),
    # D-s1a1b-19 (INTERIM until A4): the ack of a creation round whose partials no open signer round made
    "ROUTE_HOOK_PURPOSE": ("!(e->cfg.rebuilt_ack_on_keys && purpose == ROUTE_HOOK);", "1;"),
    "ROUTE_REBUILT_ACK": ("int ack_hook = e->cfg.rebuilt_ack_on_keys && via_port(e, r->def.purpose) && r->sg_rebuilt &&", "int ack_hook = 0 &&"),
    "ROUTE_REBUILT_ACK_ONLY": ("!r->sg_partial;", "1;"),
    # review of #329, H1: the hook only for a round read back at a start (test_revived_ack_route and
    # test_revived_round_funding, per case, in test_signing_route's errors section); the signer round of a round that
    # may still be acked stays open (test_revived_ack_route in test_signing_port and test_signing_route)
    "ROUTE_REBUILT_AT_START": ("&& r->sg_rebuilt &&", "&&"),
    "REBUILT_FLAG": ("r->sg_rebuilt = 1;", "(void)0;"),
    "PORT_KEEP_REVIVABLE": ("if (r->ever_partial) wipe_nonces(r);", "if (0) wipe_nonces(r);"),
    "ROUTE_ACK_NEEDS_BOTH": ("if (cfg->rebuilt_ack_on_keys && !cfg->close_on_keys) return GZ_ERR_ARGUMENT;", "{}"),
    "PORT_PARTIAL_MADE": ("if (e->keys_port) r->sg_partial = 1;", "(void)0;"),
    # No ack routing depends on it since review of #329 (H1): wipe_secrets runs only for a round that leaves memory
    # (memset after it), is settled (resolve, abandoned, failed, aborted, the engine wiped), or was cancelled with no
    # partial out (its secret nonces gone, it can make none), none of which is acked again; a round that may still be
    # acked keeps its signer round and sg_partial (wipe_failed, PORT_KEEP_REVIVABLE). The line keeps "no handle, no
    # partial made" true in the round the engine shows (gz_sign_round_t); killed since 2026-12-23 by
    # test_signing_port's test_port_settled_wipe, which reads a settled round's memory after the call, and by
    # test_signing_wb's test_settled_wipe_key_hook (the key-hook build).
    "PORT_WIPE_MADE": ("r->sg_partial = 0;", "(void)0;"),
    "ROUTE_OPEN": ("if (!via_port(e, r->def.purpose) || r->sg_handle) return 1;", "if (!PORT(e) || r->sg_handle) return 1;"),
    "ROUTE_ABORT": ("m.purpose = purpose;", "(void)purpose;"),
    "ROUTE_PROPOSAL": ("purpose = dec ? e->prop.p.purpose : GZ_SIGN_PURPOSE_CREATION;", "purpose = GZ_SIGN_PURPOSE_CREATION;"),
    "ROUTE_REPLAY": ("gz_rmsg_propose_decode(m.records, m.records_len, &e->prop) == GZ_RMSG_OK ? e->prop.p.purpose", "0 ? e->prop.p.purpose"),
    "ROUTE_NEEDS_BOTH": ("if (cfg->close_on_keys && !(port && cfg->keys)) return GZ_ERR_ARGUMENT;", "{}"),
    "REVIVED_RELEASED": ("r->check_id, r->attempt, r, 1, em);", "r->check_id, r->attempt, r, 0, em);"),
    # review B of #137: H11 against another output of the same funding transaction; the funding input cap
    "H11_SAME_TX": ("if (same(o->def.funding_txid, r->def.funding_txid, 32)) return 1;", "{}"),
    "H11_SAME_TX_EXPOSED": ("if (same(e->exposures[i].funding.txid, r->def.funding_txid, 32)) return 1;", "{}"),
    # #141, round 3 (design row 55): an archived attempt is not consulted for H11's shared input (test_h11_archived)
    "H11_ARCHIVED_HELD": ("if (archived_id(e, o->id)) continue;", "{}"),
    "H11_ARCHIVED_EXPOSED": ("if (x->archived) continue;", "{}"),
    # #141, round 3 (B R3-2, A R3-L1): past 16, none archived (test_archive_past_max); the first 16 archived must fail
    "ARCHIVE_PAST_MAX": ("e->counters[GZ_SIGN_COUNT_IGNORED]++;", "break;"),
    # re-reviews of #137: H11 counts Abandoned (any state not settled for good), and again before signing
    "H11_SETTLED_ABANDONED": ("return st == GZ_SIGN_ROUND_FREE || st == GZ_SIGN_ROUND_DEAD;",
                              "return st == GZ_SIGN_ROUND_FREE || st == GZ_SIGN_ROUND_DEAD || st == GZ_SIGN_ROUND_ABANDONED;"),
    # re-reviews of #137, round 3: H11's shared input against Abandoned and Live attempts; the ack's depth
    # saved and read back; a dropped scope's exposure entries keep their state
    "H11_SHARED_STATES": ("st == GZ_SIGN_ROUND_COMPLETE || st == GZ_SIGN_ROUND_ABANDONED || st == GZ_SIGN_ROUND_LIVE ||",
                          "st == GZ_SIGN_ROUND_COMPLETE ||"),
    "H11_MEMBER_STATES": ("o->state != GZ_SIGN_ROUND_ABANDONED && o->state != GZ_SIGN_ROUND_LIVE", "1"),
    "ACK_DEPTH_SAVED": ("r->has_ack_depth = depth < GZ_TREE_MAX_DEPTH;", "r->has_ack_depth = 0;"),
    "ACK_DEPTH_LOADED": ("r->has_ack_depth = g[5].present;", "r->has_ack_depth = 0;"),
    "STALE_SCOPE_KEEPS_STATE": ("keep_exposed_state(e, r);", "(void)0;"),
    "H11_AT_SIGNING": ("if (!e->cfg.host && r->def.purpose == 1 && h11_refuses(e, r)) { member_fail(e, r, GZ_SIGN_WHY_H11, em); return; }", ";"),
    # The flag is read by the node's after-start pass; tests/node/mutants.txt swallowed-funding-flag-gone (the same
    # text) is killed by test_node_lobby. Since #383 killed in a signing run too: test_signing's
    # test_revived_ack_route reads the flag after a cancelled lobby's round is acked.
    "SWALLOWED_FUNDING_FLAG": ("if (r->reported) e->acked_unreported = 1;", "(void)0;"),
    # Slice 2b piece 2 (SIGNING-64.md 7.2, 8.1 E-65): each ceiling one past (review A of #275, R2 to R4)
    "ITEMS_CEILING": ("d->n_items > GZ_SIGN_MAX_ITEMS)", "d->n_items > GZ_SIGN_MAX_ITEMS + 1)"),
    "BEGIN_PARTICIPANTS_CEILING": ("b->p->n_participants > GZ_SIGN_MAX_PARTICIPANTS ||", "b->p->n_participants > GZ_SIGN_MAX_PARTICIPANTS + 1 ||"),
    "BUILT_ITEMS_CAP": ("if (d->n_items > GZ_SIGN_MAX_ITEMS) return GZ_SIGN_WHY_CAPACITY;", "{}"),
    # Slice 2b piece 3 (SIGNING-64.md 7.2, 7.3, 8.1 E-SLOTS): the slot pool's ceiling one past (killed by
    # test_signing_wide's E-SLOTS: 2,049 slots signed), and a member's own items past I_m (killed by
    # test_signing's definition damage 30)
    "SLOTS_CEILING": ("if (n_slots + it->n_signers > GZ_SIGN_MAX_SLOTS) return GZ_SIGN_WHY_CAPACITY;", "if (n_slots + it->n_signers > GZ_SIGN_MAX_SLOTS + 1) return GZ_SIGN_WHY_CAPACITY;"),
    "OWN_ITEMS_CEILING": ("if (own[j] > GZ_SIGN_MAX_OWN_ITEMS) return GZ_SIGN_WHY_CAPACITY;", "if (own[j] > GZ_SIGN_MAX_OWN_ITEMS + 1) return GZ_SIGN_WHY_CAPACITY;"),
    # reviews of #281: the I_m ceiling for the first and the last member, the exposure reader's I_m bound,
    # and the txid cache's length guard (test_signing_wb: test_own_items_each, test_exposure_over_own)
    "OWN_ITEMS_FIRST": ("if (own[j] > GZ_SIGN_MAX_OWN_ITEMS) return GZ_SIGN_WHY_CAPACITY;", "if (j > 1 && own[j] > GZ_SIGN_MAX_OWN_ITEMS) return GZ_SIGN_WHY_CAPACITY;"),
    "OWN_ITEMS_LAST": ("if (own[j] > GZ_SIGN_MAX_OWN_ITEMS) return GZ_SIGN_WHY_CAPACITY;", "if (j < d->n_participants - 1 && own[j] > GZ_SIGN_MAX_OWN_ITEMS) return GZ_SIGN_WHY_CAPACITY;"),
    "EXPOSURE_READER_OWN": ("FL(12, 72, 1, GZ_SIGN_MAX_OWN_ITEMS)", "FL(12, 72, 1, GZ_SIGN_MAX_ITEMS)"),
    # D-s2b-3-1, the transaction pool (the txid cache's own length guard is gone: the layout below comes first,
    # test_signing_wb's L-1). The ceiling one past and one short (test_signing_wide's E-POOL at the bound and the
    # bound + 1, reason 9; test_signing_wb's test_tx_pool); each layout clause (test_tx_pool, L-1); the builder
    # helper's room, item limit and full mark (test_tx_pool, E-POOL).
    "TX_POOL_CEILING": ("if (d->tx_used > GZ_SIGN_MAX_TX_BYTES) return GZ_SIGN_WHY_CAPACITY;", "if (d->tx_used > GZ_SIGN_MAX_TX_BYTES + 1u) return GZ_SIGN_WHY_CAPACITY;"),
    "TX_POOL_ITEM_MAX": ("if (x->tx_len > GZ_SIGN_MAX_TX || ", "if ("),
    "TX_POOL_OFF": ("x->tx_off > d->tx_used || x->tx_len", "x->tx_len"),
    "TX_POOL_END": ("|| x->tx_len > d->tx_used - x->tx_off)", ")"),
    # review A of #283, L-1: the natural sum form, which wraps (test_tx_pool's wrapping offsets)
    "TX_POOL_SUM": ("x->tx_off > d->tx_used || x->tx_len > d->tx_used - x->tx_off)", "(uint32_t)(x->tx_off + x->tx_len) > d->tx_used)"),
    "TX_POOL_SET_ROOM": ("|| len > GZ_SIGN_MAX_TX_BYTES - d->tx_used) {", ") {"),
    "TX_POOL_SET_ITEM": ("if (len > GZ_SIGN_MAX_TX || d->tx_used", "if (d->tx_used"),
    "TX_POOL_SET_FULL": ("d->tx_used = GZ_SIGN_MAX_TX_BYTES + 1u;", "(void)0;"),
    "FUNDING_INPUTS_CAP": ("> GZ_SIGN_MAX_FUNDING_INPUTS) return GZ_SIGN_WHY_CAPACITY;", "> 100000) return GZ_SIGN_WHY_CAPACITY;"),
    "RETRY_TOLD": ("if (kind == GZ_SIGN_OUTCOME_RETRY) r->retry_told = 1;", "(void)kind;"),
    "SUPERSEDE_OWN_CHECK": ("o->attempt < r->attempt;", "1;"),
    "BEGIN_FINISHED_IGNORED": ("(same(o->check_id, b->check_id, 32) && o->attempt == b->attempt) ||", "0 ||"),
    "ONE_ACTIVE_PER_SCOPE": ("(o->state == GZ_SIGN_ROUND_ACTIVE && same(o->def.outer_digest, b->scope, 32))) {", "0) {"),
    "NONCES_DUE_ONE_TICK": ("b->p->nonces_due_ms < e->cfg.tick_ms ||", ""),
    "BEGIN_REFUSAL_OUTCOME": ("report_of(e, GZ_SIGN_OUTCOME_FAILED, b->scope, b->check_id, b->attempt, NULL, 0, &em);", "(void)0;"),
    "BUDGET_FAILS": ("if (r->budget_end_ms && now_ms >= r->budget_end_ms) {", "if (0 && now_ms) {"),
    # re-reviews of #137, round 4: no attempt after an abandonment (held, from an exposure entry), the watch budget's
    # place, both at the proposal and before the first partial signature; field 12 never on a host's record
    "NO_ATTEMPT_AFTER_ABANDONED": ("if (same(o->def.outer_digest, scope, 32)) return 1;", "(void)o;"),
    "NO_ATTEMPT_AFTER_ABANDONED_EXPOSED": ("if (!x->has_scope || same(x->scope, scope, 32)) return 1;", "(void)x;"),
    "WATCH_BUDGET_PLACE": ("return e->cfg.may_take && !e->cfg.may_take(e->cfg.hook_ctx, r);", "return 0;"),
    "WATCH_BUDGET_AT_PROPOSAL": ("if (pr->p.purpose == 1 && budget_refuses(e, r)) return GZ_SIGN_WHY_WATCH_BUDGET;", ";"),
    "WATCH_BUDGET_AT_SIGNING": ("member_fail(e, r, GZ_SIGN_WHY_WATCH_BUDGET, em); return;", "{}"),
    "FAIL_SAVE_REPORT_ABORTS": ("else if (outcome) host_retry(e, r, released, em);", "else if (0 && outcome) host_retry(e, r, released, em);"),
    "EARLY_NONCES": ("early = !count_items(r, j, t);", "early = !count_items(r, j, t) && 0;"),
    "BLAME_RESTART_WITHOUT_NONCES": ("if (!holds_nonces_of(r, j)) return gz_pset_one(j);", "if (0 && !holds_nonces_of(r, j)) return gz_pset_one(j);"),
    "EXCUSE_RESTART_ONCE": ("if (excused_before(e, r, j)) return gz_pset_one(j);", "if (0 && excused_before(e, r, j)) return gz_pset_one(j);"),
    # audit e2e, H1: C7 for rounds in their nonce step, and again at signing (signing-round.md 6 step 5)
    "C7_NONCE_STEP": ("return GZ_SIGN_WHY_OTHER_TREE;", "continue;"),
    "C7_AT_SIGNING": ("member_fail(e, r, GZ_SIGN_WHY_OTHER_TREE, em); return;", ";"),
    "EXCUSE_KEPT": ("if (o->used && o->released &&", "if (0 &&"),
    "KEEP_HOST_RESULTS": (")) keep_round(e, best);", ") && 0) keep_round(e, best);"),
    "EXPOSURE_PER_ROUND": (" && same(e->exposed[i].round_id, round_id, 32)) break;", ") break;"),
    "RESUME_LOADED_ONLY": (" || r->seq > e->resume_seq) continue;", ") continue;"),
    "CANCEL_FAILS_ROUND": ("host_fail_as(e, r, none(), GZ_SIGN_WHY_CANCELLED, 0, &em);", "(void)0;"),
    "CANCEL_WIPES": ("wipe_failed(e, &e->rounds[i]);", ""),
    "LEFT_ONLY_WHILE_OWING": ("if (!gz_pset_has(&owes, j)) return GZ_OK;", "(void)owes;"),
    # #123's S9: the host's abort to a member in Signed, or holding the last result, makes it Unfinished
    "HOST_ABORT_SIGNED": (" || r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED ||", " ||"),
    "HOST_ABORT_RESULT_HELD": ("r->tier_state[r->tier] == GZ_SIGN_TIER_DONE))", "0))"),
    # revclose1 M1: the cooperative close's round, purpose 4 (spec/close.md 5 to 7); killed by test_close_round
    "H11_CREATION_ONLY": ("o->def.purpose == GZ_SIGN_PURPOSE_CLOSE || settled_for_good(o->state) ||", "settled_for_good(o->state) ||"),
    "H11_CREATION_ONLY_EXPOSED": (" || x->purpose == GZ_SIGN_PURPOSE_CLOSE) continue;", ") continue;"),
    "CLOSE_PROFILE_ONLY": ("pr->creation_records || ", ""),
    "CLOSE_NO_HOOK": (" || (!e->cfg.host && !e->cfg.may_sign)", ""),
    "CLOSE_PRIOR_LIST": (" in.n_prior++;", ""),
    "CLOSE_PRIOR_UNHELD": ("return GZ_SIGN_WHY_BUSY;", "{}"),
    "CLOSE_ONE_ITEM": ("return GZ_SIGN_WHY_INVALID_ROUND;", "{}"),
    "CLOSE_C10_GUARD": ("if (!replay && !e->cfg.host && close) {", "if (0 && close) {"),
    "CLOSE_C10": ("return GZ_SIGN_WHY_BUSY;", "{}"),
    "CLOSE_C10_EXPOSED": ("return GZ_SIGN_WHY_BUSY;", "{}"),
    "CLOSE_NO_HOOK_AT_SIGNING": (" : 9;", " : 0;"),
    "CLOSE_CHECKS_AT_SIGNING": ("if (no) {", "if (0 && no) {"),
    "CLOSE_HELD_AT_RESULT": ("r->state = GZ_SIGN_ROUND_COMPLETE;", "(void)0;"),
    "CLOSE_NO_ACK": ("if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) return;", "if (0) return;"),
    "CLOSE_HELD_NO_RESEND": ("if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE && r->state == GZ_SIGN_ROUND_COMPLETE) return;", "if (0) return;"),
    "CLOSE_HOST_DONE": ("r->state = GZ_SIGN_ROUND_DONE;", "(void)0;"),
    "REPLAY_IS_CLOSE": ("is_close ? GZ_SIGN_PURPOSE_CLOSE : GZ_SIGN_PURPOSE_CREATION);", "GZ_SIGN_PURPOSE_CREATION);"),
    "REPLAY_HELD": ("r->state = GZ_SIGN_ROUND_COMPLETE;", "(void)0;"),
    "CLOSE_HOST_REPLAY_DONE": ("e->cfg.host && r->def.purpose == GZ_SIGN_PURPOSE_CLOSE ? GZ_SIGN_ROUND_DONE", "0 ? GZ_SIGN_ROUND_DONE"),
    "CLOSE_NOT_ABANDONED": (" && r->def.purpose != GZ_SIGN_PURPOSE_CLOSE &&", " &&"),
    "CLOSE_NOT_ABANDONED_EXPOSED": (" || x->purpose == GZ_SIGN_PURPOSE_CLOSE) continue;", ") continue;"),
    # revclose1 L1: a close ends only by the chain, never Abandoned or not-live, nor by a stale seat's drop
    "CLOSE_RESOLVE_CHAIN_ONLY": ("if (purpose == GZ_SIGN_PURPOSE_CLOSE &&", "if (0 && purpose == GZ_SIGN_PURPOSE_CLOSE &&"),
    "CLOSE_STALE_KEEPS": ("if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) {", "if (0) {"),
    "CLOSE_STALE_GONE_KEEPS": ("e->exposed[k].purpose != GZ_SIGN_PURPOSE_CLOSE &&", ""),

    # Design 2, piece G2 (exit.md 3.3): the release order and the ack.
    "D2_MEMBER_RELEASE_ORDER": ("if (r->def.design2 && !commit0_ok(e, r, NULL)) {", "if (0) {"),
    "D2_ACK_AFTER_COMMIT0": ("if (!commit0_ok(e, r, NULL)) {", "if (0) {"),
    "D2_ACK_HELD": ("if (n_held == 0 || n_held > GZ_SIGN_MAX_HELD_RECS) {", "if (0) {"),
    "D2_HELD_IN_ACK_BATCH": ("emit_batch(em, recs, 1 + n_held);", "emit_batch(em, recs, 1);"),
    "D2_HOST_RELEASE_ORDER": ("return !r->def.design2 || commit0_ok(e, r, NULL);", "return (void)e, (void)r, 1;"),
    # SL2-B9 B9-2 (d2-open.md 3.2 R3): the member's channel index reserved before its first partial signature;
    # killed by test_signing's test_g1_payouts_signed and test_g1_reserve_refused
    # B9b, the openings (docs/notes/d2-open.md 6): killed by test_g2_opening
    "D2_OPENING_STEP": ("if (r->def.design2 && host_waiting_release(r)) r->ticks = 0;", "(void)r;"),
    "D2_OPENING_FAILS_ALL": ("if (!host_waiting_release(r)) return GZ_OK;", "{}"),
    "D2_OPENING_NO_ACK": ("member_refuse_ack(e, r, GZ_SIGN_WHY_OPENING, &em);", "{}"),
    # B9b's second part, the host's saved result and its resume (d2-open.md 3.2 R4, 6.1 OF-6): killed by
    # test_g2_host_kills, test_g2_host_killed_anywhere and test_g2_saved_waits
    "D2_SAVED_WAITS": ("(r->result_saved || none_missing(r, 1));", "none_missing(r, 1);"),
    "D2_RESULT_SAVED": ("        host_combine(e, r, 0, em); ", "        return; "),
    "D2_SAVED_TAKES_NONE": ("if (r->result_saved) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; return; }", "{}"),
    "D2_SAVED_ASKS_NONE": ("if (r->state != GZ_SIGN_ROUND_ACTIVE || r->result_saved) return;", "if (r->state != GZ_SIGN_ROUND_ACTIVE) return;"),
    "D2_SAVED_BLAME": ("r->result_saved ? none() : members_missing(r, psigs);", "members_missing(r, psigs);"),
    "D2_RESUMED_BLAMES_NONE": ("psigs && r->def.design2 && !r->resumed) ", "psigs && r->def.design2) "),
    "D2_RESUME_AT_KH3": ("if (r->state == GZ_SIGN_ROUND_ACTIVE && host_resumes(e, r)) {", "if ((void)host_resumes, 0) {"),
    "D2_RESUME_WHOLE": ("for (int i = 0; i < r->def.n_items; i++) if (!r->have_final[i]) return 0;", "{}"),
    "D2_RESUME_COMMIT0": ("return e->cfg.commit0_saved && e->cfg.commit0_saved(e->cfg.hook_ctx, r) == 1;", "return (void)e, 1;"),
    "D2_RESERVE_AT_R3": ("if (r->def.design2 && r->def.purpose == GZ_SIGN_PURPOSE_CREATION && !r->ever_partial) {", "if (0) {"),

    # Slice 2b piece 1 (SIGNING-64.md 7.1, 7.6): the host's blamed set read back from round_ended field 8,
    # in either form; killed by test_signing's test_sets_saved
    "ENDED_BLAMED_SET": (" || !gz_pset_get(&r->blamed, g[3].v, g[3].len)) return 0;", ") return 0;"),
    # review A of #268, L-1: a blamed member outside the round fails the start
    "ENDED_BLAMED_IN_ROUND": ("if (!within_round(&r->blamed, r->def.n_participants)) return 0;", "(void)within_round;"),
}


def rule_variants(src):
    path = os.path.join(src, "core/signing/signing.c")
    text = open(path).read().split("\n")
    out = []
    for name, (old, new) in RULES.items():
        lines = [i for i, l in enumerate(text) if re.search(r"RULE:" + name + r"\b", l)]
        if len(lines) != 1 or old not in text[lines[0]]:
            out.append((name, None, None))
            continue
        t = list(text)
        t[lines[0]] = t[lines[0]].replace(old, new, 1)
        out.append((name, "core/signing/signing.c", "\n".join(t)))
    return out


OPS = [(r"==", "!="), (r"!=", "=="), (r"<=", "<"), (r">=", ">"), (r"(?<![<>=!-])<(?![<=])", "<="),
       (r"(?<![<>=-])>(?![>=])", ">="), (r"&&", "||"), (r"\|\|", "&&"), (r"return 1;", "return 0;"),
       (r"return 0;", "return 1;"), (r"\+ 1\b", "- 1"), (r"- 1\b", "+ 1"), (r"!(?=[a-z(])", "")]


def code_lines(text):
    """Indexes of lines that hold executable code worth mutating."""
    out, depth = [], 0
    for i, l in enumerate(text):
        s = l.strip()
        if depth > 0 and s and not s.startswith(("/*", "*", "//", "#")) and "RULE-SKIP" not in s:
            out.append(i)
        depth += l.count("{") - l.count("}")
    return out


FUNCTION = re.compile(r"^[A-Za-z_][\w\s*]*?\b(\w+)\(")


def functions(text):
    """The function each line stands in ("-" outside one): the last name before a "(" that starts a line at depth 0."""
    out, depth, name = [], 0, "-"
    for l in text:
        if depth == 0:
            m = FUNCTION.match(l)
            if m: name = m.group(1)
        out.append(name)
        depth += l.count("{") - l.count("}")
    return out


def generated_keys(src):
    """{mutant name: key} of every mutant of a `mutants` run. A key names the mutant by what it changes, never by its
    line number: FILE/FUNCTION/HASH, HASH being tools/mutant_lists.py's identity() of the file, the function, the
    line's code (without its comment and indent), the mutation, and which of the function's lines of that very text
    it is, of how many. So a line that only moves keeps its key, and one that changes, moves to another function or
    gets a twin in its own loses it, and its proof with it. What a key does not see is a change of another line the
    proof rests on."""
    out = {}
    for f in ENGINE:
        text = open(os.path.join(src, f)).read().split("\n")
        fn = functions(text)
        code = [l.split("/*")[0].strip() for l in text]
        twins = {}
        for i in code_lines(text):
            twins.setdefault((fn[i], code[i]), []).append(i)
        for name, rel, _ in mutant_variants(src, f):
            where, op = name.split(" ", 1)
            i = int(where.rsplit(":", 1)[1]) - 1
            same = twins[(fn[i], code[i])]
            out[name] = "%s/%s/%s" % (os.path.basename(f), fn[i], mutant_lists.identity(
                f, fn[i] + "\n" + code[i], op, "%d/%d" % (same.index(i) + 1, len(same))))
    return out


def key_ids(keys):
    """{key: its hash} for the guarded allow list (tools/mutant_lists.py), from generated_keys()."""
    return {k: k.rsplit("/", 1)[1] for k in keys.values()}


def proven_of(src, keys):
    """The honoured proofs of a mutants run: tools/signing-mutants.d/'s "# proven KEY: why" lines, less any
    tools/mutant_lists.py refuses (no written reason, or no matching row of the guarded allow list)."""
    proven = mutant_lists.harmless(os.path.join(src, "tools", "signing-mutants.py"), folder_only=True,
                                   mark=mutant_lists.PROVEN)
    return mutant_lists.honoured("signing", src, proven, key_ids(keys))


def mutant_variants(src, only=None):
    out = []
    for f in ENGINE:
        if only and only not in f:
            continue
        text = open(os.path.join(src, f)).read().split("\n")
        for i in code_lines(text):
            line = text[i]
            code = line.split("/*")[0]
            for pat, rep in OPS:
                m = re.search(pat, code)
                if m:
                    t = list(text)
                    t[i] = code[:m.start()] + rep + code[m.end():] + line[len(code):]
                    out.append(("%s:%d %s->%s" % (f, i + 1, pat, rep), f, "\n".join(t)))
            s = code.strip()
            if s.endswith(";") and not s.startswith(("return", "if", "for", "while", "else", "case", "default", "uint", "int ",
                                                      "size_t", "const", "gz_", "secp256k1_", "wr_t", "emit_t", "static", "volatile")):
                t = list(text)
                t[i] = ""
                out.append(("%s:%d delete" % (f, i + 1), f, "\n".join(t)))
    return out


def rule_ids():
    """{rule: tools/mutant_lists.py identity()} of each rule's removal: the marked line's text and its replacement."""
    return {name: mutant_lists.identity("core/signing/signing.c", old, new) for name, (old, new) in RULES.items()}


def triage_of(src):
    """The honoured triage of a rules run: tools/signing-mutants.d/'s "# harmless NAME: why" lines, less any
    tools/mutant_lists.py refuses (no written reason, or no matching row of the guarded allow list)."""
    triaged = mutant_lists.harmless(os.path.join(src, "tools", "signing-mutants.py"), folder_only=True)
    return mutant_lists.honoured("signing-rules", src, triaged, rule_ids())


def run_variant(build, rel, text, args, timeout):
    src = os.path.join(build, "..", "src")
    path = os.path.join(src, rel)
    orig = open(path).read()
    try:
        open(path, "w").write(text)
        b = subprocess.run(WRAP + ["cmake", "--build", build, "--target", "test_signing", "test_signing_wb", "test_round_msg", "test_bip341", "test_bip327",
                                   "test_c7_audit", "test_close_round", "test_signing_wide", "test_signing_port",
                                   "test_signing_route", "test_close_round_route"],
                           capture_output=True, timeout=3600)
        if b.returncode != 0:
            return "no-compile", ""
        try:
            env = dict(os.environ, GZ_STOP_ON_FAIL="1")
            # the standards' vectors and the white-box guards first (seconds), then the whole suite
            # the signer port's own section (seconds) early; the whole suite on the port last
            for exe, a in (("test_bip341", []), ("test_bip327", []), ("test_round_msg", []), ("test_signing_wb", []), ("test_close_round", []),
                           ("test_signing_port", ["port"]), ("test_close_round_route", []), ("test_signing_route", ["port"]),
                           ("test_signing", args), ("test_c7_audit", []), ("test_signing_wide", []),
                           ("test_signing_port", args), ("test_signing_route", args)):
                t = subprocess.run(WRAP + [os.path.join(build, exe)] + a, capture_output=True, timeout=timeout, env=env)
                if t.returncode != 0:
                    fails = sorted(set(re.findall(r"FAIL \S+/(\w+\.[ch]:\d+)", t.stdout.decode(errors="replace"))))
                    return "killed", ",".join(fails[:6]) or exe
            return "survived", ""
        except subprocess.TimeoutExpired:
            return "killed", "timeout"
    finally:
        open(path, "w").write(orig)


def main():
    mode, src, builds = sys.argv[1], sys.argv[2], []
    limit, only, args, names = None, None, [], None
    rest = sys.argv[3:]
    while rest:
        a = rest.pop(0)
        if a == "--limit": limit = int(rest.pop(0))
        elif a == "--file": only = rest.pop(0)
        elif a == "--names": names = set(l.strip() for l in open(rest.pop(0)) if l.strip())
        else: builds.append(a)
    if mode == "keys":
        for n, k in generated_keys(src).items():
            if names is None or n in names: print("%s  %s" % (k, n))
        return
    if mode == "rules":
        variants, args, timeout = rule_variants(src), [], 5400
        if names is not None: variants = [v for v in variants if v[0] in names]
    else:
        variants, args, timeout = mutant_variants(src, only), [], 5400   # the full suite, stopping at the first failing section
        if names is not None: variants = [v for v in variants if v[0] in names]
        if limit: variants = variants[:limit]
    q = queue.Queue()
    for v in variants: q.put(v)
    results, lock = [], threading.Lock()

    def worker(build):
        while True:
            try: name, rel, text = q.get_nowait()
            except queue.Empty: return
            if rel is None:
                r = ("marker-missing", "")
            else:
                r = run_variant(build, rel, text, args, timeout)
            with lock:
                results.append((name, r))
                print("%-60s %s %s" % (name, r[0], r[1]), flush=True)

    start = time.time()
    threads = [threading.Thread(target=worker, args=(b,)) for b in builds]
    for t in threads: t.start()
    for t in threads: t.join()
    counts = {}
    for _, (k, _) in results: counts[k] = counts.get(k, 0) + 1
    print("SUMMARY %s: %s in %.0f s" % (mode, counts, time.time() - start))
    # A rules run reads the triage of tools/signing-mutants.d/ alone (tools/mutant_lists.py's form; never a line of
    # this file: review A of #383, L2). A triage is honoured only with a written reason and a row of the guarded
    # allow list naming the rule's present text (tools/mutant_lists.py, GUARDED; review A of #383, H1, M1): it then
    # prints TRIAGED with its reason; any other prints REFUSED and its survivor stays a SURVIVOR. A triage line
    # naming no rule fails a whole run (ORPHAN), and one naming a killed rule fails any run (STALE).
    # A mutants run reads the "# proven KEY: why" lines there the same way, under the guard's tool name "signing".
    keys = {} if mode == "rules" else generated_keys(src)
    if mode == "rules": triaged = triage_of(src)
    else:
        proven = proven_of(src, keys)
        triaged = {n: "%s (%s)" % (proven[k], k) for n, k in keys.items() if k in proven}
    killed = [name for name, (k, _) in results if k == "killed"]
    survived = [name for name, (k, _) in results if k == "survived"]
    if mode == "rules":
        _, orphans = mutant_lists.triage_report(list(RULES), killed, survived, triaged, names is None, "signing-rules")
    else:
        for n in killed:
            if n in triaged: print("STALE mutant: %s" % n)
        _, orphans = mutant_lists.triage_report(list(keys.values()), [keys[n] for n in killed], [], proven,
                                                names is None and not only and not limit, "signing")
    for name, (k, _) in sorted(results):
        if k == "survived" and name in triaged:
            print("TRIAGED %s %s: %s" % (name, "harmless" if mode == "rules" else "proven", triaged[name]))
        elif k in ("survived", "marker-missing"): print("SURVIVOR" if k == "survived" else "MISSING", name)
    if orphans:
        print("FAIL: %d triage line(s) naming no %s or a killed one: %s"
              % (len(orphans), "rule" if mode == "rules" else "mutant", " ".join(orphans)))
        sys.exit(1)
    # A rule whose marker or text no longer matches the code is not checked at all: never a quiet pass.
    if counts.get("marker-missing"):
        print("FAIL: %d rule(s) whose marker or text no longer matches the code" % counts["marker-missing"])
        sys.exit(1)


if __name__ == "__main__":
    main()
