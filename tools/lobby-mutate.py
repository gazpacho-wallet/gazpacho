#!/usr/bin/env python3
"""Mutation testing of core/lobby (docs/ENGINEERING-CHECKLIST.md items 8 and 29).

Breaks the lobby engine in many small ways, one at a time, rebuilds it with
the sanitizers, runs the lobby tests and reports every mutant no test kills.

Operators: == and !=, < <= > >=, && and ||, return 0 and 1, a dropped logical
not, an integer constant plus one, and the removal of a one-line statement
that saves, sends, sets state, writes a record's field or returns early.

Beside those, a list of named mutants (NAMED below) for the rules of contract
v2 that the operators do not reach in one step: the member's link check, the
scope and largest-size checks of restore, the fields a record may have, the
free locked/ready pair, the four conditions of gz_lobby_member_accepted, the
budget timer that is not set in Signing, the signing gate, the refusal's
DISCONNECT and CONNECT, a port that will not sign. Each is an exact piece of
core/lobby's text and its replacement: the tool stops at once if one no longer
applies exactly once, so the list cannot rot silently when the code moves.

A line mutant's name gives the column it changed (@N), and the results
give the mutated line after `now:`. Each test runs in its own process group and the whole group is killed on a
timeout (item 29).

usage: lobby-mutate.py REPO SECP_SRC SECP_LIB OUTDIR [WORKERS] [FILE,FILE...]
       FILE may be `named`: only the named mutants (alone, or with files).
       MUT_LINES=FILE (environment): only the line mutants of the lines it lists, one `name.c:N` a line (for
       example the lines a change added), and of the named mutants only those whose description starts with
       "invite".
"""
import os, re, shutil, signal, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

REPO, SECP_SRC, SECP_LIB, OUT = sys.argv[1:5]
WORKERS = int(sys.argv[5]) if len(sys.argv) > 5 else 4
ONLY = sys.argv[6].split(",") if len(sys.argv) > 6 else None
FILES = ["act.c", "fit.c", "host.c", "member.c", "wire.c"]


def tree_sources():
    """core/tree's sources, never mutated here, as gazpacho_lobby links them:
    GZ_TREE_SOURCES of core/tree/CMakeLists.txt, so a file core/tree gains is
    linked here too (payout.c and gate.c once were not, and the baseline
    stopped linking)."""
    text = open(f"{REPO}/core/tree/CMakeLists.txt").read()
    m = re.search(r"set\(GZ_TREE_SOURCES\s([^)]*)\)", text)
    names = re.findall(r"\$\{GZ_TREE_DIR\}/(\w+)\.c\b", m.group(1)) if m else []
    if not names:
        sys.exit("baseline: core/lobby does not build: no GZ_TREE_SOURCES in core/tree/CMakeLists.txt")
    return names


TESTS = [  # fastest first; a mutant is killed by the first that fails
    ["{q}/test_lobby_vectors"],
    ["{q}/test_lobby_invite"],
    ["{q}/test_lobby_invite", "hostile", "4000", "7"],
    ["{q}/test_lobby_v2"],
    ["{q}/test_lobby_d2"],
    ["{q}/test_lobby_reserve"],
    ["{q}/test_lobby"],
    ["{q}/test_lobby_hostile", "20000", "3"],
    ["python3", "-I", "{repo}/tests/lobby/lobby_model.py", "check", "{q}/lobby_model_driver", "20000", "3"],
    ["{q}/fuzz_lobby", "20000", "5"],
    ["{q}/fuzz_lobby_seq", "1500", "5"],
    ["{q}/test_lobby_sim_fast", "20", "0"],
    ["{q}/test_lobby_sim_fast", "20", "1"],
    ["{q}/test_lobby_sim_fast", "20", "2"],
]
SWAPS = [("==", "!="), ("!=", "=="), (" <= ", " < "), (" < ", " <= "), (" >= ", " > "), (" > ", " >= "),
         ("&&", "||"), ("||", "&&"), ("return 1;", "return 0;"), ("return 0;", "return 1;")]
DELETE = re.compile(r"^\s*(TRY\(|if \(.*\) TRY\(|[a-z]+->[a-z_\[\]0-9.]+ = |memcpy\(|return GZ_OK;|"
                    r"gz_lw_put\(|gz_lr_put\(|gz_lr_int\(|gz_lobby_enc_|[a-z_]+\+\+;)")


# Named mutants: (file, what it breaks, the exact text, its replacement).
NAMED = [
    # re-reviews of #137, round 4: the watch budget's unready (reason 4, saved once) and its drop (one batch, reason 1)
    ("member.c", "budget: answers the check",
     "if (m->budget.blocked && m->budget.blocked(m->budget.ctx, m->scope)) {",
     "if (0) {"),
    ("member.c", "budget: unready saved at every check",
     "if (!m->ready && m->unready_reason == 4) return send_reason(m, GZ_KIND_UNREADY, 4, out);",
     "(void)0;"),
    ("member.c", "watch_dropped apart from the leave's end",
     "TRY(gz_la_save(out, recs, sizeof recs / sizeof recs[0]));",
     "TRY(gz_la_save(out, recs, 1)); TRY(gz_la_save(out, recs + 1, 1));"),
    ("member.c", "watch_dropped leave as the person's",
     "return send_reason(m, GZ_KIND_LEAVE, 1, out);",
     "return send_reason(m, GZ_KIND_LEAVE, 2, out);"),
    # the member takes inputs only on its own link (our key, the pinned host key)
    ("member.c", "link check: any local key",
     "if (memcmp(in->link.local.key, m->ckey, 33) != 0 || memcmp(in->link.remote.key, m->host_key, 33) != 0)",
     "if (memcmp(in->link.remote.key, m->host_key, 33) != 0)"),
    ("member.c", "link check: any remote key",
     "if (memcmp(in->link.local.key, m->ckey, 33) != 0 || memcmp(in->link.remote.key, m->host_key, 33) != 0)",
     "if (memcmp(in->link.local.key, m->ckey, 33) != 0)"),
    # an acked attempt the host gave up: only that check's Retry leaves Funding (spec section 10, C10)
    ("member.c", "funding left on any check's retry",
     "(m->round_state == GZ_LOBBY_FUNDING && (outcome != GZ_LOBBY_ROUND_RETRY || !funded_by(m, check_id))))",
     "(m->round_state == GZ_LOBBY_FUNDING && outcome != GZ_LOBBY_ROUND_RETRY))"),
    ("member.c", "funding never left",
     "(m->round_state == GZ_LOBBY_FUNDING && (outcome != GZ_LOBBY_ROUND_RETRY || !funded_by(m, check_id))))",
     "(m->round_state == GZ_LOBBY_FUNDING))"),
    # review of #137: Funding names its check; the funded check's Retry leaves Funding
    ("member.c", "funding taken for any check",
     "if (outcome == GZ_LOBBY_ROUND_FUNDING && check_id && !holds_check(m, check_id) && check_in_flight(m))",
     "if (0)"),
    ("member.c", "funded check not saved",
     "if (outcome == GZ_LOBBY_ROUND_FUNDING && check_id) gz_lr_put(&w, 6, check_id, 32);",
     ""),
    ("member.c", "funded check not restored",
     "m->has_funded_check = x[0] == GZ_LOBBY_FUNDING && f.v[3];",
     "m->has_funded_check = 0;"),
    ("member.c", "funded check: the held one only",
     "if (m->has_funded_check) return memcmp(m->funded_check, check, 32) == 0;",
     ""),
    # re-review A of #137, L4: restored in Funding, only the funded check's Retry leaves it
    ("member.c", "restore: Funding left by any held check",
     "if (fund ? funded_by(m, f.v[3]) : holds_check(m, f.v[3])) {",
     "if (fund ? funded_by(m, f.v[3]) || holds_check(m, f.v[3]) : holds_check(m, f.v[3])) {"),
    # restore: the record's scope
    ("member.c", "restore: any scope",
     "!gz_lf_read(rec->bytes.data, rec->bytes.len, m->scope, &f) ||",
     "!gz_lf_read(rec->bytes.data, rec->bytes.len, NULL, &f) ||"),
    ("host.c", "restore: any scope",
     "rec->type == GZ_REC_LOBBY_OPENED || h->state == GZ_LOBBY_UNKNOWN ? NULL : h->scope, &f) ||",
     "rec->type == GZ_REC_LOBBY_OPENED || h->state == GZ_LOBBY_UNKNOWN ? NULL : NULL, &f) ||"),
    ("act.c", "a record's scope: any 32 bytes compared",
     "return !scope || memcmp(f->v[1], scope, 32) == 0;",
     "return !scope || memcmp(f->v[1], scope, 31) == 0;"),
    # restore: the largest size of each record type
    ("host.c", "restore: no largest size",
     "if (len > gz_lobby_rec_max(rec->type) ||\n        !gz_lf_read(p, len,",
     "if (!gz_lf_read(p, len,"),
    ("member.c", "restore: no largest size",
     "if (rec->bytes.len > gz_lobby_rec_max(rec->type) || !gz_lf_read(",
     "if (!gz_lf_read("),
    ("act.c", "rec_scope: no largest size",
     "!gz_lobby_rec_max(rec->type) || rec->bytes.len > gz_lobby_rec_max(rec->type) ||",
     "!gz_lobby_rec_max(rec->type) ||"),
    ("act.c", "the table: a row one byte larger",
     "{GZ_REC_LOBBY_STATE, GZ_LOBBY_REC_MAX_STATE, \"lobby_state\"},",
     "{GZ_REC_LOBBY_STATE, GZ_LOBBY_REC_MAX_STATE + 1, \"lobby_state\"},"),
    # restore: an even field the record type has not
    ("act.c", "restore: unknown even fields taken",
     "if (f->v[t / 2] && !(known & FLD(t))) return 0;",
     "if (0) return 0;"),
    ("host.c", "restore: the fields are not checked",
     " ||\n        !gz_lf_known(rec->type, &f))\n        return GZ_ERR_CORRUPT;\n    if (rec->type != GZ_REC_LOBBY_OPENED",
     ")\n        return GZ_ERR_CORRUPT;\n    if (rec->type != GZ_REC_LOBBY_OPENED"),
    ("member.c", "restore: the fields are not checked",
     " ||\n        !gz_lf_known(rec->type, &f))\n        return GZ_ERR_CORRUPT;\n    switch (rec->type) {\n    case GZ_REC_TERMS_RECEIVED:",
     ")\n        return GZ_ERR_CORRUPT;\n    switch (rec->type) {\n    case GZ_REC_TERMS_RECEIVED:"),
    # the locked unready and the ready after it: free once per check window
    ("host.c", "free pair: every window",
     "int free_pair = s->locked && s->free_window != h->window_no + 1;",
     "int free_pair = s->locked;"),
    ("host.c", "free pair: never for the ready",
     "int free_pair = s->locked && s->free_window != h->window_no + 1;",
     "int free_pair = 0;"),
    ("host.c", "free pair: the window is not marked used",
     "if (free_pair) s->free_window = h->window_no + 1;",
     ""),
    ("host.c", "free pair: every locked unready free",
     "seat_change(h, s, want, locked && s->free_window != h->window_no + 1 ? 2 : 1, &st, out);",
     "seat_change(h, s, want, locked ? 2 : 1, &st, out);"),
    ("host.c", "free pair: the locked unready counted",
     "seat_change(h, s, want, locked && s->free_window != h->window_no + 1 ? 2 : 1, &st, out);",
     "seat_change(h, s, want, 1, &st, out);"),
    ("host.c", "free pair: the seat is not marked locked",
     "if (s && locked) s->locked = 1;",
     ""),
    ("host.c", "free pair: an uncounted change is counted",
     "if (force != 2) {",
     "if (1) {"),
    ("host.c", "free pair: reason 3 is not the lock",
     "int locked = m->kind == GZ_KIND_UNREADY && m->has_reason && m->reason == 3;",
     "int locked = m->kind == GZ_KIND_UNREADY && m->has_reason && m->reason == 2;"),
    # gz_lobby_member_accepted
    ("member.c", "accepted: a higher attempt",
     "if (!m || !check_id || attempt > 1) return 0;",
     "if (!m || !check_id) return 0;"),
    ("member.c", "accepted: any check, not the one answered",
     "memcmp(m->answered_check, check_id, 32) != 0 || m->ready_version != m->frozen_version)",
     "m->ready_version != m->frozen_version)"),
    ("member.c", "accepted: without an answer",
     "!m->frozen || !m->has_answered ||\n        memcmp(m->answered_check",
     "!m->frozen ||\n        memcmp(m->answered_check"),
    ("member.c", "accepted: though not ready (withdrawn)",
     "if (!m->ready || m->user_unready || m->ended || !m->frozen",
     "if (m->user_unready || m->ended || !m->frozen"),
    ("member.c", "accepted: though the lobby ended",
     "if (!m->ready || m->user_unready || m->ended || !m->frozen",
     "if (!m->ready || m->user_unready || !m->frozen"),
    ("member.c", "accepted: a spent attempt (Funding, Active)",
     "if (m->round_state >= GZ_LOBBY_FUNDING) return 0;",
     ""),
    ("member.c", "accepted: a start with role 2",
     "if (role == 2) return 0;                          /* not chosen in that attempt */",
     ""),
    ("member.c", "accepted: the hand-off without the start",
     "ho->start_bytes = m->start_msg; ho->start_len = m->start_len;",
     ""),
    ("member.c", "a Retry does not spend an answer without a start",
     "return start_role_of(m, check, NULL) != 0 || (m->has_answered && memcmp(m->answered_check, check, 32) == 0);",
     "return start_role_of(m, check, NULL) != 0;"),
    # the opt-in host reserve (terms.md 4.2a, messages.md 6.3 record 10; test_lobby_reserve)
    ("fit.c", "hostres-zero-bump: a C_leaf of 0 charged as a bump",
     "*sat = gz_exit_cost_leaf(o->tree_feerate, rate ? rate : GZ_EXIT_PLANNING_DEFAULT);",
     "*sat = gz_exit_cost_leaf(o->tree_feerate, rate ? rate : GZ_EXIT_PLANNING_DEFAULT);\n    if (*sat == 0) *sat = 1;"),
    ("fit.c", "hostres-c-factory: sized by the shared cost",
     "*sat = gz_exit_cost_leaf(o->tree_feerate, rate ? rate : GZ_EXIT_PLANNING_DEFAULT);",
     "*sat = gz_exit_cost_bump(o->tree_feerate, rate ? rate : GZ_EXIT_PLANNING_DEFAULT, gz_tree_vsize(4));"),
    ("fit.c", "hostres-fit-cap: exactly half does not fit",
     "return *sat <= *cap;",
     "return *sat < *cap;"),
    ("fit.c", "hostres-scope: an INTERIM lobby taken",
     "if (gz_tree_member_profile(o) != GZ_TREE_PROFILE_D2) return 0;",
     ""),
    ("wire.c", "hostres-wire-length: record 10 of any length",
     "FIX(GZ_KIND_JOIN, 10, 8, 0),",
     "{GZ_KIND_JOIN, 10, 1, 9, 0},"),
    ("member.c", "hostres-member-always: record 10 with the setting off",
     "        if (on) {\n",
     "        if (1) {\n"),
    ("member.c", "hostres-member-never: record 10 never sent",
     "            gz_lobby_enc_record(&e, 10, r10, 8);\n",
     ""),
    ("member.c", "hostres-member-zero: a C_leaf of 0 not declared",
     "            gz_lobby_enc_record(&e, 10, r10, 8);\n",
     "            if (sat) gz_lobby_enc_record(&e, 10, r10, 8);\n"),
    ("member.c", "hostres-member-own-copy: the copy the lobby was opened with",
     "return m->reserve_now ? m->reserve_now(m->reserve_ctx, rate) : m->cond.require_host_reserve;",
     "return m->cond.require_host_reserve;"),
    ("member.c", "hostres-later-joins: a seat judged by a later rate",
     "if (m->joined) c.require_host_reserve = 0;",
     ""),
    ("member.c", "hostres-member-restore: the saved join's value not read back",
     "        m->host_reserve = g.host_reserve;\n",
     ""),
    ("member.c", "hostres-member-damaged: a saved join above the cap taken",
     "(g.has_host_reserve && (!m->have_terms || g.host_reserve > m->terms.channel_sat / 2))",
     "0"),
    ("member.c", "hostres-stale-kept: a stale seat's value kept",
     "            m->has_host_reserve = 0; m->host_reserve = 0;\n",
     ""),
    ("host.c", "hostres-host-cap: the host's check removed",
     "if (m->has_host_reserve && m->host_reserve > h->terms.channel_sat / 2)",
     "if (0)"),
    ("host.c", "hostres-host-range-0: the host's range cut to 0",
     "if (m->has_host_reserve && m->host_reserve > h->terms.channel_sat / 2)",
     "if (m->has_host_reserve && m->host_reserve > 0)"),
    ("host.c", "hostres-field-always: the seat's field 26 without a reserve",
     "if (s->has_host_reserve) gz_lr_int(&w, 26, s->host_reserve, 8);",
     "gz_lr_int(&w, 26, s->host_reserve, 8);"),
    ("host.c", "hostres-rejoin-kept: a later join's value not taken",
     "    s->host_reserve = m->host_reserve; ",
     "    if (!s->has_host_reserve) s->host_reserve = m->host_reserve; "),
    ("host.c", "hostres-seat-restore: the seat's value not read back",
     "s->host_reserve = f.v[13] ? gz_lw_get(f.v[13], 8) : 0;",
     ""),
    ("host.c", "hostres-seat-damaged: a seat's value above the cap taken",
     "(!gz_lf_fixed(&f, 26, 8) || gz_lw_get(f.v[13], 8) > h->terms.channel_sat / 2)",
     "!gz_lf_fixed(&f, 26, 8)"),
    # invitation-only lobbies (messages.md 6.3, 6.11; test_lobby_invite)
    ("host.c", "invite: an open lobby's setting from the config at restore",
     "h->invite_only = f.v[6] != NULL;",
     "h->invite_only = h->cfg.invitation_only != 0;"),
    ("host.c", "invite: the seat's invitation not saved",
     "if (s->has_invite) gz_lr_put(&w, 24, s->invite_id, GZ_LOBBY_INVITE_ID);",
     ""),
    ("host.c", "invite: the spent check skipped",
     "if (&h->seats[i] != s && h->seats[i].has_invite && memcmp(h->seats[i].invite_id, v, GZ_LOBBY_INVITE_ID) == 0)\n            return GZ_LOBBY_R_INVITE_USED;",
     "if (0)\n            return GZ_LOBBY_R_INVITE_USED;"),
    ("host.c", "invite: no signature check",
     "if (h->crypto.verify(h->crypto.ctx, h->terms.host_key, msg, v + GZ_LOBBY_INVITE_ID + 8) != 1)\n        return GZ_LOBBY_R_INVITE_FORGED;",
     "(void)msg;"),
    ("host.c", "invite: refusals not counted towards the close",
     "if (++c->bad_joins >= GZ_LOBBY_BAD_JOINS) {                                    /* RULE-LOBBY:INVITE_TRIES */",
     "if (c->bad_joins >= GZ_LOBBY_BAD_JOINS) {"),
    ("host.c", "invite: issued without a save",
     "TRY(gz_lr_save(out, GZ_REC_INVITE_ISSUED, &w));    /* saved before anyone can be given it */",
     ""),
    ("host.c", "invite: no bound",
     "h->n_invites >= GZ_LOBBY_MAX_INVITES || expires_at <= now_ms(h) / 1000)",
     "expires_at <= now_ms(h) / 1000)"),
    ("host.c", "invite: a seat's invitation not restored",
     "            memcpy(s->invite_id, x, GZ_LOBBY_INVITE_ID);\n            s->has_invite = 1;",
     "            memcpy(s->invite_id, x, GZ_LOBBY_INVITE_ID);"),
    ("member.c", "invite: the member's join without it",
     "if (m->has_invitation) gz_lobby_enc_record(&e, 9, m->invitation, GZ_LOBBY_INVITE_LEN);",
     ""),
    # the budget: the lobby's timer only with no round in flight
    ("host.c", "budget timer: set at the first start",
     "    h->started = 1;\n    /* No budget timer here:",
     "    h->started = 1;\n    if (first) TRY(budget_timer(h, out));\n    /* No budget timer here:"),
    ("host.c", "budget timer: set at a resume in Signing",
     "if (h->budget_ms && h->state == GZ_LOBBY_OPEN) TRY(budget_timer(h, out));",
     "if (h->budget_ms) TRY(budget_timer(h, out));"),
    ("host.c", "budget timer: cancels a round in Signing",
     "if (h->state == GZ_LOBBY_SIGNING) return GZ_OK;\n            if (now_ms(h) < h->budget_ms",
     "if (now_ms(h) < h->budget_ms"),
    ("host.c", "budget timer: not set after a retry",
     "    TRY(budget_timer(h, out));\n    if (now_ms(h) / 1000 < h->terms.deadline) TRY(deadline_timer(h, out));",
     "    if (now_ms(h) / 1000 < h->terms.deadline) TRY(deadline_timer(h, out));"),
    ("host.c", "hand-off: no end of the budget",
     "ho.budget_end_ms = h->budget_ms + h->terms.signing_budget_ms;",
     "ho.budget_end_ms = 0;"),
    # the signing gate
    ("member.c", "gate: readies behind a closed gate",
     "if (locked(m)) {                          /* \"unlock to take part\" */",
     "if (0) {"),
    ("member.c", "gate: answers a check behind a closed gate",
     "    if (locked(m)) {\n        if (m->ready && !check_in_flight(m)) return lock_out(m, out);",
     "    if (0) {\n        if (m->ready && !check_in_flight(m)) return lock_out(m, out);"),
    ("member.c", "gate: a check in flight is withdrawn",
     "if (m->ended || !m->joined || !m->ready || check_in_flight(m)) return GZ_OK;",
     "if (m->ended || !m->joined || !m->ready) return GZ_OK;"),
    ("member.c", "gate: no locked unready at a resume",
     "if (locked(m)) TRY(lock_out(m, out));\n    if (m->ended || !m->start_len",
     "if (m->ended || !m->start_len"),
    ("member.c", "gate: no locked unready after a retry",
     "        if (locked(m)) TRY(lock_out(m, out));\n    }\n    return GZ_OK;                                     /* Failed",
     "    }\n    return GZ_OK;                                     /* Failed"),
    ("member.c", "gate: closing it does nothing",
     "m->locked_told = 0;\n    return locked(m) ? lock_out(m, out) : GZ_OK;",
     "m->locked_told = 0;\n    return GZ_OK;"),
    ("member.c", "gate: the locked unready has another reason",
     "TRY(unready(m, 3, out));",
     "TRY(unready(m, 2, out));"),
    ("member.c", "gate: a locked member says nothing to a check",
     "if (!m->ready) TRY(unready(m, 3 /* locked */, out));",
     ""),
    # refusals, connections, the engine rule
    ("member.c", "refusal: no CONNECT after it",
     "return m->ended ? GZ_OK : gz_lobby_member_connect(m, out);",
     "return GZ_OK;"),
    ("member.c", "resume: no CONNECT",
     "TRY(gz_lobby_member_connect(m, out));             /* at every start (action.h, CONNECTIONS) */",
     ""),
    ("member.c", "no key: an error",
     "if (m->crypto.sign(m->crypto.ctx, GZ_LOBBY_KEY_CONTRIBUTION, b, sc) != 1) return gz_la_no_key(out, GZ_LOBBY_KEY_CONTRIBUTION);",
     "if (m->crypto.sign(m->crypto.ctx, GZ_LOBBY_KEY_CONTRIBUTION, b, sc) != 1) return GZ_ERR_ARGUMENT;"),
    ("host.c", "no key: an error",
     "if (!h->check_len) return gz_la_no_key(out, GZ_LOBBY_KEY_HOST);",
     "if (!h->check_len) return GZ_ERR_ARGUMENT;"),
    ("host.c", "no key: new values not refused",
     "if (h->crypto.sign(h->crypto.ctx, GZ_LOBBY_KEY_HOST, cd, sig) != 1) return gz_la_no_key(out, GZ_LOBBY_KEY_HOST);",
     "if (h->crypto.sign(h->crypto.ctx, GZ_LOBBY_KEY_HOST, cd, sig) != 1) return GZ_ERR_ARGUMENT;"),
    ("host.c", "a 65th connection: an error",
     "if (i == GZ_LOBBY_MAX_CONNS) return gz_la_refuse(out, &in->link);",
     "if (i == GZ_LOBBY_MAX_CONNS) return GZ_ERR_ARGUMENT;"),
    ("host.c", "a reconnect does not reuse its entry",
     "    gz_lobby_conn_t *c = conn_of(h, &in->link);\n    int i;\n    if (!c) {",
     "    gz_lobby_conn_t *c = NULL;\n    int i;\n    if (!c) {"),
    ("host.c", "a scope-zero hello answered",
     "return any ? gz_lobby_host_unknown(&c->link, m->scope, out) : GZ_OK;",
     "return gz_lobby_host_unknown(&c->link, m->scope, out);"),
    ("host.c", "the listing: a lobby that ended",
     "if (!h->cfg.listed || h->state < GZ_LOBBY_OPEN || h->state > GZ_LOBBY_SIGNING) return GZ_OK;",
     "if (!h->cfg.listed || h->state < GZ_LOBBY_OPEN) return GZ_OK;"),
    ("host.c", "the listing: an unlisted lobby",
     "if (!h->cfg.listed || h->state < GZ_LOBBY_OPEN || h->state > GZ_LOBBY_SIGNING) return GZ_OK;",
     "if (h->state < GZ_LOBBY_OPEN || h->state > GZ_LOBBY_SIGNING) return GZ_OK;"),
    ("act.c", "ended: any stored bytes sent on as the cancel",
     "gz_lobby_decode_env(cancel, cancel_len, &m) != GZ_DEC_OK || m.kind != GZ_KIND_CANCEL ||\n        memcmp(m.scope, scope, 32) != 0)",
     "0)"),
    ("act.c", "a SEND without its link",
     "    a.u.send.link = *link;\n",
     ""),
    # B9-1 (docs/notes/d2-open.md 2 item 5, 3.1): the payout index and ready record 64 (test_lobby_d2)
    ("member.c", "d2: a design-2 lobby from any terms",
     "return m->have_terms && m->terms.tree_design == 2;", "return m->have_terms;"),
    ("member.c", "d2: a payout index taken at every ready",
     "take = !m->payout_records || m->payout_retire;", "take = 1;"),
    ("member.c", "d2: the ready without record 64",
     "if (d2) gz_lobby_enc_record(&e, 64, ps, 34);", "if (0) gz_lobby_enc_record(&e, 64, ps, 34);"),
    ("member.c", "S-A: term 40 taken by any member",
     "if (te == GZ_TERMS_OK && t.tree_design && !m->accept_tree_design) te = GZ_TERMS_E_UNKNOWN_EVEN;", "(void)0;"),
    ("member.c", "130: duplicate claims unbounded",
     "if (m->payout_records >= 3) {", "if (0) {"),
    ("member.c", "130: the claimed index not retired",
     "m->payout_retire = 1;", "(void)0;"),
    ("member.c", "130: a stale claim taken for the fresh script",
     "if (m->stale_claims) {", "if (0) {"),
    ("member.c", "no index: never asked again",
     "        if (m->payout_wait) {                         /* B9-1: a payout index the allocator could not give */\n            m->payout_wait = 0;\n            TRY(evaluate(m, out));\n        }\n",
     ""),
    ("member.c", "130: no stale claims counted",
     "m->stale_claims = m->ready_sends > 1 ? (uint8_t)(m->ready_sends - 1) : 0;", "m->stale_claims = 0;"),
    ("member.c", "130: taken for an INTERIM lobby",
     "if (!design2(m) || !m->payout_records || m->payout_retire || !m->ready || !m->ready_len) return GZ_OK;",
     "if (!m->payout_records || m->payout_retire || !m->ready || !m->ready_len) return GZ_OK;"),
    ("member.c", "restore: payout_index records in any order",
     "if (m->payout_records >= 3 || (m->payout_records && !f.v[4]) ||", "if (0 ||"),
    ("host.c", "d2: a ready without record 64 taken",
     "if (!m->payout_script || !gz_la_payout_form(m->payout_script))\n            return ready_refused(h, c, s, out);",
     "if (0)\n            return ready_refused(h, c, s, out);"),
    ("host.c", "d2: the seat's script changed",
     "if (memcmp(s->pscript, m->payout_script, 34) != 0) return ready_refused(h, c, s, out);", "(void)0;"),
    ("host.c", "d2: another seat's script taken",
     "if (&h->seats[i] != s && memcmp(h->seats[i].pscript, m->payout_script, 34) == 0)", "if (0)"),
    ("host.c", "INTERIM: record 64 taken",
     "} else if (m->payout_script) {", "} else if (0) {"),
    ("act.c", "payout form: any 34 bytes",
     "return s[0] == 0x51 && s[1] == 0x20;", "return 1;"),
    # B9-1 fix round (revb9b L-1, L-2, N-2; revb9a N-3)
    ("member.c", "d2: a new index after a refused signature",
     "if (take && m->payout_pending) {", "if (take && 0) {"),
    ("member.c", "d2: an index of 2^31 or more taken",
     "pidx >= GZ_LOBBY_PAYOUT_INDEX_END || !gz_la_payout_form(ps)", "!gz_la_payout_form(ps)"),
    # B9b: the guard's payout_high in the payout_index batch (test_lobby_d2 test_payout_guard)
    ("member.c", "b9b: the guard left out of the payout_index batch",
     "        if (glen) {\n            recs[n].type = gtype;", "        if (0) {\n            recs[n].type = gtype;"),
    ("member.c", "b9b: a ready without the guard the port refused",
     "!(glen = m->crypto.payout_guard(m->crypto.ctx, pidx, &gtype, gd, sizeof gd)))", "!(glen = m->crypto.payout_guard(m->crypto.ctx, pidx, &gtype, gd, sizeof gd)) && 0)"),
    ("member.c", "no index: asked again every 5 s, no back-off",
     "m->payout_again_ms = !m->payout_again_ms ? GZ_LOBBY_PAYOUT_AGAIN_MS", "m->payout_again_ms = 1 ? GZ_LOBBY_PAYOUT_AGAIN_MS"),
    ("member.c", "restore: an index of 2^31 or more",
     "if ((uint32_t)gz_lw_get(a, 4) >= GZ_LOBBY_PAYOUT_INDEX_END ||", "if (0 ||"),
    ("member.c", "restore: a payout_index record in an INTERIM lobby",
     " || (m->have_terms && !design2(m)))\n            return GZ_ERR_CORRUPT;", ")\n            return GZ_ERR_CORRUPT;"),
    # HH-32: the join rule's minimum R (test_lobby test_join_rate)
    ("fit.c", "join rate: not asked",
     "if (!gz_join_rate_ok(o->chain, o->tree_feerate))", "if (0)"),
    ("member.c", "join rate: a creation handed over judged",
     "GZ_TT_FIT_CLAIM_DELAY) &&\n        (m->round_state >= GZ_LOBBY_FUNDING || gz_lobby_member_in_round(m))",
     "GZ_TT_FIT_CLAIM_DELAY) && (gz_lobby_member_in_round(m))"),
    ("member.c", "join rate: a started round judged",
     "GZ_TT_FIT_CLAIM_DELAY) &&\n        (m->round_state >= GZ_LOBBY_FUNDING || gz_lobby_member_in_round(m))",
     "GZ_TT_FIT_CLAIM_DELAY) && (m->round_state >= GZ_LOBBY_FUNDING)"),
    ("member.c", "join rate: a seat not yet in a round kept ready",
     "GZ_TT_FIT_CLAIM_DELAY) &&\n        (m->round_state >= GZ_LOBBY_FUNDING || gz_lobby_member_in_round(m))",
     "GZ_TT_FIT_CLAIM_DELAY)"),
    # HH-38: the claim delay (test_lobby test_claim_delay)
    ("fit.c", "claim delay: not asked",
     "if (!gz_claim_delay_ok(o))", "if (0)"),
    ("fit.c", "claim delay: a no that current values could turn",
     "*term = GZ_TT_FIT_CLAIM_DELAY; return GZ_FIT_NO;", "*term = GZ_TT_FIT_CLAIM_DELAY; return GZ_FIT_NOW;"),
    ("member.c", "claim delay: a started round judged",
     "(term == GZ_TT_FIT_JOIN_RATE || term == GZ_TT_FIT_CLAIM_DELAY)", "(term == GZ_TT_FIT_JOIN_RATE)"),
]


def named_mutants(only_files):
    """The named mutants; each must apply to core/lobby's text exactly once."""
    gone = []
    for name, what, old, new in NAMED:
        text = open(f"{REPO}/core/lobby/{name}").read()
        if text.count(old) != 1:
            gone.append(f"{name}: {what} (found {text.count(old)} times)")
    if gone:
        sys.exit("named mutants that no longer apply exactly once:\n  " + "\n  ".join(gone))
    for name, what, old, new in NAMED:
        if only_files is None or name in only_files or "named" in only_files:
            yield (name, -1, "named: " + what, (old, new))


def code_lines(text):
    """Yield (index, line) for lines of code outside comments and preprocessor lines."""
    in_comment = False
    for i, line in enumerate(text.split("\n")):
        s = line.strip()
        if in_comment:
            if "*/" in s:
                in_comment = False
            continue
        if s.startswith("/*"):
            in_comment = "*/" not in s
            continue
        if not s or s.startswith("*") or s.startswith("#") or s.startswith("//"):
            continue
        yield i, line


def mutants(name, text):
    lines = text.split("\n")
    for i, line in code_lines(text):
        body = line.split("/*")[0]
        for a, b in SWAPS:
            start = 0
            while True:
                at = body.find(a, start)
                if at < 0:
                    break
                if not ((a == " < " or a == " > ") and body[at:at + 4] in (" << ", " >> ")):
                    yield (name, i, f"{a.strip()} -> {b.strip()} @{at + 1}", line[:at] + b + line[at + len(a):])
                start = at + len(a)
        for mt in re.finditer(r"!(?!=)", body):
            yield (name, i, f"drop ! @{mt.start() + 1}", line[:mt.start()] + line[mt.start() + 1:])
        if '"' not in body and "[" not in body.split("=")[0]:
            for mt in re.finditer(r"(?<![\w.])(\d+)(u|ull|ul)?(?![\w.x])", body):
                v = int(mt.group(1))
                yield (name, i, f"{v} -> {v + 1} @{mt.start(1) + 1}", line[:mt.start(1)] + str(v + 1) + line[mt.end(1):])
        if DELETE.match(line) and line.rstrip().endswith(";") and line.count("(") == line.count(")"):
            yield (name, i, "delete statement", "")


# Real stack frames, not AddressSanitizer's separate ones, so that a byte an
# engine leaves unwritten keeps the 0xa5 the tests put there (test_lobby.c,
# poison_stack) and fails the byte-exact checks.
ENV = dict(os.environ, ASAN_OPTIONS="detect_stack_use_after_return=0")


def run(cmd, cwd, timeout):
    p = subprocess.Popen(cmd, cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True,
                         env=ENV)
    try:
        return p.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        return "timeout"


INC = ["-I", f"{REPO}/core/gazpacho/include", "-I", f"{REPO}/core/lobby/include", "-I", f"{REPO}/core/tree/include",
       "-I", f"{REPO}/sim",
       "-I", f"{SECP_SRC}/include"]
CC = ["gcc", "-std=gnu11", "-O1", "-w", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]
MAINS = ["test_lobby_vectors", "test_lobby", "test_lobby_v2", "test_lobby_d2", "test_lobby_reserve", "test_lobby_invite", "test_lobby_hostile", "test_lobby_sim", "fuzz_lobby",
         "fuzz_lobby_main", "fuzz_lobby_seq", "fuzz_lobby_seq_main", "model_driver"]
OBJ = f"{OUT}/obj"
FAST = ["gcc", "-std=gnu11", "-O2", "-w"]           # the simulator runs long: built without the checkers


def prebuild():
    """Everything a mutant does not touch is compiled once."""
    os.makedirs(OBJ, exist_ok=True)
    srcs = {f"lobby_{f[:-2]}": f"{REPO}/core/lobby/{f}" for f in FILES}
    srcs.update({"action": f"{REPO}/core/gazpacho/action.c", "runner": f"{REPO}/core/gazpacho/runner.c",
                 "explain": f"{REPO}/core/gazpacho/explain.c",   # action.c's activity entries (DG-2 X0)
                 "rng": f"{REPO}/sim/rng.c"})
    srcs.update({f"tree_{t}": f"{REPO}/core/tree/{t}.c" for t in tree_sources()})
    srcs.update({m: f"{REPO}/tests/lobby/{m}.c" for m in MAINS})
    for name, path in srcs.items():
        if run(CC + INC + ["-c", path, "-o", f"{OBJ}/{name}.o"], REPO, 300) != 0:
            sys.exit(f"prebuild failed: {path}")
        if run(FAST + INC + ["-c", path, "-o", f"{OBJ}/{name}.fast.o"], REPO, 300) != 0:
            sys.exit(f"prebuild failed: {path}")


def build(work, name):
    """Compile the mutated file; it must still be strict C11."""
    mut = f"{work}/{name}"
    if run(["gcc", "-std=c11", "-pedantic", "-ffreestanding", "-fsyntax-only", "-I", f"{REPO}/core/lobby"] + INC + [mut],
           work, 60) != 0:
        return False
    for cc, obj in ((CC, "mut.o"), (FAST, "mut.fast.o")):
        if run(cc + INC + ["-I", f"{REPO}/core/lobby", "-c", mut, "-o", f"{work}/{obj}"], work, 120) != 0:
            return False
    return True


def link(work, name, binary):
    """Link one test program with the mutated object, when a test first needs it."""
    out = f"{work}/q/{binary}"
    if os.path.exists(out):
        return True
    fast = binary.endswith("_fast")
    sfx = ".fast.o" if fast else ".o"
    objs = [f"{work}/mut{sfx}" if f == name else f"{OBJ}/lobby_{f[:-2]}{sfx}" for f in FILES]
    objs += [f"{OBJ}/action{sfx}", f"{OBJ}/runner{sfx}", f"{OBJ}/explain{sfx}", f"{OBJ}/rng{sfx}"]
    objs += [f"{OBJ}/tree_{t}{sfx}" for t in tree_sources()]
    main_obj = {"lobby_model_driver": "model_driver", "test_lobby_sim_fast": "test_lobby_sim"}.get(binary, binary)
    mains = [main_obj] + ({"fuzz_lobby": ["fuzz_lobby_main"], "fuzz_lobby_seq": ["fuzz_lobby_seq_main"]}.get(binary, []))
    return run((FAST if fast else CC) + [f"{OBJ}/{m}{sfx}" for m in mains] + objs + [SECP_LIB, "-o", out], work, 120) == 0


def one(job):
    k, (name, i, what, new) = job
    work = tempfile.mkdtemp(prefix="mut", dir=OUT)
    try:
        text = open(f"{REPO}/core/lobby/{name}").read()
        if i < 0:                                   # a named mutant: an exact piece of text
            old, repl = new
            open(f"{work}/{name}", "w").write(text.replace(old, repl))
        else:
            lines = text.split("\n")
            lines[i] = new
            open(f"{work}/{name}", "w").write("\n".join(lines))
        os.mkdir(f"{work}/q")
        if not build(work, name):
            return (k, name, i, what, "invalid", None)
        for t, cmd in enumerate(TESTS):
            binary = next(c for c in cmd if c.startswith("{q}/"))[4:]
            if not link(work, name, binary):
                return (k, name, i, what, "invalid", None)
            r = run([c.format(q=f"{work}/q", repo=REPO) for c in cmd], work, 90)
            if r != 0:
                return (k, name, i, what, "killed", t)
        return (k, name, i, what, "SURVIVED", None)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def baseline():
    """The engine as it is must pass every test under the same build, or no kill means anything."""
    name = FILES[0]
    work = tempfile.mkdtemp(prefix="base", dir=OUT)
    try:
        shutil.copy(f"{REPO}/core/lobby/{name}", f"{work}/{name}")
        os.mkdir(f"{work}/q")
        if not build(work, name):
            sys.exit("baseline: core/lobby does not build")
        for t, cmd in enumerate(TESTS):
            binary = next(c for c in cmd if c.startswith("{q}/"))[4:]
            if not link(work, name, binary):
                sys.exit(f"baseline: {binary} does not link")
            r = run([c.format(q=f"{work}/q", repo=REPO) for c in cmd], work, 600)
            if r != 0:
                sys.exit(f"baseline: test {t} ({binary}) fails on the unmutated engine: {r}")
        print("baseline: every test passes on the unmutated engine", flush=True)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    jobs = list(named_mutants(ONLY))
    for f in FILES:
        if ONLY and f not in ONLY:
            continue
        for m in mutants(f, open(f"{REPO}/core/lobby/{f}").read()):
            jobs.append(m)
    lines_file = os.environ.get("MUT_LINES")        # only these lines' mutants (and the invitation's named ones)
    if lines_file:
        want = {ln.strip() for ln in open(lines_file) if ln.strip()}
        jobs = [j for j in jobs if (j[1] < 0 and j[2].startswith("named: invite")) or f"{j[0]}:{j[1] + 1}" in want]
    again = os.environ.get("MUT_AGAIN")             # a results file: run only its survivors again
    if again:
        keep = set()
        for line in open(again):
            if line.startswith("SURVIVED "):
                where, what = line.split(" ", 1)[1].split(" | ")[0].split(" ", 1)
                keep.add((where, what))
        jobs = [j for j in jobs if (f"{j[0]}:{j[1] + 1}", j[2]) in keep]
    print(f"mutants: {len(jobs)}", flush=True)
    prebuild()
    baseline()
    log = open(f"{OUT}/results.txt", "w")
    counts = {"killed": 0, "SURVIVED": 0, "invalid": 0}
    by_test = [0] * len(TESTS)
    src = {f: open(f"{REPO}/core/lobby/{f}").read().split("\n") for f in FILES}
    with ThreadPoolExecutor(WORKERS) as ex:
        for k, name, i, what, res, t in ex.map(one, list(enumerate(jobs))):
            counts[res] += 1
            if t is not None:
                by_test[t] += 1
            where = src[name][i].strip() if i >= 0 else "(named)"
            # The line as the mutant has it, so that one of several matches on a
            # line is known without running it again (review A of PR 44, L6).
            now = (jobs[k][3].strip() or "(deleted)") if i >= 0 else "(named)"
            log.write(f"{res} {name}:{i + 1} {what} | {where} | now: {now}" +
                      (f" | test {t}" if t is not None else "") + "\n")
            log.flush()
    summary = (f"total {len(jobs)}: killed {counts['killed']}, survived {counts['SURVIVED']}, "
               f"invalid {counts['invalid']}; first kill by test: {by_test}")
    print(summary)
    log.write(summary + "\n")


main()
