/* The signing round engine. See gazpacho/signing.h, spec/signing-round.md
 * and spec/messages.md section 7.
 *
 * Lines marked RULE:<name> carry one rule each; tools/signing-mutants.py
 * removes them one at a time and checks that a test fails. */
#include "gazpacho/signing.h"
#include "gazpacho/autospend.h"
#include "gazpacho/rules.h"
#include <secp256k1_schnorrsig.h>
#include <string.h>

#define TIMER_ID 0x5347u

/* What is saved always fits where it is written and is always read back
 * (review B, B1, B2, B12): each record's largest size against the work area
 * it is written in. The reader's tables (T_* below) take their bounds from
 * the same constants. */
_Static_assert(GZ_SIGN_WORK_RECORDS >= GZ_SIGN_REC_PROPOSAL_MAX && GZ_SIGN_WORK_RECORDS >= GZ_SIGN_REC_EXPOSURE_MAX &&
               GZ_SIGN_WORK_RECORDS >= GZ_SIGN_REC_SIGNED_MAX && GZ_SIGN_WORK_RECORDS >= GZ_SIGN_REC_COMPLETED_MAX &&
               GZ_SIGN_WORK_RECORDS >= GZ_SIGN_REC_ARCHIVED_MAX,
               "a large record does not fit work_records");
_Static_assert(GZ_SIGN_WORK_REC2 >= GZ_SIGN_REC_STARTED_MAX && GZ_SIGN_WORK_REC2 >= GZ_SIGN_REC_ACK_MAX &&
               GZ_SIGN_WORK_REC2 >= GZ_SIGN_REC_ENDED_MAX && GZ_SIGN_WORK_REC2 >= GZ_SIGN_REC_FUNDING_MAX &&
               GZ_SIGN_WORK_REC2 >= GZ_SIGN_FIELD(32u) + GZ_SIGN_FIELD(GZ_SIGN_MAX_SMALL_MSG),
               "a small record does not fit work_rec2");
/* The ceilings (SIGNING-64.md 7.2), one assertion each. A member's own items are bounded by I_m (check_def),
 * and every message but the proposal carries one member's items. */
_Static_assert(GZ_SIGN_MAX_OWN_ITEMS <= GZ_RMSG_MAX_ENTRIES, "one party's items fit one message's entry list");
_Static_assert(GZ_SIGN_MAX_PARTICIPANTS <= GZ_PSET_BITS && GZ_SIGN_MAX_SIGNERS <= GZ_PSET_BITS,
               "participant sets are 256 bits (SIGNING-64.md 7.1)");
_Static_assert(GZ_SIGN_MAX_ITEMS <= 65535, "n_items is a u16");
_Static_assert(GZ_SIGN_MAX_TX <= 65535 && GZ_SIGN_MAX_TX >= GZ_SIGN_TREE_TX, "tx_len is a u16, and a tree transaction is an item");
_Static_assert(GZ_SIGN_MAX_TX >= 64 + 43 * GZ_SIGN_MAX_PARTICIPANTS, "a design-2 payout or a close paying every participant is one item");
_Static_assert(GZ_SIGN_MAX_TX_BYTES >= GZ_SIGN_MAX_TX && GZ_SIGN_MAX_TX_BYTES <= 0x7fffffff, "one largest item fits the pool, offsets are u32");
_Static_assert(GZ_SIGN_MAX_TX_BYTES >= GZ_SIGN_MAX_TREE * GZ_SIGN_TREE_TX + GZ_SIGN_MAX_ITEMS * 64, "every tree transaction at its largest fits");
_Static_assert(GZ_SIGN_ARCHIVE_MAX <= GZ_RMSG_MAX_ENTRIES, "exposure_archived's list fits one message's entry list");
/* And what the ceilings are held in. */
_Static_assert(GZ_SIGN_MAX_MEMBERS >= 1 && GZ_SIGN_MAX_PARTICIPANTS <= 255,
               "n_participants, n_signers and a signer's position are u8");
_Static_assert(GZ_RMSG_MAX_PARTICIPANTS == GZ_SIGN_MAX_PARTICIPANTS, "the decoder holds every participant the engine takes");
_Static_assert(GZ_SIGN_MAX_TREE >= 1 && GZ_SIGN_MAX_TREE <= GZ_SIGN_MAX_ITEMS, "every tree transaction is an item");
/* The slot pool (7.3): a slot index is a u16, and a member's own items are some of the round's. */
_Static_assert(GZ_SIGN_MAX_SLOTS <= 65535 && GZ_SIGN_MAX_SLOTS >= GZ_SIGN_MAX_SIGNERS, "a slot index is a u16, and the widest item fits");
_Static_assert(GZ_SIGN_MAX_OWN_ITEMS >= 1 && GZ_SIGN_MAX_OWN_ITEMS <= GZ_SIGN_MAX_ITEMS, "a member's own items are items of the round");
/* Each message bound against its limit (SIGNING-64.md 7.4): what a member sends fits one envelope (members
 * never split, messages.md 5); what the host builds fits a reassembled message. */
_Static_assert(GZ_SIGN_MAX_NONCES_MSG - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE, "round_nonces fits one envelope");
_Static_assert(GZ_SIGN_MAX_LIST68_MSG - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE, "round_partial_sigs fits one envelope");
_Static_assert(GZ_SIGN_MAX_SMALL_MSG - GZ_RMSG_HEADER <= GZ_RMSG_MAX_RECORDS_ONE, "the small messages fit one envelope");
_Static_assert(GZ_SIGN_MAX_PROPOSAL <= GZ_RMSG_MAX_WHOLE && GZ_SIGN_MAX_MSG <= GZ_RMSG_MAX_WHOLE,
               "the host's largest messages fit a reassembled message");

/* ---- small helpers ---- */

typedef struct { uint8_t *p; size_t n, cap; } wr_t;

static void put(wr_t *w, const void *d, size_t n)
{
    if (w->cap - w->n < n) { w->cap = 0; return; }   /* overflow: poison the writer */
    if (n) memcpy(w->p + w->n, d, n);
    w->n += n;
}
static void put8(wr_t *w, uint8_t v) { put(w, &v, 1); }
static void put32(wr_t *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    put(w, b, 4);
}
static void put64(wr_t *w, uint64_t v) { put32(w, (uint32_t)(v >> 32)); put32(w, (uint32_t)v); }
static uint16_t be16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

static void tagged(const char *tag, const uint8_t *a, size_t an, const uint8_t *b, size_t bn, uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, tag);
    gz_sign_sha256_write(&s, a, an);
    if (bn) gz_sign_sha256_write(&s, b, bn);
    gz_sign_sha256_done(&s, out);
}

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static int pos_of(const gz_sign_item_t *it, uint8_t participant)
{
    for (int s = 0; s < it->n_signers; s++)
        if (it->signers[s] == participant) return s;
    return -1;
}

/* Participant sets (gazpacho/pset.h; SIGNING-64.md 7.1), also used over an item's signer positions. */
static gz_pset_t none(void) { gz_pset_t s; gz_pset_clear(&s); return s; }
/* The slot pool (signing.h, SIGNING-64.md 7.3): signer position s of item i is slot first_slot[i] + s. */
#define SLOT(r, i, s) ((size_t)(r)->first_slot[(i)] + (size_t)(s))
static int slot_has(const gz_sign_round_t *r, int i, int s, uint8_t what) { return (r->slot_have[SLOT(r, i, s)] & what) != 0; }
static void slot_add(gz_sign_round_t *r, int i, int s, uint8_t what) { r->slot_have[SLOT(r, i, s)] |= what; }
/* Every signer position of item i holds `what`. */
static int slots_full(const gz_sign_round_t *r, int i, uint8_t what)
{
    for (int s = 0; s < r->def.items[i].n_signers; s++)
        if (!slot_has(r, i, s, what)) return 0;
    return 1;
}
/* Every member of the round (participant 0, the host, excluded). */
static gz_pset_t members_of(const gz_sign_round_t *r)
{
    gz_pset_t m = gz_pset_first(r->def.n_participants);
    gz_pset_del(&m, 0);
    return m;
}
/* No member of s is at or above n: every one is a participant of a round of n (fail closed at a start). */
static int within_round(const gz_pset_t *s, unsigned n)
{
    gz_pset_t all = gz_pset_first(n), out = gz_pset_andnot(s, &all);
    return gz_pset_empty(&out);
}
/* Every member of the round has acked. */
static int all_acked(const gz_sign_round_t *r)
{
    gz_pset_t m = members_of(r);
    return gz_pset_eq(&r->acked, &m);
}

/* Items of participant j in tier t (t < 0: every tier). */
static uint16_t count_items(const gz_sign_round_t *r, uint8_t j, int t)
{
    uint16_t n = 0;
    for (int i = 0; i < r->def.n_items; i++)
        n += (t < 0 || r->def.items[i].tier == t) && pos_of(&r->def.items[i], j) >= 0;
    return n;
}

/* ---- reasons (messages.md 7.9) ---- */

/* The registry's row for a refusal or failure (spec/rules.md, the signing
 * range; diag-explain.md 5.4): every value but NONE, in a switch with no
 * default, so a new why without its row fails the build. */
uint16_t gz_rule_of_why(uint8_t why)
{
    switch ((gz_sign_why_t)why) {
    case GZ_SIGN_WHY_NONE: break;
    GZ_RULES_MAP_WHY(GZ_RULES_CASE)
    }
    return GZ_RULE_SIGNING_INVALID_ROUND;   /* not a refusal: never asked (a label only) */
}

/* One source: the registry's Wire column (messages.md 7.9); the builder's own
 * reason for BUILD. */
uint16_t gz_sign_reason(uint8_t why, uint16_t built)
{
    if (why == GZ_SIGN_WHY_BUILD) return built ? built : 1;
    if (why == GZ_SIGN_WHY_NONE || why > GZ_SIGN_WHY_OPENING) return 0;
    return gz_rule_wire_reason(gz_rule_of_why(why));
}

/* ---- actions ---- */

/* The step's list and status, and the engine: a message that could not be
 * signed (no key) is not sent, and counted, never an error. */
typedef struct { gz_action_list_t *out; gz_status_t st; gz_sign_t *e; } emit_t;

/* A message the engine built as its whole envelope goes out as contract v2's
 * SEND: the kind and the scope from the header, the records after it. */
static void emit_send_r(emit_t *em, const gz_link_t *link, const uint8_t *bytes, size_t len, uint16_t rule);
static void emit_send(emit_t *em, const gz_link_t *link, const uint8_t *bytes, size_t len)
{
    emit_send_r(em, link, bytes, len, GZ_RULE_NODE_UNEXPLAINED_LEGACY);
}

/* emit_send, naming the rule that lets the message out (gz_action_list_add_r). */
static void emit_send_r(emit_t *em, const gz_link_t *link, const uint8_t *bytes, size_t len, uint16_t rule)
{
    gz_action_t a = {.kind = GZ_ACTION_SEND};
    if (em->st != GZ_OK) return;
    if (len == 0 && em->e && em->e->no_key) {             /* not signed: no key under the scope (signing.h) */
        em->e->no_key = 0;
        em->e->counters[GZ_SIGN_COUNT_IGNORED]++;
        return;
    }
    if (len < GZ_RMSG_HEADER) { em->st = GZ_ERR_NO_SPACE; return; }   /* a message that did not fit its buffer: a bug */
    a.u.send.link = *link;
    a.u.send.kind = (uint16_t)((uint16_t)bytes[4] << 8 | bytes[5]);
    memcpy(a.u.send.scope, bytes + 6, 32);
    a.u.send.records.data = bytes + GZ_RMSG_HEADER;
    a.u.send.records.len = len - GZ_RMSG_HEADER;
    em->st = gz_action_list_add_r(em->out, &a, rule);
}

static void emit_timer(gz_sign_t *e, emit_t *em)
{
    gz_action_t a = {.kind = GZ_ACTION_SET_TIMER};
    a.u.set_timer.timer_id = TIMER_ID;
    a.u.set_timer.delay_ms = e->cfg.tick_ms;
    if (em->st == GZ_OK) em->st = gz_action_list_add(em->out, &a);
}

/* The tick is needed while the engine holds anything that ticks: a round in a slot, a host's kept round
 * (its answers' rate), a member's round that left memory Unfinished. An engine that holds nothing sets
 * no timer, so that a node with no round in flight is not woken every tick. */
static int needs_tick(const gz_sign_t *e)
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (e->rounds[i].state != GZ_SIGN_ROUND_FREE) return 1;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
        if (e->kept[k].used) return 1;
    for (size_t i = 0; !e->cfg.host && i < e->n_exposures; i++)
        if (e->exposed[i].state == GZ_SIGN_ROUND_UNFINISHED) return 1;
    return 0;
}

static void arm_timer(gz_sign_t *e, emit_t *em)
{
    if (em->st != GZ_OK || e->timer_on || !needs_tick(e)) return;
    emit_timer(e, em);
    if (em->st == GZ_OK) e->timer_on = 1;
}

/* ---- records (journal.md 9): TLV streams, saved in batches ---- */

static void emit_batch(emit_t *em, const gz_record_t *recs, size_t n)
{
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.records = recs;
    a.u.save.n_records = n;
    if (em->st == GZ_OK) em->st = gz_action_list_add(em->out, &a);
}

static void f8(gz_rmsg_wr_t *w, uint64_t type, uint32_t v) { uint8_t b = (uint8_t)v; gz_rmsg_put(w, type, &b, 1); }
static void f16(gz_rmsg_wr_t *w, uint64_t type, uint32_t v) { uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v}; gz_rmsg_put(w, type, b, 2); }
static void f32(gz_rmsg_wr_t *w, uint64_t type, uint32_t v) { uint8_t b[4]; wr32(b, v); gz_rmsg_put(w, type, b, 4); }
static void f_outpoint(gz_rmsg_wr_t *w, uint64_t type, const uint8_t txid[32], uint32_t vout)
{
    uint8_t b[36];
    memcpy(b, txid, 32); wr32(b + 32, vout);
    gz_rmsg_put(w, type, b, 36);
}

/* A record of `type` from a finished writer; a writer that overflowed fails the step. */
static int rec_of(emit_t *em, gz_record_t *rec, uint32_t type, const gz_rmsg_wr_t *w)
{
    if (!gz_rmsg_wr_ok(w)) { if (em->st == GZ_OK) em->st = GZ_ERR_NO_SPACE; return 0; }
    rec->type = type; rec->bytes.data = w->p; rec->bytes.len = w->n;
    return 1;
}

/* ---- signatures over messages (messages.md 4.3) ---- */

/* BIP 340 by the contribution key. `deterministic`: aux_rand of 32 zero
 * bytes, the standard's own variant without randomness, for host messages
 * the engine rebuilds instead of keeping (a member's tier result, an abort):
 * rebuilt, they are the same bytes. Everything else draws aux_rand. */
/* What a secret decides that is public by the time it is decided (a library
 * call's success, which depends only on whether a key is valid): a no-op
 * here; tests/signing/test_signing_ctime.c defines it as valgrind's "this is
 * now defined", as libsecp256k1's own constant-time test does. */
#ifndef GZ_SIGN_DECLASSIFY
#define GZ_SIGN_DECLASSIFY(p, n) ((void)(p), (void)(n))
#endif

/* ---- keys (signing.h, the key hook) ---- */

/* The keys the operation under way holds, from the hook: none, the
 * contribution key alone, or both. */
enum { KEYS_NONE = 0, KEYS_CONTRIBUTION, KEYS_BOTH };

/* The signer port is set (signing.h): the engine holds no secret, and every key, nonce and signature of
 * this party comes from the port. */
#define PORT(e) ((e)->cfg.signer.open != NULL)

/* Not a purpose: the way of one signature the embedding routes to the key hook whatever the round's purpose
 * (signing.h, rebuilt_ack_on_keys; INTERIM until A4, D-s1a1b-19). */
#define ROUTE_HOOK 0xffu

/* The way a round of `purpose` signs (signing.h, close_on_keys): through the port, unless the embedding
 * routes the cooperative close to the key hook until A1b (INTERIM, D-s1a1b-13). */
static int via_port(const gz_sign_t *e, uint8_t purpose)
{
    return PORT(e) && !(e->cfg.close_on_keys && purpose == GZ_SIGN_PURPOSE_CLOSE) &&  /* RULE:ROUTE_CLOSE_ON_KEYS */
           !(e->cfg.rebuilt_ack_on_keys && purpose == ROUTE_HOOK);                    /* RULE:ROUTE_HOOK_PURPOSE */
}

static void drop_keys(gz_sign_t *e)
{
    wipe(&e->work_fkp, sizeof e->work_fkp);                                   /* RULE:WIPE_KEYS */
    wipe(&e->work_ckp, sizeof e->work_ckp);
    memset(&e->work_fpk, 0, sizeof e->work_fpk);
    memset(e->work_fkey, 0, 33);
    memset(e->work_ckey, 0, 33);
    e->keys_held = KEYS_NONE;
    e->keys_port = 0;
}

/* This party's keys under `scope` for one operation on a round of `purpose`: the contribution key, and the
 * factory key too if `factory` (for `terms_digest`). 1 with the keypairs and their public keys in the work
 * area (public keys only, from the port, when the purpose signs through it), or 0 with nothing held. The
 * caller drops them (drop_keys) when the operation is done. */
static int take_keys(gz_sign_t *e, const uint8_t scope[32], const uint8_t *terms_digest, int factory, uint8_t purpose)
{
    secp256k1_pubkey cpk;
    size_t l = 33, l2 = 33;
    int ok;
    drop_keys(e);
    if (via_port(e, purpose)) {                                                     /* RULE:PORT_PUBLIC_ONLY */
        ok = e->cfg.signer.pubs(e->cfg.signer.ctx, scope, terms_digest, e->work_ckey, factory ? e->work_fkey : NULL) == 1;
        if (!ok) { drop_keys(e); return 0; }
        e->keys_held = factory ? KEYS_BOTH : KEYS_CONTRIBUTION;
        e->keys_port = 1;
        return 1;
    }
    ok = e->cfg.keys(e->cfg.hook_ctx, scope, terms_digest, factory ? &e->work_fkp : NULL, &e->work_ckp) == 1 &&
         secp256k1_keypair_pub(e->cfg.ctx, &cpk, &e->work_ckp) &&
         secp256k1_ec_pubkey_serialize(e->cfg.ctx, e->work_ckey, &l, &cpk, SECP256K1_EC_COMPRESSED);
    if (ok && factory)
        ok = secp256k1_keypair_pub(e->cfg.ctx, &e->work_fpk, &e->work_fkp) &&
             secp256k1_ec_pubkey_serialize(e->cfg.ctx, e->work_fkey, &l2, &e->work_fpk, SECP256K1_EC_COMPRESSED);
    GZ_SIGN_DECLASSIFY(&ok, sizeof ok);                    /* success depends only on whether a key is there */
    if (!ok) { drop_keys(e); return 0; }
    e->keys_held = factory ? KEYS_BOTH : KEYS_CONTRIBUTION;
    return 1;
}

/* BIP 340 by this party's contribution key, the one the operation holds from the key hook (its caller took it:
 * sign_env, or the round's own operation). 0 (and `sig` zero) if it fails: the message is then not sent
 * (emit_send). `expect`, when given, is the round's own contribution key: a key held that is another (the hook
 * now gives a different one) is no key, as in hold_keys (review B of #115). */
static int sign_digest(gz_sign_t *e, const uint8_t digest[32], uint8_t sig[64], int deterministic, const uint8_t *expect)
{
    uint8_t aux[32] = {0};
    int ok;
    if (expect && !same(e->work_ckey, expect, 33)) {                                            /* RULE:KEYS_SAME_CONTRIBUTION_SIGN */
        memset(sig, 0, 64); e->no_key = 1; return 0;
    }
    if (!deterministic) e->ports.random.fill(e->ports.random.ctx, GZ_RANDOM_ORDINARY, aux, 32);
    ok = secp256k1_schnorrsig_sign32(e->cfg.ctx, sig, digest, &e->work_ckp, aux);
    GZ_SIGN_DECLASSIFY(&ok, sizeof ok);
    if (!ok) { memset(sig, 0, 64); e->no_key = 1; }
    return ok;
}

/* A BIP 340 signature under a 33-byte compressed key's x coordinate. */
static int verify33(const gz_sign_t *e, const uint8_t key[33], const uint8_t digest[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    return (key[0] == 2 || key[0] == 3) && secp256k1_xonly_pubkey_parse(e->cfg.ctx, &pk, key + 1) &&
           secp256k1_schnorrsig_verify(e->cfg.ctx, sig, digest, 32, &pk);
}

static int signed_by(const gz_sign_t *e, const gz_sign_msg_t *m, const uint8_t key[33])
{
    uint8_t d[32];
    if (!m->sig) return 0;
    gz_rmsg_hash(m->kind, m->scope, m->records, m->signed_len, d);
    return verify33(e, key, d, m->sig);
}

/* A message being written: the envelope header, then records; `purpose` is its round's (the way it is
 * signed: via_port), a creation's unless the writer says otherwise. */
typedef struct { uint8_t *buf; size_t cap; uint16_t kind; const uint8_t *scope; const uint8_t *ckey; uint8_t purpose; gz_rmsg_wr_t w; } msg_t;

static void msg_begin(msg_t *m, uint8_t *buf, size_t cap, uint16_t kind, const uint8_t scope[32])
{
    size_t h = gz_rmsg_header(buf, cap, kind, scope);
    m->buf = buf; m->cap = cap; m->kind = kind; m->scope = scope; m->ckey = NULL; m->purpose = GZ_SIGN_PURPOSE_CREATION;
    gz_rmsg_wr_init(&m->w, buf + h, h ? cap - h : 0);
    if (!h) m->w.bad = 1;
}
static size_t msg_end(msg_t *m) { return gz_rmsg_wr_ok(&m->w) ? GZ_RMSG_HEADER + m->w.n : 0; }
/* Record 240 of an envelope (kind, scope, records[0 .. len)) of a round of `purpose` by this party's
 * contribution key: the one the operation holds, or one taken for this signature alone the purpose's way.
 * Keys from the signer port sign through it (the signer hashes the envelope itself and signs with aux_rand
 * of its own: `deterministic` is the key hook's only, D-s1a1b-9); the key hook's, through sign_digest. 0 (and
 * `sig` zero) if there is no key, or `expect` is not this party's key under the scope now. */
static int sign_env(gz_sign_t *e, const uint8_t scope[32], uint16_t kind, const uint8_t *records, size_t len,
                    uint8_t sig[64], int deterministic, const uint8_t *expect, uint8_t purpose)
{
    uint8_t d[32];
    int own = e->keys_held == KEYS_NONE, ok;
    if (own && !take_keys(e, scope, NULL, 0, purpose)) { memset(sig, 0, 64); e->no_key = 1; return 0; }
    if (e->keys_port) {
        ok = (!expect || same(e->work_ckey, expect, 33)) &&                                          /* RULE:PORT_SAME_CONTRIBUTION */
             e->cfg.signer.sign_msg(e->cfg.signer.ctx, scope, kind, records, len, sig) == 1;
        if (!ok) { memset(sig, 0, 64); e->no_key = 1; }
    } else {
        gz_rmsg_hash(kind, scope, records, len, d);
        ok = sign_digest(e, d, sig, deterministic, expect);
    }
    if (own) drop_keys(e);
    return ok;
}

static size_t msg_end_signed(gz_sign_t *e, msg_t *m, int deterministic)
{
    uint8_t sig[64];
    if (!gz_rmsg_wr_ok(&m->w)) return 0;
    if (!sign_env(e, m->scope, m->kind, m->w.p, m->w.n, sig, deterministic, m->ckey, m->purpose)) return 0;   /* no key: nothing to send */
    gz_rmsg_put(&m->w, GZ_RMSG_SIG_TYPE, sig, 64);
    return msg_end(m);
}

/* ---- the round definition ---- */

/* The spent outpoint of a one-input transaction in 7.1's encoding: txid, then
 * the index big-endian. */
static void spent_of(const gz_sign_tx_t *tx, uint8_t out[36])
{
    memcpy(out, tx->outpoint, 32);
    wr32(out + 32, le32(tx->outpoint + 32));
}

int gz_sign_item_set_tx(gz_sign_def_t *d, uint16_t i, const uint8_t *tx, size_t len)
{
    if (i >= GZ_SIGN_MAX_ITEMS) return 0;
    gz_sign_item_t *it = &d->items[i];
    if (len > GZ_SIGN_MAX_TX || d->tx_used > GZ_SIGN_MAX_TX_BYTES || len > GZ_SIGN_MAX_TX_BYTES - d->tx_used) {   /* RULE:TX_POOL_SET_ROOM RULE:TX_POOL_SET_ITEM */
        it->tx_off = 0;
        it->tx_len = 0;
        d->tx_used = GZ_SIGN_MAX_TX_BYTES + 1u;            /* full: check_def refuses (reason 9) RULE:TX_POOL_SET_FULL */
        return 0;
    }
    it->tx_off = d->tx_used;
    it->tx_len = (uint16_t)len;
    if (len) memcpy(d->tx_bytes + d->tx_used, tx, len);
    d->tx_used += (uint32_t)len;
    return 1;
}

/* Check a definition and compute each item's key-aggregation cache (tweaked),
 * tweak and signature digest, and the tree digest. Every key is parsed here,
 * before any other call. Returns GZ_SIGN_WHY_NONE or why it is refused. */
static uint8_t check_def(gz_sign_t *e, gz_sign_def_t *d, gz_sign_round_t *r)
{
    const secp256k1_context *ctx = e->cfg.ctx;
    secp256k1_pubkey pks[GZ_SIGN_MAX_PARTICIPANTS], cpk;
    const secp256k1_pubkey *ptrs[GZ_SIGN_MAX_SIGNERS];
    secp256k1_xonly_pubkey agg, out_x;
    secp256k1_pubkey out_pk;
    uint8_t ser[32], spent[36];
    uint64_t amount;
    const uint8_t *script;
    size_t slen;
    gz_sign_tx_t ptx;
    gz_sign_tx_t tx;
    int me = -1, prev_tier = 0, roots = 0;
    uint16_t own[GZ_SIGN_MAX_PARTICIPANTS] = {0};
    size_t n_slots = 0;
    if (d->n_participants < 2 || d->n_participants > GZ_SIGN_MAX_PARTICIPANTS) return GZ_SIGN_WHY_INVALID_ROUND;
    if (d->n_tiers < 1 || d->n_tiers > GZ_SIGN_MAX_TIERS || d->n_items < 1 || d->n_items > GZ_SIGN_MAX_ITEMS) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:ITEMS_CEILING */
    if (!same(d->host_key, d->participants[0].contribution_key, 33)) return GZ_SIGN_WHY_INVALID_ROUND;
    for (int i = 0; i < d->n_participants; i++) {
        const gz_tree_participant_t *p = &d->participants[i];
        if (!secp256k1_ec_pubkey_parse(ctx, &pks[i], p->factory_key, 33) ||
            !secp256k1_ec_pubkey_parse(ctx, &cpk, p->contribution_key, 33)) return GZ_SIGN_WHY_INVALID_ROUND;
        /* Keys are told apart by their x coordinate: a contribution key signs and is
         * checked x-only (BIP 340), so two that differ in the parity byte are one key (review B, B13). */
        if (same(p->factory_key + 1, p->contribution_key + 1, 32)) return GZ_SIGN_WHY_INVALID_ROUND;
        for (int j = 0; j < i; j++)                                                   /* RULE:DUPLICATE_KEYS */
            if (same(p->factory_key + 1, d->participants[j].factory_key + 1, 32) || same(p->factory_key + 1, d->participants[j].contribution_key + 1, 32) ||
                same(p->contribution_key + 1, d->participants[j].factory_key + 1, 32) ||
                same(p->contribution_key + 1, d->participants[j].contribution_key + 1, 32)) return GZ_SIGN_WHY_INVALID_ROUND;
        /* Every participant's link is (host key, its contribution key): with the keys distinct, so are the links. */
        if (same(p->contribution_key, e->work_ckey, 33) &&
            (e->keys_held != KEYS_BOTH || same(p->factory_key, e->work_fkey, 33))) me = i;
    }
    /* S5: this party's current keys under the scope, exactly once (duplicates are refused above): both
     * from the key hook, or at a start the contribution key saved with the round (its factory key is
     * then the one beside it). */
    if (me < 0 || (me == 0) != (e->cfg.host != 0)) return GZ_SIGN_WHY_NOT_MY_KEY;    /* RULE:S5_CURRENT_KEY */
    r->me = (uint8_t)me;
    /* The transaction pool (D-s2b-3-1): a definition whose bytes did not fit is refused before any nonce
     * (reason 9), and every item's bytes lie inside the bytes in use, so that no item is read past what
     * its builder placed (an item may be moved, as a builder that reorders its items does). */
    if (d->tx_used > GZ_SIGN_MAX_TX_BYTES) return GZ_SIGN_WHY_CAPACITY;              /* RULE:TX_POOL_CEILING */
    for (int j = 0; j < d->n_items; j++) {
        const gz_sign_item_t *x = &d->items[j];
        if (x->tx_len > GZ_SIGN_MAX_TX || x->tx_off > d->tx_used || x->tx_len > d->tx_used - x->tx_off) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:TX_POOL_ITEM_MAX RULE:TX_POOL_OFF RULE:TX_POOL_END RULE:TX_POOL_SUM */
    }
    /* Each item's transaction id, once (an item whose bytes do not parse has none), so that finding what an
     * item spends is not a hash of every other item per item: at I = 8N that was I^2 hashes a definition.
     * Every item's length is inside GZ_SIGN_MAX_TX and the pool's bytes in use (the layout above). */
    for (int j = 0; j < d->n_items; j++) {
        e->work_txok[j] = gz_sign_tx_parse(gz_sign_item_tx(d, (uint16_t)j), d->items[j].tx_len, &ptx);
        if (e->work_txok[j]) gz_sign_txid(gz_sign_item_tx(d, (uint16_t)j), d->items[j].tx_len, e->work_txid[j]);
    }
    for (int i = 0; i < d->n_items; i++) {
        gz_sign_item_t *it = &d->items[i];
        if (it->tier < prev_tier || it->tier > prev_tier + (i > 0) || it->tier >= d->n_tiers) return GZ_SIGN_WHY_INVALID_ROUND;
        prev_tier = it->tier;
        if (it->mode != GZ_SIGN_MODE_KEYPATH || it->has_merkle_root > 1) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:FIXED_MODE */
        if (it->n_signers < 2 || it->n_signers > GZ_SIGN_MAX_SIGNERS || it->signers[0] != 0) return GZ_SIGN_WHY_INVALID_ROUND;
        for (int s = 0; s < it->n_signers; s++) {
            if (it->signers[s] >= d->n_participants) return GZ_SIGN_WHY_INVALID_ROUND;
            if (s > 0 && it->signers[s] <= it->signers[s - 1]) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:DUPLICATE_SIGNERS */
            ptrs[s] = &pks[it->signers[s]];
            own[it->signers[s]]++;
        }
        /* The slot pool (7.3): this item's signers take the next slots; a round of more than the pool holds
         * is refused before any nonce (reason 9). */
        if (n_slots + it->n_signers > GZ_SIGN_MAX_SLOTS) return GZ_SIGN_WHY_CAPACITY;   /* RULE:SLOTS_CEILING */
        r->first_slot[i] = (uint16_t)n_slots;
        n_slots += it->n_signers;
        if (!gz_sign_tx_parse(gz_sign_item_tx(d, (uint16_t)i), it->tx_len, &tx) || tx.witness_item) return GZ_SIGN_WHY_INVALID_ROUND;
        if (!secp256k1_musig_pubkey_agg(ctx, NULL, &agg, &r->cache[i], ptrs, it->n_signers)) return GZ_SIGN_WHY_INVALID_ROUND;
        if (!secp256k1_xonly_pubkey_serialize(ctx, ser, &agg)) return GZ_SIGN_WHY_INVALID_ROUND;
        gz_sign_taptweak(ser, it->has_merkle_root ? it->merkle_root : NULL, r->tweak[i]);
        if (!secp256k1_musig_pubkey_xonly_tweak_add(ctx, &out_pk, &r->cache[i], r->tweak[i])) return GZ_SIGN_WHY_INVALID_ROUND;
        if (!secp256k1_xonly_pubkey_from_pubkey(ctx, &out_x, NULL, &out_pk)) return GZ_SIGN_WHY_INVALID_ROUND;
        if (!secp256k1_xonly_pubkey_serialize(ctx, ser, &out_x)) return GZ_SIGN_WHY_INVALID_ROUND;
        if (it->spent_script[0] != 0x51 || it->spent_script[1] != 0x20 || !same(it->spent_script + 2, ser, 32)) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:SCRIPT_MATCH */
        /* What the item spends exists: the funding output, or an output of
         * another item, with exactly the amount and script the digest names. */
        spent_of(&tx, spent);
        if (same(spent, d->funding_txid, 32) && be32(spent + 32) == d->funding_vout) {
            if (it->spent_amount != d->funding_amount || !same(it->spent_script, d->funding_script, 34)) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:FUNDING_MATCH */
            /* C1: the funding output needs every participant (the signers are strictly
             * increasing positions among them, so this many is all of them). */
            if (it->n_signers != d->n_participants) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:C1_ROOT_ALL */
            roots++;
        } else {
            int found = 0;
            for (int j = 0; j < d->n_items && !found; j++) {
                if (j == i || !e->work_txok[j] || !same(e->work_txid[j], spent, 32)) continue;
                if (!gz_sign_tx_parse(gz_sign_item_tx(d, (uint16_t)j), d->items[j].tx_len, &ptx)) continue;
                found = 1;
                if (!gz_sign_tx_output(&ptx, be32(spent + 32), &amount, &script, &slen) ||
                    amount != it->spent_amount || slen != 34 || !same(script, it->spent_script, 34)) return GZ_SIGN_WHY_INVALID_ROUND;
                /* C6, children before parents: an item is signed in the tier of the item
                 * whose output it spends or in an earlier one, so that nobody helps make an
                 * output before holding the signed transactions that spend it (review B, B6). */
                if (it->tier > d->items[j].tier) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:C6_CHILDREN_FIRST */
            }
            if (!found) return GZ_SIGN_WHY_INVALID_ROUND;
        }
        gz_sign_tx_sighash(&tx, it->spent_amount, it->spent_script, r->digest[i]);
    }
    if (roots < 1 || prev_tier != d->n_tiers - 1) return GZ_SIGN_WHY_INVALID_ROUND;
    /* I_m (7.2): no member signs more items than one member's messages hold (reason 9). The host signs
     * every item and sends no list of its own. */
    for (int j = 1; j < d->n_participants; j++)
        if (own[j] > GZ_SIGN_MAX_OWN_ITEMS) return GZ_SIGN_WHY_CAPACITY;            /* RULE:OWN_ITEMS_CEILING RULE:OWN_ITEMS_FIRST RULE:OWN_ITEMS_LAST */
    r->n_slots = (uint16_t)n_slots;
    gz_sign_tree_digest(d, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, d->tree_digest);
    return GZ_SIGN_WHY_NONE;
}

/* ---- messages.md 7.1 and 7.12 ---- */

static void h8(gz_sign_sha256_t *s, uint32_t v) { uint8_t b = (uint8_t)v; gz_sign_sha256_write(s, &b, 1); }
static void h16(gz_sign_sha256_t *s, uint32_t v) { uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v}; gz_sign_sha256_write(s, b, 2); }
static void h32(gz_sign_sha256_t *s, uint32_t v) { uint8_t b[4]; wr32(b, v); gz_sign_sha256_write(s, b, 4); }
static void h64(gz_sign_sha256_t *s, uint64_t v) { h32(s, (uint32_t)(v >> 32)); h32(s, (uint32_t)v); }

/* n_items, then per item: index, spent, sighash, mode, mode_data, signers. */
static void hash_items(gz_sign_sha256_t *s, const gz_sign_def_t *d, const uint8_t (*digest)[32], const uint8_t (*tweak)[32])
{
    gz_sign_tx_t tx;
    uint8_t spent[36];
    h32(s, d->n_items);
    for (int i = 0; i < d->n_items; i++) {
        const gz_sign_item_t *it = &d->items[i];
        memset(spent, 0, sizeof spent);
        if (gz_sign_tx_parse(gz_sign_item_tx(d, (uint16_t)i), it->tx_len, &tx)) spent_of(&tx, spent);
        h32(s, (uint32_t)i);
        gz_sign_sha256_write(s, spent, 36);
        gz_sign_sha256_write(s, digest[i], 32);
        h8(s, it->mode);
        gz_sign_sha256_write(s, tweak[i], 32);
        h16(s, it->n_signers);
        for (int k = 0; k < it->n_signers; k++) h16(s, it->signers[k]);
    }
}

/* funding, funding_amount, n_participants, participants (factory keys). */
static void hash_funding(gz_sign_sha256_t *s, const gz_sign_def_t *d)
{
    gz_sign_sha256_write(s, d->funding_txid, 32);
    h32(s, d->funding_vout);
    h64(s, d->funding_amount);
    h16(s, d->n_participants);
    for (int i = 0; i < d->n_participants; i++) gz_sign_sha256_write(s, d->participants[i].factory_key, 33);
}

void gz_sign_round_id(const gz_sign_def_t *d, const uint8_t (*digest)[32], const uint8_t (*tweak)[32],
                      const uint8_t host_random[32], uint8_t out[32])
{
    static const uint8_t protocol[4] = {GZ_RMSG_PROTOCOL_0, GZ_RMSG_PROTOCOL_1, GZ_RMSG_PROTOCOL_2, GZ_RMSG_PROTOCOL_3};
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "gazpacho/round_id");
    gz_sign_sha256_write(&s, protocol, 4);
    gz_sign_sha256_write(&s, d->chain, 32);
    gz_sign_sha256_write(&s, d->host_key, 33);
    gz_sign_sha256_write(&s, d->outer_digest, 32);
    gz_sign_sha256_write(&s, d->terms_digest, 32);
    hash_funding(&s, d);
    for (int i = 0; i < d->n_participants; i++) gz_sign_sha256_write(&s, d->participants[i].contribution_key, 33);
    h8(&s, d->purpose);
    h8(&s, d->n_tiers);
    for (int t = 0; t < d->n_tiers; t++) {
        uint32_t n = 0;
        for (int i = 0; i < d->n_items; i++) n += d->items[i].tier == t;
        h32(&s, n);
    }
    hash_items(&s, d, digest, tweak);
    gz_sign_sha256_write(&s, host_random, 32);                            /* RULE:S4_FRESH_ID */
    gz_sign_sha256_done(&s, out);
}

void gz_sign_tree_digest(const gz_sign_def_t *d, const uint8_t (*digest)[32], const uint8_t (*tweak)[32], uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "gazpacho/tree");
    gz_sign_sha256_write(&s, d->chain, 32);
    hash_funding(&s, d);
    hash_items(&s, d, digest, tweak);
    gz_sign_sha256_done(&s, out);
}

/* The keep clock (gz_sign_t keep_now): never back. Wall time while the wall clock runs ahead of it, else the
 * monotonic clock's progress; a start raises it to the newest time its records hold. */
static uint64_t keep_clock(gz_sign_t *e)
{
    uint64_t m = e->ports.clock.mono_ms ? e->ports.clock.mono_ms(e->ports.clock.ctx) : 0;
    uint64_t w = e->ports.clock.now_ms ? e->ports.clock.now_ms(e->ports.clock.ctx) : 0;
    if (e->keep_mono_set && m > e->keep_mono) e->keep_now += m - e->keep_mono;
    e->keep_mono = m;
    e->keep_mono_set = 1;
    if (w > e->keep_now) e->keep_now = w;
    return e->keep_now;
}

/* ---- rounds held in memory ---- */

static gz_sign_round_t *find(gz_sign_t *e, const uint8_t id[32])
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (e->rounds[i].state != GZ_SIGN_ROUND_FREE && same(e->rounds[i].id, id, 32)) return &e->rounds[i];
    return NULL;
}

/* The refused identifiers: the newest exactly, all of them in the filter. */
static void filter_positions(const gz_sign_t *e, const uint8_t id[32], uint32_t pos[GZ_SIGN_KNOWN_FILTER_K])
{
    uint8_t h[32];
    (void)e;
    tagged("gazpacho/known-filter", id, 32, NULL, 0, h);
    for (int k = 0; k < GZ_SIGN_KNOWN_FILTER_K; k++)
        pos[k] = ((uint32_t)h[3 * k] | (uint32_t)h[3 * k + 1] << 8 | (uint32_t)h[3 * k + 2] << 16) & ((1u << GZ_SIGN_KNOWN_FILTER_BITS) - 1u);
}

/* Among the newest refused identifiers, which are held exactly: never a false "yes". */
static int known_exactly(const gz_sign_t *e, const uint8_t id[32])
{
    size_t n = e->n_known < GZ_SIGN_MAX_KNOWN ? e->n_known : GZ_SIGN_MAX_KNOWN;
    for (size_t i = 0; i < n; i++)
        if (same(e->known[i], id, 32)) return 1;
    return 0;
}

static int is_known(const gz_sign_t *e, const uint8_t id[32])
{
    uint32_t pos[GZ_SIGN_KNOWN_FILTER_K];
    if (known_exactly(e, id)) return 1;
    filter_positions(e, id, pos);
    for (int k = 0; k < GZ_SIGN_KNOWN_FILTER_K; k++)                         /* RULE:KNOWN_FILTER */
        if (!(e->known_filter[pos[k] >> 3] >> (pos[k] & 7) & 1u)) return 0;
    return 1;
}

static void add_known(gz_sign_t *e, const uint8_t id[32])
{
    uint32_t pos[GZ_SIGN_KNOWN_FILTER_K];
    memcpy(e->known[e->n_known % GZ_SIGN_MAX_KNOWN], id, 32);
    e->n_known++;
    filter_positions(e, id, pos);
    for (int k = 0; k < GZ_SIGN_KNOWN_FILTER_K; k++) e->known_filter[pos[k] >> 3] |= (uint8_t)(1u << (pos[k] & 7));
}

/* A round that is over for this party: nothing more will be sent or asked for it. */
static int settled(const gz_sign_round_t *r)
{
    return r->state == GZ_SIGN_ROUND_ABORTED || r->state == GZ_SIGN_ROUND_FAILED || r->state == GZ_SIGN_ROUND_DONE ||
           r->state == GZ_SIGN_ROUND_LIVE || r->state == GZ_SIGN_ROUND_DEAD || r->state == GZ_SIGN_ROUND_NOT_LIVE;
}

static void wipe_secrets(gz_sign_t *e, gz_sign_round_t *r);

/* The engine's own secret nonces of round r. Its signer round (if any) stays: with them gone the engine asks
 * it for no partial again (S2_PARTIAL_NEEDS_SECRET), only for the finals and the ack. */
static void wipe_nonces(gz_sign_round_t *r)
{
    wipe(r->secnonce, sizeof r->secnonce);           /* RULE:WIPE_ON_ABORT */
    memset(r->secnonce_serial, 0, sizeof r->secnonce_serial);
}

/* A round that fails or is cancelled while it may still be taken up again and acked: one with partial
 * signatures out (member_result revives an Unfinished round). Its signer round stays open until the round
 * leaves memory or is settled (wipe_secrets), so that the signer, which made its partials, checks its ack
 * (C6); only its secret nonces go now. Any other round: everything goes (review of #329, H1). */
static void wipe_failed(gz_sign_t *e, gz_sign_round_t *r)
{
    if (r->ever_partial) wipe_nonces(r);              /* RULE:PORT_KEEP_REVIVABLE */
    else wipe_secrets(e, r);
}

static void wipe_secrets(gz_sign_t *e, gz_sign_round_t *r)
{
    wipe_nonces(r);
    if (r->sg_handle) {                               /* the signer forgets the round and wipes its nonces */
        if (PORT(e)) e->cfg.signer.close(e->cfg.signer.ctx, r->sg_handle);   /* RULE:PORT_CLOSE_ON_WIPE */
        r->sg_handle = 0;
    }
    r->sg_partial = 0;                                /* RULE:PORT_WIPE_MADE */
}

/* Open round r in the signer port (signing.h) if it is set and r has no signer round yet. 1 if the port is
 * not set, or the round is open; 0 if the signer refused it (its own checks). */
static int port_open(gz_sign_t *e, gz_sign_round_t *r)
{
    uint32_t h = 0;
    if (!via_port(e, r->def.purpose) || r->sg_handle) return 1;                     /* RULE:ROUTE_OPEN */
    if (e->cfg.signer.open(e->cfg.signer.ctx, r, &h) != 1 || !h) return 0;          /* RULE:PORT_OPEN_REFUSES */
    r->sg_handle = h;                                 /* sg_partial is 0: cleared with the last handle (wipe_secrets) */
    return 1;
}

/* A round leaving memory: the exposure entry it made keeps its state, so that
 * C10 and gz_sign_resolve still reach it (review A, F3). */
static void keep_exposed_state(gz_sign_t *e, const gz_sign_round_t *r)
{
    /* A round with partial signatures out that leaves memory while still running is Unfinished: nothing
     * here will finish it, and Unfinished is what gz_sign_resolve and the unfinished deadline take (review B, B5). */
    uint8_t state = r->state == GZ_SIGN_ROUND_ACTIVE ? GZ_SIGN_ROUND_UNFINISHED : r->state;
    for (size_t i = 0; i < e->n_exposures; i++)
        if (same(e->exposed[i].round_id, r->id, 32)) {
            e->exposed[i].state = state; e->exposed[i].why = r->why; e->exposed[i].ticks = 0; e->exposed[i].ack_tip = r->ack_tip;   /* RULE:KEEP_EVICTED */
            e->exposed[i].has_ack_depth = r->has_ack_depth; e->exposed[i].ack_depth = r->ack_depth;
        }
}

/* The exposure entry of a round, whether it is held in a slot or has left memory, or NULL. */
static gz_sign_exposed_t *exposed_of(gz_sign_t *e, const uint8_t id[32])
{
    for (size_t i = 0; i < e->n_exposures; i++)
        if (same(e->exposed[i].round_id, id, 32)) return &e->exposed[i];
    return NULL;
}

/* A creation that is Dead (C4(d): an input of its funding transaction was spent elsewhere and buried, so
 * its funding output can never exist) is no longer consulted: its record leaves the C7 set, which makes
 * room for the next (review B, B8). The journal keeps the record. Dead is the only end that drops one: a
 * creation funded, not live has its output on the chain, with this member's partial signatures out for its
 * tree, so its record stays for ever (safety-rule.md C7). */
static void drop_exposure(gz_sign_t *e, const uint8_t id[32])
{
    gz_sign_exposed_t *x = exposed_of(e, id);
    size_t i;
    if (!x) return;
    i = (size_t)(x - e->exposed);
    e->n_exposures--;
    e->exposures[i] = e->exposures[e->n_exposures];
    e->exposed[i] = e->exposed[e->n_exposures];
    memset(&e->exposures[e->n_exposures], 0, sizeof e->exposures[0]);
    memset(&e->exposed[e->n_exposures], 0, sizeof e->exposed[0]);
}

/* The entry of a round that has left memory, or NULL. */
static gz_sign_exposed_t *evicted(gz_sign_t *e, const uint8_t id[32])
{
    for (size_t i = 0; i < e->n_exposures; i++)
        if (e->exposed[i].state != GZ_SIGN_ROUND_FREE && same(e->exposed[i].round_id, id, 32)) return &e->exposed[i];
    return NULL;
}

static int may_have_released(const gz_sign_round_t *r, uint8_t why);

/* Host: what is kept of a round that leaves the slots Complete, Done or Failed (P4.3 item 8): enough to
 * answer a member's status request, to resend its results, and for the reason-6 excuse, until its
 * scope's Closing end (gz_sign_forget_scope). Full: the oldest goes. */
static void keep_round(gz_sign_t *e, const gz_sign_round_t *r)
{
    gz_sign_kept_t *k = NULL;
    for (int i = 0; i < GZ_SIGN_MAX_KEPT; i++) {
        gz_sign_kept_t *c = &e->kept[i];
        if (!c->used) { k = c; break; }
        if (!k || c->seq < k->seq) k = c;
    }
    memset(k, 0, sizeof *k);
    k->used = 1;
    k->state = r->state; k->why = r->why; k->released = (uint8_t)may_have_released(r, r->why);
    k->n_participants = r->def.n_participants; k->n_tiers = r->def.n_tiers; k->n_items = r->def.n_items;
    k->blamed = r->blamed; k->acked = r->acked; k->seq = r->seq; k->attempt = r->attempt; k->excused = r->excused;
    memcpy(k->id, r->id, 32); memcpy(k->scope, r->def.outer_digest, 32); memcpy(k->check_id, r->check_id, 32);
    memcpy(k->funding_txid, r->def.funding_txid, 32); k->funding_vout = r->def.funding_vout;
    for (int j = 0; j < r->def.n_participants; j++) memcpy(k->ckeys[j], r->def.participants[j].contribution_key, 33);
    for (int t = 0; t < r->def.n_tiers; t++)
        if (r->tier_state[t] == GZ_SIGN_TIER_DONE) k->tiers_done |= (uint8_t)(1u << t);
    for (int i = 0; i < r->def.n_items; i++) {
        k->item_tier[i] = r->def.items[i].tier;
        for (int s = 0; s < r->def.items[i].n_signers; s++) gz_pset_add(&k->item_signers[i], r->def.items[i].signers[s]);
        memcpy(k->final_sig[i], r->final_sig[i], 64);
    }
    k->complete_len = r->complete_len;
    memcpy(k->complete_msg, r->complete_msg, r->complete_len);
}

/* A slot for a new round: a free one, or the oldest settled one, or else the
 * oldest that is not running (review A, F3: a Complete or Unfinished round
 * goes last), whose identifier then moves to the refused set. Never one the
 * embedding keeps (cfg.keep). NULL if every slot runs a round or is kept
 * (refuse). */
static gz_sign_round_t *take_slot(gz_sign_t *e, int replaying)
{
    gz_sign_round_t *best = NULL, *running = NULL, *kept = NULL;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        gz_sign_round_t *r = &e->rounds[i];
        if (r->state == GZ_SIGN_ROUND_FREE) return r;
        if (e->cfg.keep && e->cfg.keep(e->cfg.hook_ctx, r)) {                               /* RULE:KEEP_ROUND */
            if (!kept || r->seq < kept->seq) kept = r;
            continue;
        }
        /* A host's Complete round still collects acks: it runs. */
        if (r->state == GZ_SIGN_ROUND_ACTIVE || (e->cfg.host && r->state == GZ_SIGN_ROUND_COMPLETE)) {
            if (!running || r->seq < running->seq) running = r;
            continue;
        }
        if (!best || settled(r) > settled(best) || (settled(r) == settled(best) && r->seq < best->seq)) best = r;   /* RULE:EVICT_SETTLED_FIRST */
    }
    /* A start pushes out the rounds the running engine pushed out, in the same order (review B, B5). Only
     * when every slot holds a running round, which no journal of this engine does, the oldest of them
     * goes, so that a start never fails for room; where the embedding keeps every one, the oldest of all. */
    if (!best && replaying) best = running ? running : kept;                                /* RULE:KEEP_START_HAS_ROOM */
    if (!best) return NULL;
    add_known(e, best->id);
    if (best->ever_partial) keep_exposed_state(e, best);
    if (e->cfg.host && (best->state == GZ_SIGN_ROUND_COMPLETE || best->state == GZ_SIGN_ROUND_DONE ||
                        best->state == GZ_SIGN_ROUND_FAILED)) keep_round(e, best);   /* RULE:KEEP_HOST_RESULTS */
    wipe_secrets(e, best);
    memset(best, 0, sizeof *best);
    return best;
}

/* Move a checked round from `pending` into a slot. NULL if no slot can be had. */
static gz_sign_round_t *adopt(gz_sign_t *e, int replaying)
{
    gz_sign_round_t *r = take_slot(e, replaying);
    if (r) *r = e->pending;
    memset(&e->pending, 0, sizeof e->pending);
    return r;
}

/* The fields of a definition the engine takes from the proposal itself,
 * whatever the builder wrote there. */
static void def_from_proposal(gz_sign_def_t *d, const gz_tree_proposal_t *p)
{
    d->purpose = p->purpose;
    d->n_participants = (uint8_t)p->n_participants;
    for (size_t i = 0; i < p->n_participants; i++) d->participants[i] = p->participants[i];
    memcpy(d->terms_digest, p->terms_digest, 32);
    memcpy(d->funding_txid, p->funding_txid, 32);
    d->funding_vout = p->funding_vout;
    d->funding_amount = p->funding_amount;
    memcpy(d->funding_script, p->funding_script, 34);
    d->end_height = p->end_height;
    d->design2 = p->has_distribution ? 1 : 0;
}

/* C7: remember an exposure record (outpoint, tree digest) and the round that
 * made it, one entry per round (P4.3 item 6: two attempts of one tree on one
 * outpoint each keep their state); removed only when its round is resolved
 * Dead, never when it is funded, not live. 0 if there is no room: never dropped silently, the engine then
 * refuses every new round (review A, F2). */
static int add_exposure(gz_sign_t *e, const uint8_t txid[32], uint32_t vout, const uint8_t digest[32], const uint8_t round_id[32],
                        const uint8_t (*fin)[36], uint8_t n_fin, uint8_t purpose)
{
    size_t i;
    for (i = 0; i < e->n_exposures; i++)
        if (same(e->exposures[i].funding.txid, txid, 32) && e->exposures[i].funding.vout == vout &&
            same(e->exposures[i].tree_digest, digest, 32) && same(e->exposed[i].round_id, round_id, 32)) break;   /* RULE:EXPOSURE_PER_ROUND */
    if (i == e->n_exposures) {
        if (e->n_exposures == GZ_SIGN_MAX_EXPOSURES) { e->exposures_lost = 1; return 0; }   /* RULE:EXPOSURE_NOT_DROPPED */
        memcpy(e->exposures[i].funding.txid, txid, 32);
        e->exposures[i].funding.vout = vout;
        memcpy(e->exposures[i].tree_digest, digest, 32);
        e->n_exposures++;
        e->exposed[i].has_scope = 0; e->exposed[i].since_ms = 0; e->exposed[i].ack_tip = 0;
        e->exposed[i].has_ack_depth = 0; e->exposed[i].ack_depth = 0;
        e->exposed[i].archived = 0;
    }
    memcpy(e->exposed[i].round_id, round_id, 32);
    e->exposed[i].n_fin = n_fin > GZ_SIGN_FUND_INPUTS_KEPT ? GZ_SIGN_FUND_INPUTS_KEPT : n_fin;
    if (fin) memcpy(e->exposed[i].fin, fin, (size_t)e->exposed[i].n_fin * 36);
    e->exposed[i].state = GZ_SIGN_ROUND_FREE;                   /* held in a slot */
    e->exposed[i].why = 0; e->exposed[i].ticks = 0;
    e->exposed[i].purpose = purpose;
    return 1;
}

/* What an exposure entry knows of its round besides C7: its lobby, and when its first record was saved. */
static void exposure_meta(gz_sign_t *e, const uint8_t round_id[32], const uint8_t scope[32], uint64_t since_ms)
{
    for (size_t i = 0; i < e->n_exposures; i++) {
        gz_sign_exposed_t *x = &e->exposed[i];
        if (!same(x->round_id, round_id, 32)) continue;
        if (!x->has_scope || since_ms < x->since_ms) x->since_ms = since_ms;   /* the round's first tier */
        memcpy(x->scope, scope, 32);
        x->has_scope = 1;
    }
}

/* 1 if an exposure record's field 8 is a cooperative close (purpose 4) rather than a funding transaction:
 * a one-input transaction spending the record's own funding outpoint (field 6: txid, vout big-endian). A
 * funding transaction can never spend its own output, so the two never meet (close.md 6.4, journal.md
 * exposure under purpose 4: the close's bytes in place of the funding transaction). */
static int exposure_is_close(const uint8_t *tx, size_t len, const uint8_t funding[36])
{
    gz_sign_tx_t t;
    return gz_sign_tx_parse(tx, len, &t) && same(t.outpoint, funding, 32) && le32(t.outpoint + 32) == be32(funding + 32);
}

/* Room for round r's exposure record: the round has its entry, or there is space (F2). */
static int exposure_room(const gz_sign_t *e, const gz_sign_round_t *r)
{
    if (e->exposures_lost) return 0;
    for (size_t i = 0; i < e->n_exposures; i++)
        if (same(e->exposed[i].round_id, r->id, 32)) return 1;
    return e->n_exposures < GZ_SIGN_MAX_EXPOSURES;
}

/* C10: the funding outpoints of this party's unresolved rounds (a partial
 * signature sent and the round not ended, or Complete and not yet live). */
static size_t unresolved(gz_sign_t *e)
{
    size_t n = 0;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &e->rounds[i];
        if (r->state == GZ_SIGN_ROUND_UNFINISHED || r->state == GZ_SIGN_ROUND_COMPLETE ||
            (r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial)) {
            memcpy(e->unresolved[n].txid, r->def.funding_txid, 32);
            e->unresolved[n].vout = r->def.funding_vout;
            n++;
        }
    }
    /* and those that left memory unresolved (review A, F3) */
    for (size_t i = 0; i < e->n_exposures; i++) {
        uint8_t s = e->exposed[i].state;
        if (s == GZ_SIGN_ROUND_UNFINISHED || s == GZ_SIGN_ROUND_COMPLETE || s == GZ_SIGN_ROUND_ACTIVE)   /* RULE:C10_EVICTED */
            e->unresolved[n++] = e->exposures[i].funding;
    }
    return n;
}

/* The nonce step's deadline in this party's ticks, from the proposal's nonces_due_ms: the host's rounded
 * down (a host begins no round whose nonces_due_ms is under one tick), a member's rounded up and with a
 * whole step timeout as its margin (signing.h; review B's final check, R1). */
static uint32_t nonce_deadline(const gz_sign_t *e, uint32_t due_ms)
{
    uint64_t t = e->cfg.host ? due_ms / e->cfg.tick_ms : (due_ms + e->cfg.tick_ms - 1) / e->cfg.tick_ms;
    if (t < 1) t = 1;
    if (!e->cfg.host) t += e->cfg.deadline_ticks;                                /* RULE:NONCE_MARGIN */
    return t > 0xffffffffu ? 0xffffffffu : (uint32_t)t;
}

/* The links of a round (composite-node.md section 3): the host's to participant j, a member's to the host. */
static void link_to(const gz_sign_round_t *r, uint8_t j, gz_link_t *l)
{
    memcpy(l->local.key, r->def.participants[r->me].contribution_key, 33);
    memcpy(l->remote.key, r->def.participants[j].contribution_key, 33);
}
/* 1 if `l` is the round's own link to participant j. */
static int is_link_of(const gz_sign_round_t *r, uint8_t j, const gz_link_t *l)
{
    return same(l->local.key, r->def.participants[r->me].contribution_key, 33) &&
           same(l->remote.key, r->def.participants[j].contribution_key, 33);
}

/* 1 if round r's funding spends one of the `n` inputs `fin` (H11). */
static int shares_input(const uint8_t (*fin)[36], uint8_t n, const gz_sign_round_t *r)
{
    for (int a = 0; a < n; a++)
        for (int k = 0; k < r->n_fin; k++)
            if (same(fin[a], r->fin[k], 36)) return 1;
    return 0;
}

/* A round's state H11 passes over: no round (Free), or Dead (an input of its funding spent elsewhere and
 * buried: its funding output can never exist). Abandoned is not: its funding can still be buried late, and C11
 * then revives it. Live is not either: its funding output exists, and a next attempt beside it would be a
 * second factory of the lobby (re-reviews of #137, round 3). */
static int settled_for_good(uint8_t st)
{
    return st == GZ_SIGN_ROUND_FREE || st == GZ_SIGN_ROUND_DEAD;   /* RULE:H11_SETTLED_ABANDONED */
}

/* A state whose factory can be, or is, live: acked and not yet live (Complete, also given up by the host),
 * Abandoned (C11 revives a late burial), Live; or, with partial signatures out, Unfinished or running. Funded,
 * not live is none of them: it never becomes live, and its input is spent, so asking a next attempt to spend it
 * would refuse the lobby for ever (its output and its transaction stay refused: closed_outpoint, H11_SAME_TX_EXPOSED). */
static int may_go_live(uint8_t st)
{
    return st == GZ_SIGN_ROUND_COMPLETE || st == GZ_SIGN_ROUND_ABANDONED || st == GZ_SIGN_ROUND_LIVE ||   /* RULE:H11_SHARED_STATES */
           st == GZ_SIGN_ROUND_UNFINISHED || st == GZ_SIGN_ROUND_ACTIVE;                                /* RULE:H11_NOT_LIVE_PASSED */
}

/* The state of exposure entry i's round: the held round's, else the entry's own. */
static uint8_t entry_state(const gz_sign_t *e, size_t i)
{
    if (e->exposed[i].state != GZ_SIGN_ROUND_FREE) return e->exposed[i].state;
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
        if (e->rounds[k].state != GZ_SIGN_ROUND_FREE && same(e->rounds[k].id, e->exposed[i].round_id, 32)) return e->rounds[k].state;
    return GZ_SIGN_ROUND_FREE;
}

/* C7, "one tree per funding output, ever" (safety-rule.md): CLOSED if a creation on output txid:vout ended funded, not
 * live. The output is on the chain and is no factory of this member's: nothing on it is signed again, or ever Live.
 * With records lost at the start none may say so of any output: UNKNOWN, never open. */
int gz_sign_output_closed(const gz_sign_t *e, const uint8_t txid[32], uint32_t vout)
{
    if (!e || !txid) return GZ_SIGN_OUTPUT_CLOSED;
    for (size_t i = 0; i < e->n_exposures; i++)
        if (e->exposed[i].purpose != GZ_SIGN_PURPOSE_CLOSE && same(e->exposures[i].funding.txid, txid, 32) &&
            e->exposures[i].funding.vout == vout && entry_state(e, i) == GZ_SIGN_ROUND_NOT_LIVE) return GZ_SIGN_OUTPUT_CLOSED;   /* RULE:C7_NOT_LIVE_CLOSED */
    if (e->exposures_lost) return GZ_SIGN_OUTPUT_UNKNOWN;                                   /* RULE:C7_LOST_UNKNOWN */
    return GZ_SIGN_OUTPUT_OPEN;
}

/* C7 for creation round r: 1 if it may not be signed for its funding outpoint, an exposure record being there for
 * another tree, or for any tree once that creation ended funded, not live. Asked at the proposal, again before the
 * partial signatures, and again before the ack. Records lost are not its question: exposure_room refuses a round
 * then (reason 9), and the ack asks for them itself. */
static int closed_outpoint(const gz_sign_t *e, const gz_sign_round_t *r)
{
    for (size_t i = 0; i < e->n_exposures; i++) {
        if (e->exposed[i].purpose == GZ_SIGN_PURPOSE_CLOSE || !same(e->exposures[i].funding.txid, r->def.funding_txid, 32) ||
            e->exposures[i].funding.vout != r->def.funding_vout) continue;
        if (!same(e->exposures[i].tree_digest, r->def.tree_digest, 32)) return 1;                   /* RULE:C7_OTHER_TREE */
    }
    return gz_sign_output_closed(e, r->def.funding_txid, r->def.funding_vout) == GZ_SIGN_OUTPUT_CLOSED;
}

/* H11 (safety-rule.md), checked by the member, not taken on trust, at the proposal and again before its
 * partial signatures (re-review B of #137, M2): 1 if round r, a creation attempt of its lobby, may not be
 * signed. A round of no known lobby counts as this lobby's (fail closed).
 *  - H11 asks for a new funding transaction: r's funding transaction may not be that of any other round of
 *    the lobby but a Dead one, held or with an exposure entry, Abandoned and Live included (re-review B of
 *    #137, H1): once it is buried, both outpoints exist, and two factories of one lobby could be live,
 *    while the funding engine follows a factory's later records by txid alone. A held Aborted round (no
 *    partial signature out) counts too, which fails closed: its outpoint may be reused (C7), its transaction
 *    for another output may not.
 *  - Beside an attempt on another outpoint whose funding can still be, or is, buried (may_go_live: acked,
 *    Abandoned, Live, or with partial signatures out), held in memory or not (review B of #122, M2), r's
 *    funding spends an input of that one's funding, so that at most one of the two can ever be funded (C10).
 *    Abandoned and Live count (re-reviews of #137, round 3, review D's H-1): every attempt of a lobby has the
 *    same factory keys, and an Abandoned one funded late is revived by C11, so a second funded beside it
 *    would make two live factories of one lobby. A held Aborted round is passed over here: it released
 *    nothing, so it can never be funded.
 * The same outpoint is C7's and C10's, not H11's.
 * An attempt archived under the watch budget (gz_sign_archive_scope; #141, round 3, design row 55) is a closed
 * seat's: kept, not consulted for the shared input (C7 "Compact records"; H11 holds while the seat is open),
 * since a later seat's trees are on a fresh funding output and an archived attempt is never Live for this
 * member (C11). Its funding transaction is still not reused (the same-txid refusal, fail closed). */
static int archived_id(const gz_sign_t *e, const uint8_t id[32]);
static int h11_refuses(gz_sign_t *e, const gz_sign_round_t *r)
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *o = &e->rounds[i];
        if (o == r || o->def.purpose == GZ_SIGN_PURPOSE_CLOSE || settled_for_good(o->state) ||   /* RULE:H11_CREATION_ONLY */
            !same(o->def.outer_digest, r->def.outer_digest, 32) ||
            (same(o->def.funding_txid, r->def.funding_txid, 32) && o->def.funding_vout == r->def.funding_vout)) continue;
        if (same(o->def.funding_txid, r->def.funding_txid, 32)) return 1;                           /* RULE:H11_SAME_TX */
        if (archived_id(e, o->id)) continue;                                                        /* RULE:H11_ARCHIVED_HELD */
        /* funded, not live counts too: its funding exists, as a Live one's (fail closed) */
        if (o->state != GZ_SIGN_ROUND_COMPLETE && o->state != GZ_SIGN_ROUND_ABANDONED && o->state != GZ_SIGN_ROUND_LIVE &&   /* RULE:H11_MEMBER_STATES */
            o->state != GZ_SIGN_ROUND_NOT_LIVE) continue;
        if (!shares_input((const uint8_t (*)[36])o->fin, o->n_fin, r)) return 1;                    /* RULE:H11_MEMBER */
    }
    for (size_t i = 0; i < e->n_exposures; i++) {
        const gz_sign_exposed_t *x = &e->exposed[i];
        const gz_sign_round_t *o = x->state == GZ_SIGN_ROUND_FREE ? find(e, x->round_id) : NULL;
        uint8_t st = o ? o->state : x->state;
        if (o == r || settled_for_good(st) || x->purpose == GZ_SIGN_PURPOSE_CLOSE) continue;   /* RULE:H11_CREATION_ONLY_EXPOSED */
        if (x->has_scope && !same(x->scope, r->def.outer_digest, 32)) continue;
        if (same(e->exposures[i].funding.txid, r->def.funding_txid, 32) && e->exposures[i].funding.vout == r->def.funding_vout) continue;
        if (same(e->exposures[i].funding.txid, r->def.funding_txid, 32)) return 1;                  /* RULE:H11_SAME_TX_EXPOSED */
        if (x->archived) continue;                                                                  /* RULE:H11_ARCHIVED_EXPOSED */
        if (!may_go_live(st)) continue;
        if (!shares_input((const uint8_t (*)[36])x->fin, x->n_fin, r)) return 1;                    /* RULE:H11_EXPOSED */
    }
    return 0;
}

/* The archive mark of a round's exposure entry (gz_sign_archive_scope); 0 if it has no entry. */
static int archived_id(const gz_sign_t *e, const uint8_t id[32])
{
    for (size_t i = 0; i < e->n_exposures; i++)
        if (same(e->exposed[i].round_id, id, 32)) return e->exposed[i].archived;
    return 0;
}

/* safety-rule.md C7, "No attempt after an abandonment" (re-review B of #137, round 4, Blocker): 1 if an attempt
 * of lobby `scope` other than `skip`, in which this member released partial signatures, is Abandoned (its funding
 * or unfinished deadline passed, or its seat was stale after a restore from the words: gz_sign_drop_scope, reason
 * 12), held or with an exposure entry. Abandoned implies partial signatures out: an
 * attempt Aborted before them is never Abandoned. A Dead attempt has no entry (C4(d) drops it) and does not count;
 * an entry of no known lobby counts for every lobby (fail closed). One archived when its lobby was dropped under
 * the watch budget (gz_sign_archive_scope; #141, round 3) is kept, not consulted. One funded, not live has its
 * entry (C7) and does not count: it is ended for good, and nothing can revive it. */
static int lobby_abandoned(const gz_sign_t *e, const uint8_t scope[32], const gz_sign_round_t *skip)
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *o = &e->rounds[i];
        if (o == skip || o->state != GZ_SIGN_ROUND_ABANDONED || archived_id(e, o->id)) continue;   /* archived: not consulted */
        if (same(o->def.outer_digest, scope, 32)) return 1;                                  /* RULE:NO_ATTEMPT_AFTER_ABANDONED */
    }
    for (size_t i = 0; i < e->n_exposures; i++) {
        const gz_sign_exposed_t *x = &e->exposed[i];
        if (x->state != GZ_SIGN_ROUND_ABANDONED || x->archived || (skip && same(x->round_id, skip->id, 32))) continue;   /* held (Free): above */
        if (!x->has_scope || same(x->scope, scope, 32)) return 1;                            /* RULE:NO_ATTEMPT_AFTER_ABANDONED_EXPOSED */
    }
    return 0;
}

int gz_sign_lobby_abandoned(const gz_sign_t *e, const uint8_t scope[32])
{
    if (!e || !scope || e->cfg.host) return 0;
    return lobby_abandoned(e, scope, NULL);
}

/* The watch budget for a creation round r the member would sign (safety-rule.md C7): no attempt after an
 * abandonment of its lobby, and a place to follow its factory once acked (the may_take hook). */
static int budget_refuses(gz_sign_t *e, const gz_sign_round_t *r)
{
    if (lobby_abandoned(e, r->def.outer_digest, r)) return 1;
    return e->cfg.may_take && !e->cfg.may_take(e->cfg.hook_ctx, r);                         /* RULE:WATCH_BUDGET_PLACE */
}

/* Read a round_propose (the envelope `bytes`, whose view is `m`) into `r`:
 * the host's signature, the proposal's own consistency, the builder, the
 * engine's checks of what it built, and the identifier. `link` is where it
 * came from (member; NULL when replaying or for the host's own). This
 * party's keys under the scope are in the work area (take_keys; at a start
 * the contribution key saved with the round). Returns GZ_SIGN_WHY_NONE, or
 * why it is refused (r->built: the builder's reason; GZ_SIGN_WHY_IGNORE: the
 * builder said to ignore it). */
static uint8_t load_round(gz_sign_t *e, gz_sign_round_t *r, const gz_sign_msg_t *m, const uint8_t *bytes, size_t len,
                          const gz_link_t *link, int replay)
{
    gz_rmsg_propose_t *pr = &e->prop;
    gz_sign_def_t *d = &e->scratch_def;
    gz_sign_build_in_t in;
    uint8_t d32[32], id[32], why;
    uint64_t amount;
    const uint8_t *script;
    size_t slen;
    gz_rmsg_err_t err;
    memset(r, 0, sizeof *r);
    err = gz_rmsg_propose_decode(m->records, m->records_len, pr);
    if (err == GZ_RMSG_E_CAPACITY) return GZ_SIGN_WHY_CAPACITY;
    if (err != GZ_RMSG_OK) return GZ_SIGN_WHY_BAD_MESSAGE;
    /* The host's long-term key, participant 0's contribution key, signs it. */
    gz_rmsg_hash(m->kind, m->scope, m->records, pr->signed_len, d32);
    if (!verify33(e, pr->p.participants[0].contribution_key, d32, pr->sig)) return GZ_SIGN_WHY_BAD_HOST_SIG;   /* RULE:HOST_SIG */
    if (len > sizeof r->proposal || pr->p.funding_tx_len > GZ_SIGN_MAX_FUNDING_TX || pr->p.n_participants > GZ_SIGN_MAX_PARTICIPANTS)
        return GZ_SIGN_WHY_CAPACITY;
    /* A creation (purpose 1) or a cooperative close (purpose 4, spec/close.md 6.3); nothing else. */
    const int close = pr->p.purpose == GZ_SIGN_PURPOSE_CLOSE;
    if ((pr->p.purpose != GZ_SIGN_PURPOSE_CREATION && !close) || pr->p.funding_script_len != 34) return GZ_SIGN_WHY_INVALID_ROUND;
    /* A close carries none of the creation records (close.md 6.3, reason 9), and a member signs one only
     * through the embedding's checks again at signing (may_sign): without that hook, no close at all. */
    if (close && (pr->creation_records || (!e->cfg.host && !e->cfg.may_sign))) {                  /* RULE:CLOSE_PROFILE_ONLY RULE:CLOSE_NO_HOOK */
        r->built = 9;                                                                     /* close.md 6.3: reason 9 */
        return GZ_SIGN_WHY_BUILD;
    }
    /* Record 7, the attempt, is required (messages.md 7.2; there are no older hosts): outcomes and the
     * member's accepted record are keyed by (check, attempt) (composite-node.md 9.3, U2). */
    if (!pr->has_attempt || !pr->check_id) return GZ_SIGN_WHY_INVALID_ROUND;              /* RULE:ATTEMPT_REQUIRED */
    if (!close) {
    /* The funding transaction names the outpoint, amount and script (C1). */
    gz_sign_txid(pr->p.funding_tx, pr->p.funding_tx_len, d32);
    if (!same(d32, pr->p.funding_txid, 32) ||                                                      /* RULE:FUNDING_TX */
        !gz_sign_tx_find_output(pr->p.funding_tx, pr->p.funding_tx_len, pr->p.funding_vout, &amount, &script, &slen) ||
        amount != pr->p.funding_amount || slen != 34 || !same(script, pr->p.funding_script, 34)) return GZ_SIGN_WHY_INVALID_ROUND;
    {
        int k = gz_sign_tx_inputs(pr->p.funding_tx, pr->p.funding_tx_len, r->fin, GZ_SIGN_FUND_INPUTS_KEPT);
        if (k < 0) return GZ_SIGN_WHY_INVALID_ROUND;
        /* no more inputs than the funding engine follows: else the ack's factory could not be followed */
        if (gz_sign_tx_n_inputs(pr->p.funding_tx, pr->p.funding_tx_len) > GZ_SIGN_MAX_FUNDING_INPUTS) return GZ_SIGN_WHY_CAPACITY;   /* RULE:FUNDING_INPUTS_CAP */
        r->n_fin = (uint8_t)k;
    }
    }
    memset(d, 0, sizeof *d);
    memset(&in, 0, sizeof in);
    in.msg = pr; in.scope = m->scope; in.link = link; in.replay = replay;
    in.own_contribution_key = e->work_ckey;
    in.own_factory_key = e->keys_held == KEYS_BOTH ? e->work_fkey : NULL;
    in.exposures = e->exposures; in.n_exposures = e->n_exposures;
    in.unresolved = e->unresolved; in.n_unresolved = replay ? 0 : unresolved(e);
    if (close && !replay && !e->cfg.host) {
        /* close.md 6.5, CCL-12: every unresolved earlier attempt of this scope holding this member's partial
         * signature, for the builder's identical-output rule. One that has left memory cannot be compared:
         * refused (fail closed) until it is resolved. */
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
            const gz_sign_round_t *o = &e->rounds[i];
            if (o->def.purpose != GZ_SIGN_PURPOSE_CLOSE || !same(o->def.outer_digest, m->scope, 32) || !o->def.n_items) continue;
            if (o->state != GZ_SIGN_ROUND_UNFINISHED && o->state != GZ_SIGN_ROUND_COMPLETE &&
                !(o->state == GZ_SIGN_ROUND_ACTIVE && o->ever_partial)) continue;
            in.prior_tx[in.n_prior] = gz_sign_item_tx(&o->def, 0); in.prior_len[in.n_prior] = o->def.items[0].tx_len; in.n_prior++;   /* RULE:CLOSE_PRIOR_LIST */
        }
        for (size_t i = 0; i < e->n_exposures; i++) {
            const gz_sign_exposed_t *x = &e->exposed[i];
            uint8_t st = x->state;
            if (x->purpose != GZ_SIGN_PURPOSE_CLOSE || st == GZ_SIGN_ROUND_FREE) continue;   /* held: above */
            if ((st == GZ_SIGN_ROUND_UNFINISHED || st == GZ_SIGN_ROUND_COMPLETE || st == GZ_SIGN_ROUND_ACTIVE) &&
                same(e->exposures[i].funding.txid, pr->p.funding_txid, 32) && e->exposures[i].funding.vout == pr->p.funding_vout)
                return GZ_SIGN_WHY_BUSY;                                                    /* RULE:CLOSE_PRIOR_UNHELD */
        }
    }
    r->built = e->cfg.build(e->cfg.build_ctx, &in, d);
    if (r->built == GZ_SIGN_BUILD_IGNORE) return GZ_SIGN_WHY_IGNORE;
    if (r->built) return GZ_SIGN_WHY_BUILD;
    def_from_proposal(d, &pr->p);
    /* More items than the engine holds: refused (reason 9) before anything reads them (SIGNING-64.md 8.1, E-65). */
    if (d->n_items > GZ_SIGN_MAX_ITEMS) return GZ_SIGN_WHY_CAPACITY;                       /* RULE:BUILT_ITEMS_CAP */
    /* A close is one tier of one item that every participant signs, the host first (close.md 6.3). */
    if (close && (d->n_tiers != 1 || d->n_items != 1 || d->items[0].tier != 0 || d->items[0].n_signers != d->n_participants))
        return GZ_SIGN_WHY_INVALID_ROUND;                                                  /* RULE:CLOSE_ONE_ITEM */
    if (!same(d->outer_digest, m->scope, 32) || pr->p.n_tiers != d->n_tiers) return GZ_SIGN_WHY_INVALID_ROUND;
    for (int t = 0; t < d->n_tiers; t++) {
        uint32_t n = 0;
        for (int i = 0; i < d->n_items; i++) n += d->items[i].tier == t;
        if (pr->p.tier_sizes[t] != n) return GZ_SIGN_WHY_INVALID_ROUND;
    }
    /* A member takes a proposal only on the link it holds with participant 0, the host. */
    if (!replay && !e->cfg.host && (!link || !same(link->remote.key, d->participants[0].contribution_key, 33) ||
                                    !same(link->local.key, e->work_ckey, 33))) return GZ_SIGN_WHY_INVALID_ROUND;   /* RULE:PROPOSAL_LINK */
    r->def = *d;
    why = check_def(e, &r->def, r);
    if (why != GZ_SIGN_WHY_NONE) return why;
    gz_sign_round_id(&r->def, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, pr->host_random, id);
    if (!same(id, pr->round_id, 32)) return GZ_SIGN_WHY_ID_MISMATCH;
    if (!replay && !e->cfg.host && close) {   /* RULE:CLOSE_C10_GUARD */
        /* C10 with the close's exception (close.md 6.5, safety-rule.md C10): no round on the funding output an
         * unresolved round of ours touches, but earlier close attempts, which the builder held to the
         * identical-output rule (CCL-12) above. */
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
            const gz_sign_round_t *o = &e->rounds[i];
            if (o == r || o->def.purpose == GZ_SIGN_PURPOSE_CLOSE || !same(o->def.funding_txid, r->def.funding_txid, 32) ||
                o->def.funding_vout != r->def.funding_vout) continue;
            if (o->state == GZ_SIGN_ROUND_UNFINISHED || o->state == GZ_SIGN_ROUND_COMPLETE || o->state == GZ_SIGN_ROUND_ACTIVE)
                return GZ_SIGN_WHY_BUSY;                                                    /* RULE:CLOSE_C10 */
        }
        for (size_t i = 0; i < e->n_exposures; i++) {
            uint8_t st = e->exposed[i].state;
            if (e->exposed[i].purpose == GZ_SIGN_PURPOSE_CLOSE || st == GZ_SIGN_ROUND_FREE ||
                !same(e->exposures[i].funding.txid, r->def.funding_txid, 32) || e->exposures[i].funding.vout != r->def.funding_vout) continue;
            if (st == GZ_SIGN_ROUND_UNFINISHED || st == GZ_SIGN_ROUND_COMPLETE || st == GZ_SIGN_ROUND_ACTIVE)
                return GZ_SIGN_WHY_BUSY;                                                    /* RULE:CLOSE_C10_EXPOSED */
        }
        if (!exposure_room(e, r)) return GZ_SIGN_WHY_CAPACITY;
    }
    if (!replay && !e->cfg.host && !close) {
        /* C10: no second round on an output an unresolved round of ours touches. */
        size_t nu = unresolved(e);
        for (size_t i = 0; i < nu; i++)
            if (same(e->unresolved[i].txid, r->def.funding_txid, 32) && e->unresolved[i].vout == r->def.funding_vout)
                return GZ_SIGN_WHY_BUSY;                                                    /* RULE:C10_UNRESOLVED */
        /* C7: on an outpoint with an exposure record, only the same tree, and none once it is funded, not live. */
        if (closed_outpoint(e, r)) return GZ_SIGN_WHY_OTHER_TREE;                            /* RULE:C7_AT_PROPOSAL */
        /* C7 for the rounds still in their nonce step (audit e2e, H1): a round of ours on this outpoint
         * with another tree, which this proposal does not supersede, refuses it. Otherwise a host could
         * hold two proposals of one attempt, with end heights a block apart, in flight at once, and
         * collect partial signatures for both trees: C7 is "one tree per funding output, ever"
         * (safety-rule.md C7), and the member's lobby accepts one attempt, so neither ends the other. */
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
            const gz_sign_round_t *o = &e->rounds[i];
            if (o == r || o->state != GZ_SIGN_ROUND_ACTIVE || o->def.purpose == GZ_SIGN_PURPOSE_CLOSE ||
                !same(o->def.funding_txid, r->def.funding_txid, 32) ||
                o->def.funding_vout != r->def.funding_vout || same(o->def.tree_digest, r->def.tree_digest, 32)) continue;
            if (same(o->check_id, pr->check_id, 32) && same(o->def.outer_digest, r->def.outer_digest, 32) &&
                o->attempt < pr->attempt && !o->ever_partial) continue;               /* superseded below */
            return GZ_SIGN_WHY_OTHER_TREE;                                                           /* RULE:C7_NONCE_STEP */
        }
        if (pr->p.purpose == 1 && h11_refuses(e, r)) return GZ_SIGN_WHY_H11;                     /* creation only (A, L-new) */
        if (pr->p.purpose == 1 && budget_refuses(e, r)) return GZ_SIGN_WHY_WATCH_BUDGET;        /* RULE:WATCH_BUDGET_AT_PROPOSAL */
        if (!exposure_room(e, r)) return GZ_SIGN_WHY_CAPACITY;                                      /* RULE:EXPOSURE_ROOM */
    }
    memcpy(r->id, id, 32);
    r->attempt = pr->attempt;
    memcpy(r->check_id, pr->check_id, 32);
    r->seq = ++e->next_seq;
    r->nonce_ticks = nonce_deadline(e, pr->p.nonces_due_ms);
    r->proposal_len = (uint32_t)len;
    memcpy(r->proposal, bytes, len);
    r->state = GZ_SIGN_ROUND_ACTIVE;
    return GZ_SIGN_WHY_NONE;
}

/* ---- nonces ---- */

static int make_nonce(gz_sign_t *e, gz_sign_round_t *r, int i)
{
    const gz_sign_item_t *it = &r->def.items[i];
    int s = pos_of(it, r->me);
    uint8_t *rnd = e->work_rnd, *sid = e->work_sid, *pre = e->work_pre, extra[32], d[32];
    secp256k1_musig_pubnonce pub;
    wr_t w = {pre, 0, sizeof e->work_pre};
    uint64_t counter;
    int ok;
    if (s < 0 || r->secnonce_serial[i] || slot_has(r, i, s, GZ_SIGN_SLOT_NONCE)) return 0;   /* RULE:S2_ONE_NONCE */
    if (e->keys_held != KEYS_BOTH) return 0;               /* the caller took this party's keys for the round */
    if (e->keys_port) {
        /* The signer makes the nonce and its attestation; the engine checks both before they count. */
        uint8_t *own = r->nonce[SLOT(r, i, s)], *att = r->nonce_sig[SLOT(r, i, s)];
        const uint8_t *ck = r->def.participants[r->me].contribution_key;
        /* A round rebuilt at a start has no signer round: opened again (the signer checks it again in
         * full) for the nonces of a tier this party has not begun, the only ones the engine asks for. */
        if (!port_open(e, r) || !r->sg_handle || i > 0xffff ||                      /* RULE:PORT_REOPEN_FOR_NONCE */
            e->cfg.signer.nonce(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, own, att) != 1) {   /* RULE:PORT_NONCE */
            memset(own, 0, 66); memset(att, 0, 64);
            e->port_refused = 1;
            return 0;
        }
        gz_rmsg_nonce_hash(r->id, it->tier, (uint32_t)i, own, d);
        if (!secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pub, own) || !verify33(e, ck, d, att)) {  /* RULE:PORT_NONCE_CHECKED */
            memset(own, 0, 66); memset(att, 0, 64);
            e->port_refused = 1;
            return 0;
        }
        slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
        r->secnonce_serial[i] = ++e->next_serial;          /* the signer holds the secret nonce: a mark only */
        e->counters[GZ_SIGN_COUNT_NONCES_MADE]++;
        return 1;
    }
    e->ports.random.fill(e->ports.random.ctx, GZ_RANDOM_SECRET, rnd, sizeof e->work_rnd);
    counter = e->session_counter++;
    put(&w, rnd, 32); put64(&w, e->incarnation); put64(&w, counter);   /* RULE:INCARNATION_MIX */
    tagged("gazpacho/session-id", pre, w.n, NULL, 0, sid);
    w.n = 0;
    put(&w, r->id, 32); put8(&w, it->tier); put32(&w, (uint32_t)i);
    tagged("gazpacho/nonce-extra", pre, w.n, NULL, 0, extra);
    /* Each result is declassified before anything branches on it: an `&&`
     * between the two calls is a branch on the first one's secret-dependent
     * result, which only an optimised build folds away (the Debug ctime job). */
    ok = secp256k1_keypair_sec(e->cfg.ctx, e->work_sk, &e->work_fkp);
    GZ_SIGN_DECLASSIFY(&ok, sizeof ok);                    /* success depends only on the key's validity */
    if (ok) {
        ok = secp256k1_musig_nonce_gen(e->cfg.ctx, &r->secnonce[i], &pub, sid, e->work_sk, &e->work_fpk,
                                       r->digest[i], &r->cache[i], extra);
        GZ_SIGN_DECLASSIFY(&ok, sizeof ok);                /* likewise */
    }
    ok = ok && secp256k1_musig_pubnonce_serialize(e->cfg.ctx, r->nonce[SLOT(r, i, s)], &pub);
    wipe(rnd, sizeof e->work_rnd); wipe(sid, sizeof e->work_sid); wipe(pre, sizeof e->work_pre);   /* RULE:WIPE_NONCE_INPUTS */
    wipe(e->work_sk, sizeof e->work_sk);
    if (!ok) { wipe(&r->secnonce[i], sizeof r->secnonce[i]); return 0; }
    gz_rmsg_nonce_hash(r->id, it->tier, (uint32_t)i, r->nonce[SLOT(r, i, s)], d);   /* RULE:NONCE_SIG_COVERS_ITEM */
    sign_digest(e, d, r->nonce_sig[SLOT(r, i, s)], 0, e->cfg.host ? NULL : r->def.participants[r->me].contribution_key);
    slot_add(r, i, s, GZ_SIGN_SLOT_NONCE);
    r->secnonce_serial[i] = ++e->next_serial;
    e->counters[GZ_SIGN_COUNT_NONCES_MADE]++;
    return 1;
}

/* Parse every nonce of item i and combine them into its session. */
static int make_session(gz_sign_t *e, gz_sign_round_t *r, int i)
{
    const gz_sign_item_t *it = &r->def.items[i];
    secp256k1_musig_pubnonce pn[GZ_SIGN_MAX_SIGNERS];
    const secp256k1_musig_pubnonce *ptrs[GZ_SIGN_MAX_SIGNERS];
    secp256k1_musig_aggnonce agg;
    if (!slots_full(r, i, GZ_SIGN_SLOT_NONCE)) return 0;                   /* RULE:NO_UNSET_SLOT */
    for (int s = 0; s < it->n_signers; s++) {
        if (!secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pn[s], r->nonce[SLOT(r, i, s)])) return 0;
        ptrs[s] = &pn[s];
    }
    if (!secp256k1_musig_nonce_agg(e->cfg.ctx, &agg, ptrs, it->n_signers) ||
        !secp256k1_musig_nonce_process(e->cfg.ctx, &r->session[i], &agg, r->digest[i], &r->cache[i], NULL)) return 0;
    return 1;
}

static void set_digest(const gz_sign_round_t *r, int i, uint8_t out[32])
{
    gz_rmsg_nonceset_hash((const uint8_t (*)[66])r->nonce[SLOT(r, i, 0)], r->def.items[i].n_signers, out);
}

static int sign_item(gz_sign_t *e, gz_sign_round_t *r, int i, uint8_t out32[32])
{
    /* spec/safety-rule.md 3b.1: what this partial signature can be on. With the key hook's keys: the cooperative
     * close, AX-21, which the host holds (its member checks, C40, admit the family before may_sign lets it here);
     * in a node without a round signer (tests, the simulator), a creation round's items as the signer's are */
    GZ_AX_LABEL(HELD_CLOSE);
    GZ_AX_LABEL(TREE);
    GZ_AX_LABEL(PAYOUT);
    GZ_AX_LABEL(DISTRIBUTION);
    secp256k1_musig_partial_sig ps;
    secp256k1_pubkey fpk;                    /* function scope, not an inner block (isolation, as gz_sign_begin) */
    secp256k1_musig_pubnonce pn;
    int s = pos_of(&r->def.items[i], r->me), ok;
    if (s < 0 || !r->secnonce_serial[i] || slot_has(r, i, s, GZ_SIGN_SLOT_PSIG)) return 0;     /* RULE:S2_ONE_PARTIAL RULE:S2_PARTIAL_NEEDS_SECRET */
    if (e->keys_port) {
        /* The signer's partial, then checked as every other signer's is (6.6) before it counts. */
        /* Nonces that do not combine are the host's fault (reason 5); a refusal after that is the signer's. */
        int combined = e->keys_held == KEYS_BOTH && r->sg_handle && i <= 0xffff && make_session(e, r, i);
        ok = combined &&
             e->cfg.signer.partial(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, (const uint8_t (*)[66])r->nonce[SLOT(r, i, 0)],
                                   r->def.items[i].n_signers, out32) == 1 &&                     /* RULE:PORT_PARTIAL */
             secp256k1_ec_pubkey_parse(e->cfg.ctx, &fpk, r->def.participants[r->me].factory_key, 33) &&
             secp256k1_musig_partial_sig_parse(e->cfg.ctx, &ps, out32) &&
             secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pn, r->nonce[SLOT(r, i, s)]) &&
             secp256k1_musig_partial_sig_verify(e->cfg.ctx, &ps, &pn, &fpk, &r->cache[i], &r->session[i]);   /* RULE:PORT_PARTIAL_CHECKED */
        if (!ok) { memset(out32, 0, 32); e->port_refused = (uint8_t)(combined != 0); }
    } else {
        ok = e->keys_held == KEYS_BOTH && make_session(e, r, i) &&
             secp256k1_musig_partial_sign(e->cfg.ctx, &ps, &r->secnonce[i], &e->work_fkp, &r->cache[i], &r->session[i]) &&
             secp256k1_musig_partial_sig_serialize(e->cfg.ctx, out32, &ps);
    }
    wipe(&r->secnonce[i], sizeof r->secnonce[i]);                       /* RULE:WIPE_AFTER_SIGN */
    r->secnonce_serial[i] = 0;
    if (!ok) return 0;
    if (e->keys_port) r->sg_partial = 1;              /* C6: the signer round open now made it; RULE:PORT_PARTIAL_MADE */
    memcpy(r->psig[SLOT(r, i, s)], out32, 32);
    slot_add(r, i, s, GZ_SIGN_SLOT_PSIG);
    e->counters[GZ_SIGN_COUNT_PARTIALS_MADE]++;
    return 1;
}

/* held_digest (7.8) over participant j's items, in index order. */
static void held_digest(const gz_sign_round_t *r, uint8_t j, uint8_t out[32])
{
    gz_sign_sha256_t s;
    uint8_t b[4];
    gz_sign_tagged_init(&s, "gazpacho/held");
    for (int i = 0; i < r->def.n_items; i++) {
        if (pos_of(&r->def.items[i], j) < 0) continue;
        wr32(b, (uint32_t)i);
        gz_sign_sha256_write(&s, b, 4);
        gz_sign_sha256_write(&s, r->final_sig[i], 64);
    }
    gz_sign_sha256_done(&s, out);
}

/* ---- building messages ---- */

/* round_abort (7.9). Whole round unless `tier` >= 0 and the round has more
 * than one tier: then the tier and this party's items of it (odd records 9
 * and 11, which Slice 1's one-tier rounds never send). */
static size_t build_abort(gz_sign_t *e, const gz_sign_round_t *r, const uint8_t id[32], const uint8_t scope[32], uint16_t reason,
                          int tier, int deterministic, uint8_t purpose, uint8_t *buf, size_t cap)
{
    msg_t m;
    uint8_t b[2] = {(uint8_t)(reason >> 8), (uint8_t)reason}, t8 = (uint8_t)tier, *q;
    uint16_t n;
    msg_begin(&m, buf, cap, GZ_SIGN_MSG_ABORT, scope);
    m.purpose = purpose;                                                           /* RULE:ROUTE_ABORT */
    if (r && !e->cfg.host) m.ckey = r->def.participants[r->me].contribution_key;   /* a member's: the round's own key */
    gz_rmsg_put(&m.w, 2, id, 32);
    gz_rmsg_put(&m.w, 4, b, 2);
    if (r && tier >= 0 && tier < r->def.n_tiers && r->def.n_tiers > 1) {
        n = count_items(r, r->me, tier);
        gz_rmsg_put(&m.w, 9, &t8, 1);
        if (n && (q = gz_rmsg_reserve(&m.w, 11, 4u * n)) != NULL)
            for (int i = 0; i < r->def.n_items; i++)
                if (r->def.items[i].tier == tier && pos_of(&r->def.items[i], r->me) >= 0) { wr32(q, (uint32_t)i); q += 4; }   /* RULE:PER_ITEM_ANSWER */
    }
    return msg_end_signed(e, &m, deterministic);
}

/* round_all_nonces (7.4) for participant j: its items of the tier. */
static size_t build_all_nonces(const gz_sign_round_t *r, uint8_t tier, uint8_t j, uint8_t *buf, size_t cap)
{
    msg_t m;
    size_t len = 0;
    uint8_t *q;
    for (int i = 0; i < r->def.n_items; i++)
        if (r->def.items[i].tier == tier && pos_of(&r->def.items[i], j) >= 0) len += 6 + 130u * r->def.items[i].n_signers;
    msg_begin(&m, buf, cap, GZ_SIGN_MSG_ALL_NONCES, r->def.outer_digest);
    gz_rmsg_put(&m.w, 2, r->id, 32);
    gz_rmsg_put(&m.w, 4, &tier, 1);
    if (!len || !(q = gz_rmsg_reserve(&m.w, 6, len))) return 0;
    for (int i = 0; i < r->def.n_items; i++) {
        const gz_sign_item_t *it = &r->def.items[i];
        if (it->tier != tier || pos_of(it, j) < 0) continue;
        wr32(q, (uint32_t)i); q[4] = 0; q[5] = it->n_signers; q += 6;
        for (int s = 0; s < it->n_signers; s++) { memcpy(q, r->nonce[SLOT(r, i, s)], 66); memcpy(q + 66, r->nonce_sig[SLOT(r, i, s)], 64); q += 130; }
    }
    return msg_end(&m);
}

/* round_tier_result (7.6) for participant j: the finals of its items in the
 * tier, signed deterministically, so the host rebuilds the same bytes. */
static size_t build_result(gz_sign_t *e, const gz_sign_round_t *r, uint8_t tier, uint8_t j, uint8_t *buf, size_t cap)
{
    msg_t m;
    uint16_t n = count_items(r, j, tier);
    uint8_t *q;
    msg_begin(&m, buf, cap, GZ_SIGN_MSG_RESULT, r->def.outer_digest);
    m.purpose = r->def.purpose;
    gz_rmsg_put(&m.w, 2, r->id, 32);
    gz_rmsg_put(&m.w, 4, &tier, 1);
    if (!n || !(q = gz_rmsg_reserve(&m.w, 6, 68u * n))) return 0;
    for (int i = 0; i < r->def.n_items; i++)
        if (r->def.items[i].tier == tier && pos_of(&r->def.items[i], j) >= 0) { wr32(q, (uint32_t)i); memcpy(q + 4, r->final_sig[i], 64); q += 68; }
    return msg_end_signed(e, &m, 1);
}

static size_t build_status(const gz_sign_round_t *r, uint8_t *buf, size_t cap)
{
    msg_t m;
    msg_begin(&m, buf, cap, GZ_SIGN_MSG_STATUS, r->def.outer_digest);
    gz_rmsg_put(&m.w, 2, r->id, 32);
    return msg_end(&m);
}


/* Send to participant j of round r (the host), or to the host (a member), on the round's own link. */
static void send_to(emit_t *em, const gz_sign_round_t *r, uint8_t j, const uint8_t *bytes, size_t len)
{
    gz_link_t l;
    link_to(r, j, &l);
    emit_send(em, &l, bytes, len);
}
static void send_host(emit_t *em, const gz_sign_round_t *r, const uint8_t *bytes, size_t len) { send_to(em, r, 0, bytes, len); }
static void send_host_r(emit_t *em, const gz_sign_round_t *r, const uint8_t *bytes, size_t len, uint16_t rule)
{
    gz_link_t l;
    link_to(r, 0, &l);
    emit_send_r(em, &l, bytes, len, rule);
}

/* DG-2 (diag-explain.md 5.2, 5.4): the member's decision point for round r,
 * and its refusals. A refusal names the registry row of its why; the reason
 * sent is computed apart from the record, whatever the diagnostic mode. */
static void x_visit(emit_t *em, const uint8_t scope[32])
{
    gz_x_visit(em->out, gz_rule_area(GZ_RULE_SIGNING_INVALID_ROUND), GZ_X_SCOPE_FACTORY, scope, 0);
}
static void x_refused(emit_t *em, uint8_t why, const uint8_t scope[32])
{
    uint16_t rule = why == GZ_SIGN_WHY_IGNORE ? 0 : gz_rule_of_why(why);
    if (rule) {
        (void)gz_x_refused_by(em->out, rule, scope, 0);
        return;
    }
    gz_x_signing_ignore(em->out, scope, 0);
}

/* A gate's checks considered in this step, one bit per number of the
 * registry's safety range (sized from the registry, so any number of rows
 * fits: register row 474); the gate's `ran` counts those it registers. */
typedef struct { uint8_t b[GZ_RULES_SAFETY_BYTES]; } gate_ran_t;
static void gate_ran(gate_ran_t *g, uint16_t rule)
{
    if (rule < GZ_RULES_SAFETY_FIRST || rule > GZ_RULES_SAFETY_LAST) return;
    rule = (uint16_t)(rule - GZ_RULES_SAFETY_FIRST);
    g->b[rule / 8] = (uint8_t)(g->b[rule / 8] | (1u << (rule % 8)));
}
#define GATE_RAN(g, rule) gate_ran(&(g), (rule))
static uint64_t gate_count(const gate_ran_t *g, uint16_t gate)
{
    uint64_t n = 0;
    for (unsigned r = 0; r <= GZ_RULES_SAFETY_LAST - GZ_RULES_SAFETY_FIRST; r++)
        if ((g->b[r / 8] >> (r % 8)) & 1u && gz_rule_gate_has(gate, 0, (uint16_t)(GZ_RULES_SAFETY_FIRST + r))) n++;
    return n;
}

/* This party's keys for an operation on round r: the contribution key, and the factory key if `factory`
 * (for the round's frozen terms digest). 1 if they are held (taken here, or already held by the caller:
 * *took says which, for put_keys). */
static int hold_keys(gz_sign_t *e, const gz_sign_round_t *r, int factory, int *took)
{
    *took = 0;
    if (e->keys_held == KEYS_BOTH || (!factory && e->keys_held == KEYS_CONTRIBUTION)) return 1;
    if (!take_keys(e, r->def.outer_digest, r->def.terms_digest, factory, r->def.purpose)) return 0;
    /* The keys under the scope must still be the round's own: a hook that now gives others is no key. */
    if (!same(e->work_ckey, r->def.participants[r->me].contribution_key, 33) ||                     /* RULE:KEYS_SAME_CONTRIBUTION */
        (factory && !same(e->work_fkey, r->def.participants[r->me].factory_key, 33))) { drop_keys(e); return 0; }   /* RULE:KEYS_STILL_ROUNDS RULE:KEYS_SAME_FACTORY */
    *took = 1;
    return 1;
}
static void put_keys(gz_sign_t *e, int took) { if (took) drop_keys(e); }

/* ---- outcomes (both roles: the lobby's) ---- */

static void report(gz_sign_t *e, gz_sign_outcome_kind_t kind, gz_sign_round_t *r, int released, emit_t *em);
static int commit0_ok(gz_sign_t *e, const gz_sign_round_t *r, gz_pset_t *missing);
static void member_refuse_ack(gz_sign_t *e, gz_sign_round_t *r, uint8_t why, emit_t *em);
static void report_of(gz_sign_t *e, gz_sign_outcome_kind_t kind, const uint8_t scope[32], const uint8_t check[32],
                      uint16_t attempt, const gz_sign_round_t *r, int released, emit_t *em);
static void member_fail(gz_sign_t *e, gz_sign_round_t *r, uint8_t why, emit_t *em);

/* ---- the member ---- */

/* From tier t on, every tier with nothing of mine is done for me: no
 * contribution and nothing to hold (a result names only the recipient's
 * items, 7.6). Returns the first tier with items of mine, or the last. */
static uint8_t skip_empty_tiers(gz_sign_round_t *r, uint8_t t)
{
    while (t < r->def.n_tiers && !count_items(r, r->me, t)) {
        r->tier_state[t] = GZ_SIGN_TIER_DONE;
        if (t + 1 == r->def.n_tiers) return t;
        t++;
    }
    return t;
}

/* Nonces for tier t: generate, save (S1), then send. */
/* round_started for tier t (S1): the identifier, funding outpoint, purpose,
 * attempt, tier, the items this party sends nonces for, and its own key; in
 * `w` over `buf`. */
static void started_record(const gz_sign_t *e, const gz_sign_round_t *r, uint8_t t, gz_rmsg_wr_t *w, uint8_t *buf, size_t cap)
{
    uint16_t n = count_items(r, r->me, t);
    uint8_t *q;
    gz_rmsg_wr_init(w, buf, cap);
    gz_rmsg_put(w, 2, r->id, 32);
    f_outpoint(w, 4, r->def.funding_txid, r->def.funding_vout);
    f8(w, 6, r->def.purpose);
    f16(w, 8, r->attempt);
    f8(w, 10, t);
    if ((q = gz_rmsg_reserve(w, 12, 4u * n)) != NULL)
        for (int i = 0; i < r->def.n_items; i++)
            if (r->def.items[i].tier == t && pos_of(&r->def.items[i], r->me) >= 0) { wr32(q, (uint32_t)i); q += 4; }
    (void)e;
    gz_rmsg_put(w, 14, r->def.participants[r->me].contribution_key, 33);
}

/* The batch before a party's nonces of tier t leave (S1): round_started,
 * the proposal with the first one, and the node's guard (journal.md 8.3). */
static void save_started(gz_sign_t *e, gz_sign_round_t *r, uint8_t t, emit_t *em)
{
    gz_rmsg_wr_t ws, wp;
    gz_record_t recs[3];
    size_t n = 0;
    started_record(e, r, t, &ws, e->work_rec2, sizeof e->work_rec2);
    if (!r->proposal_saved) {
        gz_rmsg_wr_init(&wp, e->work_records, sizeof e->work_records);
        gz_rmsg_put(&wp, 2, r->id, 32);
        gz_rmsg_put(&wp, 4, r->proposal, r->proposal_len);
        if (!rec_of(em, &recs[n++], GZ_SIGN_REC_ROUND_PROPOSAL, &wp)) return;
        r->proposal_saved = 1;
    }
    if (!rec_of(em, &recs[n++], GZ_SIGN_REC_ROUND_STARTED, &ws)) return;
    if (e->cfg.guard && e->cfg.guard(e->cfg.hook_ctx, &recs[n])) n++;
    emit_batch(em, recs, n);                                                  /* RULE:S1_SAVE_FIRST */
}

/* Nonces for tier t: generate, save (S1), then send. */
static void member_begin_tier(gz_sign_t *e, gz_sign_round_t *r, uint8_t t, emit_t *em)
{
    msg_t m;
    uint16_t n;
    uint8_t *q;
    size_t len;
    int took;
    t = skip_empty_tiers(r, t);
    n = count_items(r, r->me, t);
    r->ticks = 0; r->nonces_len = 0;
    if (n == 0) { r->tier = t; return; }   /* the last tier had nothing of mine: wait for round_complete */
    gate_ran_t gate = {{0}};
    x_visit(em, r->def.outer_digest);
    if (r->state == GZ_SIGN_ROUND_ACTIVE) GATE_RAN(gate, GZ_RULE_SAFETY_GN_ROUND_ACCEPTED);
    GATE_RAN(gate, GZ_RULE_SAFETY_GN_KEY_HELD);
    /* No factory key under the scope now (the person's gate closed with the scoped secret): this party
     * cannot take part, and says so (reason 12); a key that the hook gives is never an error. */
    if (!hold_keys(e, r, 1, &took)) { r->tier = t; r->tier_state[t] = GZ_SIGN_TIER_NONCES; member_fail(e, r, GZ_SIGN_WHY_NOT_MY_KEY, em); return; }
    msg_begin(&m, r->nonces_msg, sizeof r->nonces_msg, GZ_SIGN_MSG_NONCES, r->def.outer_digest);
    m.purpose = r->def.purpose;
    gz_rmsg_put(&m.w, 2, r->id, 32);
    gz_rmsg_put(&m.w, 4, &t, 1);
    q = gz_rmsg_reserve(&m.w, 6, 134u * n);
    for (int i = 0; q && i < r->def.n_items; i++) {
        int s = pos_of(&r->def.items[i], r->me);
        if (r->def.items[i].tier != t || s < 0) continue;
        e->port_refused = 0;
        if (!make_nonce(e, r, i) || e->no_key) {
            /* The signer refused (its own checks, or a nonce the engine could not check): this party
             * refuses the round (reason 1), and no nonce of it leaves. Anything else is a fault. */
            put_keys(e, took);
            if (e->port_refused) { r->tier = t; r->tier_state[t] = GZ_SIGN_TIER_NONCES; member_fail(e, r, GZ_SIGN_WHY_SIGNER, em); return; }   /* RULE:PORT_NONCE_REFUSED */
            em->st = GZ_ERR_ARGUMENT; return;
        }
        wr32(q, (uint32_t)i); memcpy(q + 4, r->nonce[SLOT(r, i, s)], 66); memcpy(q + 70, r->nonce_sig[SLOT(r, i, s)], 64); q += 134;
    }
    put_keys(e, took);
    len = msg_end(&m);
    if (!len) { em->st = GZ_ERR_NO_SPACE; return; }
    r->tier = t; r->tier_state[t] = GZ_SIGN_TIER_NONCES; r->ticks = 0;
    r->nonces_len = (uint32_t)len;
    save_started(e, r, t, em);
    gz_x_safety_gate_nonce(em->out, r->def.outer_digest, 0, gate_count(&gate, GZ_RULE_SAFETY_GATE_NONCE));
    send_host_r(em, r, r->nonces_msg, len, GZ_RULE_SIGNING_RELEASE_NONCES);
}

/* round_ended: the outcome, its reason, and what goes with it. */
static void save_ended_of(gz_sign_t *e, const uint8_t id[32], const gz_pset_t *blamed, uint8_t why, const uint8_t *tail, uint32_t tail_len,
                          uint8_t outcome, uint16_t reason, emit_t *em)
{
    gz_rmsg_wr_t w;
    gz_record_t rec;
    uint8_t set[GZ_PSET_BYTES];
    gz_rmsg_wr_init(&w, e->work_rec2, sizeof e->work_rec2);
    gz_rmsg_put(&w, 2, id, 32);
    f8(&w, 4, outcome);
    f16(&w, 6, reason);
    if (e->cfg.host) gz_rmsg_put(&w, 8, set, gz_pset_put(blamed, set));   /* the pre-2b u32 below 32, else 32 bytes */
    f8(&w, 10, why);
    if (outcome == GZ_SIGN_END_ABORTED && tail_len) gz_rmsg_put(&w, 12, tail, tail_len);
    if (rec_of(em, &rec, GZ_SIGN_REC_ROUND_ENDED, &w)) emit_batch(em, &rec, 1);
}

static void save_ended(gz_sign_t *e, const gz_sign_round_t *r, uint8_t outcome, uint16_t reason, emit_t *em)
{
    save_ended_of(e, r->id, &r->blamed, r->why, r->tail_msg, r->tail_len, outcome, reason, em);
}

/* Something went wrong for a member's round: Aborted only while no partial
 * signature was ever sent, otherwise Unfinished. The lobby hears of it
 * (Retry, 9.3) right after the save and before the abort leaves; a round
 * superseded by a newer attempt of its own check is not reported (the newer
 * one is the lobby's). */
static void member_fail(gz_sign_t *e, gz_sign_round_t *r, uint8_t why, emit_t *em)
{
    size_t n;
    uint16_t reason = gz_sign_reason(why, r->built);
    x_visit(em, r->def.outer_digest);
    x_refused(em, why, r->def.outer_digest);
    wipe_failed(e, r);                   /* with partials out, the signer round stays for an ack after all */
    r->nonces_len = 0;
    r->why = why;
    e->counters[GZ_SIGN_COUNT_REJECTED]++;
    if (r->state != GZ_SIGN_ROUND_ACTIVE) return;
    if (!r->ever_partial) {                                              /* RULE:ABORT_ONLY_BEFORE_PARTIAL */
        r->state = GZ_SIGN_ROUND_ABORTED;
        e->no_key = 0;
        r->tail_len = (uint32_t)build_abort(e, r, r->id, r->def.outer_digest, reason, -1, 0, r->def.purpose, r->tail_msg, sizeof r->tail_msg);
        save_ended(e, r, GZ_SIGN_END_ABORTED, reason, em);
        if (why != GZ_SIGN_WHY_SUPERSEDED) report(e, GZ_SIGN_OUTCOME_RETRY, r, 0, em);   /* RULE:MEMBER_REPORTS */
        send_host(em, r, r->tail_msg, r->tail_len);
    } else {
        r->state = GZ_SIGN_ROUND_UNFINISHED;
        if (why != GZ_SIGN_WHY_SUPERSEDED) report(e, GZ_SIGN_OUTCOME_RETRY, r, 1, em);
        if (r->tier_state[r->tier] == GZ_SIGN_TIER_NONCES) {
            e->no_key = 0;
            n = build_abort(e, r, r->id, r->def.outer_digest, reason, r->tier, 0, r->def.purpose, e->scratch, sizeof e->scratch);
            send_host(em, r, e->scratch, n);
        }
    }
}

/* An abort for a round this party holds no round for, back on the link the proposal came on. */
static void send_abort_for(gz_sign_t *e, const uint8_t id[32], const uint8_t scope[32], uint16_t reason, uint8_t purpose,
                           const gz_link_t *link, emit_t *em)
{
    size_t n;
    e->no_key = 0;
    n = build_abort(e, NULL, id, scope, reason, -1, 0, purpose, e->scratch, sizeof e->scratch);
    emit_send(em, link, e->scratch, n);
}

/* What a member answers when a round it already knows is proposed again
 * (messages.md 7.2's table, keyed on the identifier: S6). */
static void member_answer_known(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    size_t n;
    e->counters[GZ_SIGN_COUNT_DUPLICATES]++;
    if (r->state == GZ_SIGN_ROUND_ABORTED || r->state == GZ_SIGN_ROUND_COMPLETE) {
        if (r->tail_len) send_host_r(em, r, r->tail_msg, r->tail_len, GZ_RULE_SIGNING_RESEND_SAVED);
    } else if (r->tier_state[r->tier] == GZ_SIGN_TIER_NONCES) {
        if (r->nonces_len && r->state == GZ_SIGN_ROUND_ACTIVE)
            send_host_r(em, r, r->nonces_msg, r->nonces_len, GZ_RULE_SIGNING_RESEND_SAVED);   /* RULE:S3_RESEND_SAVED */
        else {
            e->no_key = 0;
            n = build_abort(e, r, r->id, r->def.outer_digest, 3, r->tier, 0, r->def.purpose, e->scratch, sizeof e->scratch);
            send_host(em, r, e->scratch, n);
        }
    } else if (r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED && r->partials_len[r->tier]) {
        send_host_r(em, r, r->partials_msg[r->tier], r->partials_len[r->tier], GZ_RULE_SIGNING_RESEND_SAVED);
    }
}

/* 1 if round o is an older attempt of round r's check, in r's lobby: what a newer proposal supersedes
 * (P4.3 item 2; one Active round per scope, H8). Rounds of other checks or other lobbies run on. */
static int older_attempt(const gz_sign_round_t *o, const gz_sign_round_t *r)
{
    return o != r && same(o->check_id, r->check_id, 32) && same(o->def.outer_digest, r->def.outer_digest, 32) &&
           o->attempt < r->attempt;                                                       /* RULE:SUPERSEDE_OWN_CHECK */
}

static void member_propose(gz_sign_t *e, const gz_link_t *link, const gz_sign_msg_t *m, const uint8_t *bytes, size_t len, emit_t *em)
{
    gz_sign_round_t *r = find(e, m->round_id);
    uint8_t why, d[32], purpose;
    uint16_t reason;
    int dec;
    if (r) {                                                             /* RULE:S2_KNOWN_ROUND */
        if (!is_link_of(r, 0, link) || gz_rmsg_propose_decode(m->records, m->records_len, &e->prop) != GZ_RMSG_OK) return;
        gz_rmsg_hash(m->kind, m->scope, m->records, e->prop.signed_len, d);
        if (!verify33(e, r->def.participants[0].contribution_key, d, e->prop.sig)) { e->counters[GZ_SIGN_COUNT_REJECTED]++; return; }
        /* S6: the saved proposal, whatever these bytes say; other bytes under
         * a valid host signature are evidence of the host signing two. */
        if (len != r->proposal_len || !same(bytes, r->proposal, len)) {
            if (!r->evidence) e->counters[GZ_SIGN_COUNT_EVIDENCE]++;
            r->evidence = 1;
        }
        member_answer_known(e, r, em);
        return;
    }
    x_visit(em, m->scope);
    /* The proposal's purpose, which decides how this party signs for it (via_port): a creation's when it
     * does not decode (load_round refuses it below). */
    dec = gz_rmsg_propose_decode(m->records, m->records_len, &e->prop) == GZ_RMSG_OK;
    purpose = dec ? e->prop.p.purpose : GZ_SIGN_PURPOSE_CREATION;                    /* RULE:ROUTE_PROPOSAL */
    if (is_known(e, m->round_id)) {                                       /* the reason is the row's: 3 */
        send_abort_for(e, m->round_id, m->scope, gz_x_signing_restarted(em->out, m->scope, 0), purpose, link, em);
        return;
    }
    /* This party's keys under the scope, for the proposal's frozen terms. None (no lobby for the scope,
     * or, with AT_JOIN, no scoped secret for these terms): the proposal is ignored, unanswered. */
    if (dec && !take_keys(e, m->scope, e->prop.p.terms_digest, 1, purpose)) {     /* RULE:KEYS_FOR_PROPOSAL */
        e->counters[GZ_SIGN_COUNT_IGNORED]++;
        return;
    }
    why = load_round(e, &e->pending, m, bytes, len, link, 0);   /* a proposal that does not decode is refused there */
    if (why != GZ_SIGN_WHY_NONE) {                       /* refused before it can push any round out of memory */
        reason = gz_sign_reason(why, e->pending.built);
        x_refused(em, why, m->scope);
        memset(&e->pending, 0, sizeof e->pending);
        /* A check the lobby did not accept: ignored, with no signed answer for a hostile host (13, A8). */
        if (why == GZ_SIGN_WHY_IGNORE) { e->counters[GZ_SIGN_COUNT_IGNORED]++; drop_keys(e); return; }   /* RULE:IGNORE_UNACCEPTED */
        e->counters[GZ_SIGN_COUNT_REJECTED]++;
        /* Not signed by the host it names, or not a proposal at all: nothing to answer. */
        if (why != GZ_SIGN_WHY_BAD_HOST_SIG && why != GZ_SIGN_WHY_BAD_MESSAGE) send_abort_for(e, m->round_id, m->scope, reason, purpose, link, em);
        drop_keys(e);
        return;
    }
    r = adopt(e, 0);
    if (!r) {
        send_abort_for(e, m->round_id, m->scope, gz_x_signing_busy(em->out, m->scope, 0), purpose, link, em);
        drop_keys(e);
        return;
    }
    /* The signer port: the signer checks the round itself (signer-process.md 5.10 P-1) before any nonce.
     * Refused there, the round is refused here whatever the builder said (reason 1, the row's), and leaves
     * its slot with nothing of it saved. Opened once the round has its slot, so that a round pushed out for
     * it has closed its own first. */
    if (!port_open(e, r)) {                                                          /* RULE:PORT_MEMBER_OPEN */
        memset(r, 0, sizeof *r);
        e->counters[GZ_SIGN_COUNT_REJECTED]++;
        send_abort_for(e, m->round_id, m->scope, gz_x_signing_signer(em->out, m->scope, 0), purpose, link, em);   /* RULE:SIGNER_REFUSED_IS_1 */
        drop_keys(e);
        return;
    }
    /* A valid new proposal from the host supersedes an older attempt of the same check still collecting. */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (e->rounds[i].state == GZ_SIGN_ROUND_ACTIVE && older_attempt(&e->rounds[i], r))
            member_fail(e, &e->rounds[i], GZ_SIGN_WHY_SUPERSEDED, em);
    member_begin_tier(e, r, 0, em);
    drop_keys(e);
}

/* The C7 exposure record of tier t, with the round_partial_sigs it
 * releases: one batch, saved before the first partial signature for this
 * funding outpoint leaves (journal.md 9; safety-rule.md C7). */
/* The exposure record of tier t in `w` over the engine's work area. 0 if an item of the round does not parse. */
static int exposure_record(gz_sign_t *e, const gz_sign_round_t *r, uint8_t t, const uint8_t *funding_tx, size_t funding_tx_len, gz_rmsg_wr_t *w)
{
    uint8_t *q;
    uint16_t n = count_items(r, r->me, t);
    gz_sign_tx_t tx;
    gz_rmsg_wr_init(w, e->work_records, sizeof e->work_records);
    gz_rmsg_put(w, 2, r->id, 32);
    f8(w, 4, t);
    f_outpoint(w, 6, r->def.funding_txid, r->def.funding_vout);
    gz_rmsg_put(w, 8, funding_tx, funding_tx_len);
    gz_rmsg_put(w, 10, r->def.tree_digest, 32);
    if ((q = gz_rmsg_reserve(w, 12, 72u * n)) != NULL)
        for (int i = 0; i < r->def.n_items; i++) {
            if (r->def.items[i].tier != t || pos_of(&r->def.items[i], r->me) < 0) continue;
            if (!gz_sign_tx_parse(gz_sign_item_tx(&r->def, (uint16_t)i), r->def.items[i].tx_len, &tx)) return 0;
            wr32(q, (uint32_t)i); spent_of(&tx, q + 4); memcpy(q + 40, r->digest[i], 32); q += 72;
        }
    {
        uint8_t at[8];
        uint64_t now = keep_clock(e);
        for (int k = 0; k < 8; k++) at[k] = (uint8_t)(now >> (56 - 8 * k));
        gz_rmsg_put(w, 14, at, 8);
    }
    gz_rmsg_put(w, 16, r->partials_msg[t], r->partials_len[t]);   /* last: the record ends in its signature */
    return 1;
}

static void save_exposure(gz_sign_t *e, gz_sign_round_t *r, uint8_t t, emit_t *em)
{
    gz_rmsg_wr_t w;
    gz_record_t rec;
    gz_rmsg_propose_t *pr = &e->prop;
    gz_sign_msg_t *pm = &e->work_msg;       /* large and inlined: in the engine, not on the stack (isolation) */
    if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) {
        /* journal.md exposure under purpose 4: the close's unsigned bytes in place of the funding transaction */
        if (!exposure_record(e, r, t, gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len, &w)) { em->st = GZ_ERR_ARGUMENT; return; }
    } else if (!gz_sign_decode(r->proposal, r->proposal_len, pm) || gz_rmsg_propose_decode(pm->records, pm->records_len, pr) != GZ_RMSG_OK ||
        !exposure_record(e, r, t, pr->p.funding_tx, pr->p.funding_tx_len, &w)) {
        em->st = GZ_ERR_ARGUMENT; return;
    }
    if (!rec_of(em, &rec, GZ_SIGN_REC_EXPOSURE, &w)) return;
    emit_batch(em, &rec, 1);
    /* The in-memory C7 set follows the saved record, never runs ahead of it (review A, F1). */
    if (em->st == GZ_OK && !add_exposure(e, r->def.funding_txid, r->def.funding_vout, r->def.tree_digest, r->id,   /* RULE:C7_AFTER_SAVE */
                                          (const uint8_t (*)[36])r->fin, r->n_fin, r->def.purpose))
        em->st = GZ_ERR_FAILED;
    if (em->st == GZ_OK) exposure_meta(e, r->id, r->def.outer_digest, e->keep_now);   /* the time the record holds */
}

static void member_all_nonces(gz_sign_t *e, gz_sign_round_t *r, const gz_sign_msg_t *m, emit_t *em)
{
    uint8_t t = m->tier, d[32], seen[GZ_SIGN_MAX_ITEMS] = {0}, nd[32], ps[32], sd[32], *q;
    msg_t w;
    uint16_t n_mine;
    size_t len;
    int took;
    if (t >= r->def.n_tiers) return;
    tagged("gazpacho/allnonces", m->records, m->records_len, NULL, 0, d);
    if (r->tier_state[t] >= GZ_SIGN_TIER_SIGNED || r->have_all_nonces[t]) {
        /* Same bytes again: answer with the saved bytes. Different: refused, kept as evidence (not encoded in Slice 1). */
        if (r->have_all_nonces[t] && same(d, r->all_nonces_digest[t], 32) && r->tier_state[t] == GZ_SIGN_TIER_SIGNED && r->partials_len[t])
            send_host_r(em, r, r->partials_msg[t], r->partials_len[t], GZ_RULE_SIGNING_RESEND_SAVED);
        else e->counters[GZ_SIGN_COUNT_REJECTED]++;
        return;
    }
    if (r->state != GZ_SIGN_ROUND_ACTIVE || t != r->tier || r->tier_state[t] != GZ_SIGN_TIER_NONCES || !r->nonces_len) return;
    memcpy(r->all_nonces_digest[t], d, 32);
    r->have_all_nonces[t] = 1;
    gate_ran_t gate = {{0}};
    x_visit(em, r->def.outer_digest);
#define GP(rule) GATE_RAN(gate, rule)
    GP(GZ_RULE_SAFETY_GP_MESSAGE_SHAPE);
    GP(GZ_RULE_SAFETY_GP_NONCE_SIGS);
    GP(GZ_RULE_SAFETY_GP_OWN_NONCE);
    /* Every item of mine in this tier exactly once, every signer's nonce, every nonce signed by its owner. */
    for (int k = 0; k < m->n; k++) {
        const uint8_t *p = m->entry[k];
        uint32_t i = be32(p);
        if (i >= r->def.n_items || seen[i]) { member_fail(e, r, GZ_SIGN_WHY_BAD_MESSAGE, em); return; }
        const gz_sign_item_t *it = &r->def.items[i];
        int me = pos_of(it, r->me);
        if (it->tier != t || me < 0 || be16(p + 4) != it->n_signers) { member_fail(e, r, GZ_SIGN_WHY_BAD_MESSAGE, em); return; }
        seen[i] = 1;
        for (int s = 0; s < it->n_signers; s++) {
            const uint8_t *nonce = p + 6 + 130 * s, *sig = nonce + 66;
            gz_rmsg_nonce_hash(r->id, t, i, nonce, nd);
            if (!verify33(e, r->def.participants[it->signers[s]].contribution_key, nd, sig)) {   /* RULE:CHECK_NONCE_SIGS */
                member_fail(e, r, GZ_SIGN_WHY_BAD_NONCE, em); return;
            }
            if (s == me && !same(nonce, r->nonce[SLOT(r, i, s)], 66)) { member_fail(e, r, GZ_SIGN_WHY_OWN_NONCE_CHANGED, em); return; }
        }
    }
    n_mine = count_items(r, r->me, t);
    if (m->n != n_mine) { member_fail(e, r, GZ_SIGN_WHY_BAD_MESSAGE, em); return; }
    for (int k = 0; k < m->n; k++) {
        const uint8_t *p = m->entry[k];
        uint32_t i = be32(p);
        /* The others' nonce signatures are checked above and not kept: a member never sends them on,
         * and evidence (spec section 9) is not encoded in Slice 1. */
        for (int s = 0; s < r->def.items[i].n_signers; s++) {
            memcpy(r->nonce[SLOT(r, i, s)], p + 6 + 130 * s, 66);
            slot_add(r, (int)i, s, GZ_SIGN_SLOT_NONCE);
        }
    }
    /* No partial signature without room for its exposure record (F2). */
    GP(GZ_RULE_SAFETY_GP_EXPOSURE_ROOM);
    if (!exposure_room(e, r)) { member_fail(e, r, GZ_SIGN_WHY_CAPACITY, em); return; }
    /* signing-round.md 6 step 5: the safe-to-sign checks again before the partial signatures. C7: no
     * exposure recorded on this outpoint, since the proposal came, for another tree (audit e2e, H1), and
     * none there that ended funded, not live since. The
     * exposures are the journal's (read back at every start), and this round's own record is saved in
     * the batch that releases its partial signatures. */
    GP(GZ_RULE_SAFETY_GP_C7_OTHER_TREE);
    if (r->def.purpose == GZ_SIGN_PURPOSE_CREATION && closed_outpoint(e, r)) {
        member_fail(e, r, GZ_SIGN_WHY_OTHER_TREE, em); return;                                     /* RULE:C7_AT_SIGNING */
    }
    /* A close: the member's checks C40 again, before its exposure record and partial signature
     * (close.md 5, 6.4 step 4). A refusal aborts with the checks' reason; nothing is released. */
    GP(GZ_RULE_SAFETY_GP_CLOSE_CHECKS);
    if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) {
        uint16_t no = e->cfg.may_sign ? e->cfg.may_sign(e->cfg.hook_ctx, r) : 9;   /* RULE:CLOSE_NO_HOOK_AT_SIGNING */
        if (no) { r->built = no; member_fail(e, r, GZ_SIGN_WHY_BUILD, em); return; }      /* RULE:CLOSE_CHECKS_AT_SIGNING */
    }
    /* H11 again (re-review B of #137, M2): no two rounds of the lobby sign on outputs of one transaction, nor
     * beside an unresolved attempt whose funding they do not spend from, whichever proposal came first. */
    GP(GZ_RULE_SAFETY_GP_H11);
    if (!e->cfg.host && r->def.purpose == 1 && h11_refuses(e, r)) { member_fail(e, r, GZ_SIGN_WHY_H11, em); return; }   /* RULE:H11_AT_SIGNING */
    /* The watch budget again, before the first partial signature only (once one is out, refusing protects
     * nothing): an attempt of the lobby Abandoned since the proposal, or no place left for its factory. */
    GP(GZ_RULE_SAFETY_GP_WATCH_BUDGET);
    if (!e->cfg.host && r->def.purpose == 1 && !r->ever_partial && budget_refuses(e, r)) {
        member_fail(e, r, GZ_SIGN_WHY_WATCH_BUDGET, em); return;                                 /* RULE:WATCH_BUDGET_AT_SIGNING */
    }
    /* The factory key under the scope for these terms; none now (the gate's scoped secret is gone): this
     * party refuses the round (reason 12), never an error. */
    GP(GZ_RULE_SAFETY_GP_KEY_HELD);
    if (!hold_keys(e, r, 1, &took)) { member_fail(e, r, GZ_SIGN_WHY_NOT_MY_KEY, em); return; }
    /* Design 2 (d2-open.md 3.2 R3, 4.1): the channel's index reserved in the batch of the first partial
     * signatures, before any key of it can be sent; refused: the round is, before anything leaves. */
    GP(GZ_RULE_SAFETY_GP_D2_RESERVE);
#undef GP
    if (r->def.design2 && r->def.purpose == GZ_SIGN_PURPOSE_CREATION && !r->ever_partial) {   /* RULE:D2_RESERVE_AT_R3 */
        int rv = e->cfg.reserve ? e->cfg.reserve(e->cfg.hook_ctx, r, em->out) : 0;
        if (rv < 0) { put_keys(e, took); if (em->st == GZ_OK) em->st = GZ_ERR_FAILED; return; }
        if (rv == 0) { put_keys(e, took); r->built = 9; member_fail(e, r, GZ_SIGN_WHY_BUILD, em); return; }
    }
    /* Sign, then save the bytes, then send. */
    msg_begin(&w, r->partials_msg[t], sizeof r->partials_msg[t], GZ_SIGN_MSG_PARTIALS, r->def.outer_digest);
    w.purpose = r->def.purpose;
    w.ckey = r->def.participants[r->me].contribution_key;
    gz_rmsg_put(&w.w, 2, r->id, 32);
    gz_rmsg_put(&w.w, 4, &t, 1);
    q = gz_rmsg_reserve(&w.w, 6, 68u * n_mine);
    for (int i = 0; q && i < r->def.n_items; i++) {
        if (r->def.items[i].tier != t || pos_of(&r->def.items[i], r->me) < 0) continue;
        e->port_refused = 0;
        if (!sign_item(e, r, i, ps)) {                         /* the signer's refusal is its own reason (1) */
            member_fail(e, r, e->port_refused ? GZ_SIGN_WHY_SIGNER : GZ_SIGN_WHY_BAD_NONCE, em); put_keys(e, took); return;   /* RULE:PORT_PARTIAL_REFUSED */
        }
        set_digest(r, i, sd);
        wr32(q, (uint32_t)i); memcpy(q + 4, ps, 32); memcpy(q + 36, sd, 32); q += 68;
    }
    e->no_key = 0;
    len = msg_end_signed(e, &w, 0);
    put_keys(e, took);
    if (!len) { em->st = GZ_ERR_NO_SPACE; return; }
    r->partials_len[t] = (uint32_t)len;
    r->tier_state[t] = GZ_SIGN_TIER_SIGNED;
    r->ever_partial = 1;
    r->nonces_len = 0;
    r->ticks = 0;
    save_exposure(e, r, t, em);                                              /* RULE:EXPOSURE_FIRST */
    gz_x_safety_gate_partial(em->out, r->def.outer_digest, 0, gate_count(&gate, GZ_RULE_SAFETY_GATE_PARTIAL));
    send_host_r(em, r, r->partials_msg[t], len, GZ_RULE_SIGNING_RELEASE_PARTIALS);
}

/* A member's tier result: exactly its items of the tier, each final
 * signature judged from the signed transaction's bytes. */
static int check_result(gz_sign_t *e, gz_sign_round_t *r, const gz_sign_msg_t *m, int store)
{
    uint8_t seen[GZ_SIGN_MAX_ITEMS] = {0};
    size_t n;
    if (m->tier >= r->def.n_tiers || m->n != count_items(r, r->me, m->tier)) return 0;
    for (int k = 0; k < m->n; k++) {
        uint32_t i = be32(m->entry[k]);
        if (i >= r->def.n_items || seen[i] || r->def.items[i].tier != m->tier || pos_of(&r->def.items[i], r->me) < 0) return 0;
        const gz_sign_item_t *it = &r->def.items[i];
        n = gz_sign_tx_attach(gz_sign_item_tx(&r->def, (uint16_t)i), it->tx_len, m->entry[k] + 4, e->work_tx, sizeof e->work_tx);
        if (!n || !gz_sign_tx_verify(e->cfg.ctx, e->work_tx, n, it->spent_amount, it->spent_script)) return 0;   /* RULE:VERIFY_FINAL */
        e->counters[GZ_SIGN_COUNT_FINALS_VERIFIED]++;
        seen[i] = 1;
    }
    if (store)
        for (int k = 0; k < m->n; k++) {
            uint32_t i = be32(m->entry[k]);
            memcpy(r->final_sig[i], m->entry[k] + 4, 64);
            r->have_final[i] = 1;
        }
    return 1;
}

/* round_signed for tier t: the finals this party holds of the tier (a
 * member: its own items; the host: every item), and the member's verified
 * round_tier_result. */
static void save_signed(gz_sign_t *e, const gz_sign_round_t *r, uint8_t t, emit_t *em)
{
    gz_rmsg_wr_t w;
    gz_record_t rec;
    uint8_t *q;
    uint16_t n = 0;
    for (int i = 0; i < r->def.n_items; i++) n += r->def.items[i].tier == t && (e->cfg.host || pos_of(&r->def.items[i], r->me) >= 0);
    gz_rmsg_wr_init(&w, e->work_records, sizeof e->work_records);
    gz_rmsg_put(&w, 2, r->id, 32);
    f8(&w, 4, t);
    if ((q = gz_rmsg_reserve(&w, 6, 68u * n)) != NULL)
        for (int i = 0; i < r->def.n_items; i++)
            if (r->def.items[i].tier == t && (e->cfg.host || pos_of(&r->def.items[i], r->me) >= 0)) {
                wr32(q, (uint32_t)i); memcpy(q + 4, r->final_sig[i], 64); q += 68;
            }
    if (!e->cfg.host) gz_rmsg_put(&w, 8, r->result_msg[t], r->result_len[t]);
    if (rec_of(em, &rec, GZ_SIGN_REC_ROUND_SIGNED, &w)) emit_batch(em, &rec, 1);
}

static void member_result(gz_sign_t *e, gz_sign_round_t *r, const gz_sign_msg_t *m, const uint8_t *bytes, size_t len, emit_t *em)
{
    uint8_t t = m->tier;
    if (t < r->def.n_tiers && r->tier_state[t] == GZ_SIGN_TIER_DONE && r->tier > t && r->state == GZ_SIGN_ROUND_ACTIVE &&
        r->tier_state[r->tier] == GZ_SIGN_TIER_NONCES && r->nonces_len) {
        /* the host asks again for the nonces of the tier this party is in: the same bytes, this
         * incarnation's (S3). That tier may be further on than t + 1 when the tiers between hold nothing
         * of this party's (P4.3 item 9). */
        send_host(em, r, r->nonces_msg, r->nonces_len);
        return;
    }
    if (t >= r->def.n_tiers || r->tier_state[t] != GZ_SIGN_TIER_SIGNED) return;
    if (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED) return;
    if (len > sizeof r->result_msg[t] || !signed_by(e, m, r->def.participants[0].contribution_key) || !check_result(e, r, m, 1)) {
        e->counters[GZ_SIGN_COUNT_REJECTED]++;
        if (r->state == GZ_SIGN_ROUND_ACTIVE) report(e, GZ_SIGN_OUTCOME_RETRY, r, 1, em);   /* Unfinished: Retry at once (9.3) */
        r->state = GZ_SIGN_ROUND_UNFINISHED;                                  /* RULE:SIGNED_NEVER_ABORTED */
        r->why = GZ_SIGN_WHY_BAD_RESULT;
        return;
    }
    /* Design 2 (G2): final signatures released before this member's commitment 0 is stored break the release
     * order (exit.md 3.3): the attempt is refused as a withheld ack is, and never acked. */
    if (r->def.design2 && !commit0_ok(e, r, NULL)) {                                     /* RULE:D2_MEMBER_RELEASE_ORDER */
        member_refuse_ack(e, r, GZ_SIGN_WHY_D2_ORDER, em);
        return;
    }
    r->state = GZ_SIGN_ROUND_ACTIVE;
    r->tier_state[t] = GZ_SIGN_TIER_DONE;
    r->ticks = 0;
    memcpy(r->result_msg[t], bytes, len); r->result_len[t] = (uint32_t)len;
    save_signed(e, r, t, em);
    if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) {
        /* close.md 6.4 step 6: the member holds the close fully signed; no round_ack (nothing waits on one).
         * Complete until the embedding resolves it from the chain; its close_status joins this batch. */
        r->state = GZ_SIGN_ROUND_COMPLETE;                                                 /* RULE:CLOSE_HELD_AT_RESULT */
        report_of(e, GZ_SIGN_OUTCOME_CLOSE_HELD, r->def.outer_digest, r->check_id, r->attempt, r, 1, em);
        return;
    }
    if (t + 1 < r->def.n_tiers) member_begin_tier(e, r, (uint8_t)(t + 1), em);
}

/* Design 2 (G2): has commitment 0 been stored (the member: its own; the host: every member's, *missing
 * naming the others)? No hook: never, so a design-2 round is neither released nor acked. */
static int commit0_ok(gz_sign_t *e, const gz_sign_round_t *r, gz_pset_t *missing)
{
    gz_pset_t miss = none();
    int ok = e->cfg.commit0 ? e->cfg.commit0(e->cfg.hook_ctx, r, &miss) : 0;
    if (!e->cfg.commit0) miss = members_of(r);
    if (missing) *missing = ok ? none() : (!gz_pset_empty(&miss) ? miss : members_of(r));
    return ok == 1;
}

/* A member that will not ack this attempt: Retry for its lobby at once (9.3), Unfinished, and Abandoned at
 * its unfinished deadline (spec section 7); the host cannot fund without the ack (H1). */
static void member_refuse_ack(gz_sign_t *e, gz_sign_round_t *r, uint8_t why, emit_t *em)
{
    r->ack_refused = 1;
    report(e, GZ_SIGN_OUTCOME_RETRY, r, 1, em);
    r->state = GZ_SIGN_ROUND_UNFINISHED;
    r->why = why;
    r->ticks = 0;
}

/* round_completed in `w` over `buf`: the round_complete, and a member's ack, the tip it acked at and the
 * leaf depth it was judged with (field 12, when the hook gave one). */
static void completed_record(const gz_sign_round_t *r, int member, gz_rmsg_wr_t *w, uint8_t *buf, size_t cap)
{
    gz_rmsg_wr_init(w, buf, cap);
    gz_rmsg_put(w, 2, r->id, 32);
    gz_rmsg_put(w, 4, r->complete_msg, r->complete_len);
    if (member) {
        gz_rmsg_put(w, 6, r->tail_msg, r->tail_len);
        f32(w, 8, r->ack_tip);
        if (r->has_ack_depth) f8(w, 12, r->ack_depth);
    }
}

static void member_complete(gz_sign_t *e, gz_sign_round_t *r, const gz_sign_msg_t *m, const uint8_t *bytes, size_t len, emit_t *em)
{
    uint8_t held[32];
    uint32_t tip = 0;
    msg_t w;
    gz_rmsg_wr_t wc;
    gz_record_t recs[1 + GZ_SIGN_MAX_HELD_RECS];
    if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) return;                                 /* RULE:CLOSE_NO_ACK */
    if (r->state == GZ_SIGN_ROUND_COMPLETE) { send_host(em, r, r->tail_msg, r->tail_len); return; }
    for (int t = 0; t < r->def.n_tiers; t++)
        if (r->tier_state[t] != GZ_SIGN_TIER_DONE) return;
    if (r->state != GZ_SIGN_ROUND_ACTIVE || r->ack_refused || len > sizeof r->complete_msg ||
        !signed_by(e, m, r->def.participants[0].contribution_key)) return;
    /* C7 again before the ack (safety-rule.md C7): the partial signatures of a second tree may have left under a
     * version that did not refuse it. Never acked, so an honest host never funds it (H1). With records lost at the
     * start the answer is not known: no ack either. */
    if (closed_outpoint(e, r)) { member_refuse_ack(e, r, GZ_SIGN_WHY_OTHER_TREE, em); return; }     /* RULE:C7_AT_ACK */
    if (e->exposures_lost) { member_refuse_ack(e, r, GZ_SIGN_WHY_CAPACITY, em); return; }          /* RULE:C7_LOST_AT_ACK */
    /* The signing-time check again, at the tip the ack will be judged from (gz_tree_may_ack). Not yet (the
     * hook has nothing to judge from, such as no tip after a start): nothing changes, and the host's
     * round_complete comes again (review B of PR 52, L4). */
    uint8_t depth = GZ_SIGN_DEPTH_UNKNOWN;
    int may = e->cfg.may_ack ? e->cfg.may_ack(e->cfg.hook_ctx, r, &tip, &depth) : 1;
    if (may < 0) return;                                                                /* RULE:ACK_WAITS_FOR_TIP */
    if (!may) {                                                                         /* RULE:MAY_ACK */
        member_refuse_ack(e, r, GZ_SIGN_WHY_ACK_REFUSED, em);
        return;
    }
    /* Design 2 (G2; exit.md 3.3): no ack until commitment 0 is stored and every payout of the member's path,
     * the distribution and its leaf transaction are held, journaled and in the bundle: their records join
     * round_completed's batch below, saved before the ack leaves. */
    size_t n_held = 0;
    if (r->def.design2) {
        if (!commit0_ok(e, r, NULL)) { member_refuse_ack(e, r, GZ_SIGN_WHY_D2_ORDER, em); return; }   /* RULE:D2_ACK_AFTER_COMMIT0 */
        n_held = e->cfg.held ? e->cfg.held(e->cfg.hook_ctx, r, recs + 1, GZ_SIGN_MAX_HELD_RECS) : 0;
        if (n_held == 0 || n_held > GZ_SIGN_MAX_HELD_RECS) {                             /* RULE:D2_ACK_HELD */
            member_refuse_ack(e, r, GZ_SIGN_WHY_D2_NOT_HELD, em);
            return;
        }
    }
    held_digest(r, r->me, held);
    /* The signer port (C6): the signer signs the ack only once it holds and has verified the final of every
     * item of this party's, under its own build. A round rebuilt at a start has no signer round: it is
     * opened again, and the signer checks it again in full (it makes no nonce for it: the engine asks for
     * none). Refused (a signer that cannot check it again, D-s1a1b-5): no ack now, as with no key. With
     * rebuilt_ack_on_keys (INTERIM until A4, D-s1a1b-19), the ack of a round read back from the journal at a
     * start with its partials out (sg_rebuilt), which no signer round of this life made a partial of (the
     * signer, which keeps rounds in memory only, would refuse it), is the key hook's instead; the finals it
     * commits to are the engine's own, verified (6.6). Never a round of this life: its signer round stays
     * open while it may be acked (wipe_failed), and a round whose signer forgot it gets no ack (review of
     * #329, H1). */
    int ack_hook = e->cfg.rebuilt_ack_on_keys && via_port(e, r->def.purpose) && r->sg_rebuilt &&   /* RULE:ROUTE_REBUILT_ACK RULE:ROUTE_REBUILT_AT_START */
                   !r->sg_partial;                                                               /* RULE:ROUTE_REBUILT_ACK_ONLY */
    if (via_port(e, r->def.purpose) && !ack_hook) {
        int fin = port_open(e, r) && r->sg_handle != 0;                              /* RULE:PORT_REOPEN_FOR_ACK */
        for (int i = 0; fin && i < r->def.n_items; i++)
            if (pos_of(&r->def.items[i], r->me) >= 0 &&
                e->cfg.signer.final(e->cfg.signer.ctx, r->sg_handle, (uint16_t)i, r->final_sig[i]) != 1) fin = 0;   /* RULE:PORT_FINALS_BEFORE_ACK */
        if (!fin) { e->counters[GZ_SIGN_COUNT_IGNORED]++; return; }
    }
    msg_begin(&w, r->tail_msg, sizeof r->tail_msg, GZ_SIGN_MSG_ACK, r->def.outer_digest);
    w.purpose = ack_hook ? ROUTE_HOOK : r->def.purpose;
    w.ckey = r->def.participants[r->me].contribution_key;
    gz_rmsg_put(&w.w, 2, r->id, 32);
    gz_rmsg_put(&w.w, 4, held, 32);
    e->no_key = 0;
    r->tail_len = (uint32_t)msg_end_signed(e, &w, 0);
    /* No key to sign the ack with now: nothing changes, the host's round_complete comes again. */
    if (!r->tail_len) { e->no_key = 0; e->counters[GZ_SIGN_COUNT_IGNORED]++; return; }
    memcpy(r->complete_msg, bytes, len); r->complete_len = (uint32_t)len;
    r->ack_tip = tip;
    /* the depth the ack was judged with, saved with it (re-reviews of #137, round 3, High 1): what follows
     * the acked factory after its lobby is gone reads it here, and with none fails closed */
    r->has_ack_depth = depth < GZ_TREE_MAX_DEPTH;                                       /* RULE:ACK_DEPTH_SAVED */
    r->ack_depth = r->has_ack_depth ? depth : 0;
    r->state = GZ_SIGN_ROUND_COMPLETE;
    r->ticks = 0;
    /* round_completed, with the ack and its tip, before the ack leaves; the lobby's Funding joins its batch. */
    completed_record(r, 1, &wc, e->work_records, sizeof e->work_records);
    if (!rec_of(em, &recs[0], GZ_SIGN_REC_ROUND_COMPLETED, &wc)) return;
    emit_batch(em, recs, 1 + n_held);                                                   /* RULE:D2_HELD_IN_ACK_BATCH */
    /* A round its lobby was told Retry for (a bad result, the step timeout, the host's abort in Signed,
     * each with partial signatures out) and that the host then completed after all: acked, it is the
     * member's to follow as any acked creation (C11, from this ack), so its lobby hears Funding all the
     * same, past REPORT_ONCE, as member_gave_up's Retry after a Funding. The lobby takes it after its
     * Retry (gz_lobby_member_round_result), and the node gives the funding engine the acked factory in
     * this batch (gz_fd_member_acked): never left Abandoned while its funding is buried (review of #133). */
    if (r->retry_told)                                                                  /* RULE:REVIVED_REPORTS_FUNDING */
        report_of(e, GZ_SIGN_OUTCOME_FUNDING, r->def.outer_digest, r->check_id, r->attempt, r, 1, em);   /* RULE:REVIVED_RELEASED */
    else {
        /* Its lobby cancelled with no Retry told (gz_sign_cancel sets reported): REPORT_ONCE swallows the
         * Funding, and the embedding is told so, that it may follow the acked factory all the same (the
         * node's after-start pass; review A of #137, L5). */
        if (r->reported) e->acked_unreported = 1;                                       /* RULE:SWALLOWED_FUNDING_FLAG */
        report(e, GZ_SIGN_OUTCOME_FUNDING, r, 1, em);                                   /* RULE:MEMBER_REPORTS_FUNDING */
    }
    send_host(em, r, r->tail_msg, r->tail_len);
}

/* The reconnect step for a round (contract v2 section 3, node rule 6): saved
 * partial signatures if the result is missing, then a status request for an
 * unresolved round. Nothing in the nonce phase (the host's step timer). */
static void member_resend(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    size_t n;
    if (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED && r->state != GZ_SIGN_ROUND_COMPLETE) return;
    if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE && r->state == GZ_SIGN_ROUND_COMPLETE) return;   /* held: nothing missing */   /* RULE:CLOSE_HELD_NO_RESEND */
    /* A round of an older epoch is never held (S5 refuses it at load, OLD_EPOCH_REFUSED), and a stale
     * seat's rounds are dropped before the resume (gz_sign_drop_scope): nothing of either is resent. */
    if (r->ack_refused) return;
    if (r->state != GZ_SIGN_ROUND_COMPLETE) {
        if (r->tier_state[r->tier] < GZ_SIGN_TIER_SIGNED) return;
        if (r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED && r->partials_len[r->tier])
            send_host(em, r, r->partials_msg[r->tier], r->partials_len[r->tier]);
    }
    n = build_status(r, e->scratch, sizeof e->scratch);
    send_host(em, r, e->scratch, n);
}

/* Acked, and the host gave the attempt up (another member withheld its ack: spec section 10):
 * its signed round_abort. The round stays Complete: its exits are section 7's (buried: Live; the
 * funding deadline from ack_tip: Abandoned; an input spent elsewhere: Dead). The abort is saved
 * with the round (round_completed again, field 10), so it is acted on once, also after a restart,
 * and the lobby, told Funding at the ack, hears Retry once: this unresolved attempt does not block
 * the lobby's next (safety-rule.md C10; messages.md 7.9). The outcome names the check, not the
 * attempt: the host's engine never retries by itself (signslot.c, sc.retry = NULL), so every next
 * attempt is a new check (review of #122, L2). Each attempt given up keeps its C7 record, so many
 * of them in a row fill GZ_SIGN_MAX_EXPOSURES, past which a proposal is refused (reason 9). */
static void member_gave_up(gz_sign_t *e, gz_sign_round_t *r, const uint8_t *bytes, size_t len, emit_t *em)
{
    gz_rmsg_wr_t w;
    gz_record_t rec;
    gz_rmsg_wr_init(&w, e->work_records, sizeof e->work_records);
    gz_rmsg_put(&w, 2, r->id, 32);
    gz_rmsg_put(&w, 4, r->complete_msg, r->complete_len);
    gz_rmsg_put(&w, 6, r->tail_msg, r->tail_len);
    f32(&w, 8, r->ack_tip);
    gz_rmsg_put(&w, 10, bytes, len);
    if (r->has_ack_depth) f8(&w, 12, r->ack_depth);
    if (!rec_of(em, &rec, GZ_SIGN_REC_ROUND_COMPLETED, &w)) return;
    /* Saved first; the Retry's lobby save (its Open with this check) follows in the same step with
     * nothing outward between them, so the node joins both in one batch (composite-node.md 8.1,
     * 7.4), as host_fail_as's round_ended and its lobby outcome (review of #122, L5). */
    emit_batch(em, &rec, 1);
    if (em->st != GZ_OK) return;
    r->host_gave_up = 1;
    report_of(e, GZ_SIGN_OUTCOME_RETRY, r->def.outer_digest, r->check_id, r->attempt, r, 1, em);   /* RULE:ACKED_ABORT_RETRY */
}

static void member_message(gz_sign_t *e, const gz_link_t *link, const gz_sign_msg_t *m, const uint8_t *bytes, size_t len, emit_t *em)
{
    gz_sign_round_t *r;
    if (m->kind == GZ_SIGN_MSG_PROPOSE) { member_propose(e, link, m, bytes, len, em); return; }
    if (!m->round_id || m->kind == GZ_SIGN_MSG_FUNDED) return;   /* factory_funded: a hint the member never relies on (7.11) */
    r = find(e, m->round_id);
    if (!r || !is_link_of(r, 0, link) || !same(m->scope, r->def.outer_digest, 32)) return;   /* RULE:MEMBER_LINK */
    switch (m->kind) {
    case GZ_SIGN_MSG_ALL_NONCES: member_all_nonces(e, r, m, em); break;
    case GZ_SIGN_MSG_RESULT: member_result(e, r, m, bytes, len, em); break;
    case GZ_SIGN_MSG_COMPLETE: member_complete(e, r, m, bytes, len, em); break;
    case GZ_SIGN_MSG_ABORT:
        if (!signed_by(e, m, r->def.participants[0].contribution_key)) break;
        /* Section 7's table and messages.md 7.9. Nonces sent: Aborted before any partial signature, else
         * Unfinished. Signed (its partial signatures out, the result not come), or the last tier's result
         * held and round_complete not come: the host has given the attempt up, so Unfinished now, as the
         * step timeout would make it later (never Aborted, no abort sent back, the lobby hears Retry
         * once), and C4(d) follows its inputs from here (#123's S9). Not saved, as the step timeout's
         * Unfinished is not: after a restart the round is Signed again and asks the host (H12).
         * Unfinished or any later state: nothing changes. */
        if (r->state == GZ_SIGN_ROUND_ACTIVE &&
            (r->tier_state[r->tier] == GZ_SIGN_TIER_NONCES || r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED ||   /* RULE:HOST_ABORT_SIGNED */
             r->tier_state[r->tier] == GZ_SIGN_TIER_DONE))                                                       /* RULE:HOST_ABORT_RESULT_HELD */
            member_fail(e, r, GZ_SIGN_WHY_HOST_ABORT, em);    /* after a partial signature: Unfinished, never Aborted */
        else if (r->state == GZ_SIGN_ROUND_COMPLETE && !r->host_gave_up && len <= GZ_SIGN_MAX_SMALL_MSG)
            member_gave_up(e, r, bytes, len, em);
        break;
    default: break;
    }
}

/* ---- the host ---- */

/* The host's nonces of tier t; saved (S1) before round_all_nonces carries
 * them out; for tier 0 with the proposal, before round_propose. */
static void host_begin_tier(gz_sign_t *e, gz_sign_round_t *r, uint8_t t, emit_t *em)
{
    int took, ok;
    r->tier = t; r->tier_state[t] = GZ_SIGN_TIER_NONCES; r->ticks = 0;
    ok = hold_keys(e, r, 1, &took);
    for (int i = 0; i < r->def.n_items; i++)
        if (r->def.items[i].tier == t && (!ok || !make_nonce(e, r, i))) r->state = GZ_SIGN_ROUND_FAILED;
    put_keys(e, took);
    save_started(e, r, t, em);
}

/* Host: the nonces of every member are in for the round's tier (some may have come early, from a member
 * with nothing in the tiers before: P4.3 item 9): the sessions, then each member's nonce set. */
static int host_nonces_complete(gz_sign_t *e, gz_sign_round_t *r, emit_t *em);

static gz_pset_t members_missing(const gz_sign_round_t *r, int psigs)
{
    gz_pset_t miss = none();
    for (int i = 0; i < r->def.n_items; i++) {
        const gz_sign_item_t *it = &r->def.items[i];
        uint8_t what = psigs ? GZ_SIGN_SLOT_PSIG : GZ_SIGN_SLOT_NONCE;
        if (it->tier != r->tier) continue;
        for (int s = 0; s < it->n_signers; s++)
            if (!slot_has(r, i, s, what) && it->signers[s] != 0) gz_pset_add(&miss, it->signers[s]);
    }
    return miss;
}

/* No member of the round still owes what members_missing counts. */
static int none_missing(const gz_sign_round_t *r, int psigs)
{
    gz_pset_t miss = members_missing(r, psigs);
    return gz_pset_empty(&miss);
}

/* Every tier result held for participant j, then round_complete if sent. */
static void host_send_results(gz_sign_t *e, gz_sign_round_t *r, uint8_t j, emit_t *em)
{
    size_t n;
    for (int t = 0; t < r->def.n_tiers; t++) {
        if (r->tier_state[t] != GZ_SIGN_TIER_DONE || !count_items(r, j, t)) continue;
        e->no_key = 0;
        n = build_result(e, r, (uint8_t)t, j, e->scratch, sizeof e->scratch);
        send_to(em, r, j, e->scratch, n);
    }
    if (r->complete_len) send_to(em, r, j, r->complete_msg, r->complete_len);
}

/* The abort a failed attempt sends participant j: the fault for a blamed
 * member (5), or its removal (7), and a deadline (4) for the others. */
static size_t host_abort_for(gz_sign_t *e, const gz_sign_round_t *r, uint8_t j, uint8_t *buf, size_t cap)
{
    uint16_t reason = gz_sign_reason(r->why, 0);
    if (!gz_pset_has(&r->blamed, j)) reason = 4;
    else if (reason == 4) reason = 7;
    return build_abort(e, NULL, r->id, r->def.outer_digest, reason, -1, 1, r->def.purpose, buf, cap);
}

static void host_retry(gz_sign_t *e, gz_sign_round_t *r, int released, emit_t *em);
static gz_status_t host_begin(gz_sign_t *e, const gz_sign_begin_t *b, emit_t *em);

/* 1 if a partial signature may have left a member in round r, which ends or ended for `why`: the host
 * sent a tier's nonce sets, or restarted with the round open. After it, H11 puts the next attempt on a
 * new funding outpoint, and a member holds the round unresolved (C10). */
static int may_have_released(const gz_sign_round_t *r, uint8_t why)
{
    int released = 0;
    for (int t = 0; t < r->def.n_tiers; t++) released |= r->tier_state[t] >= GZ_SIGN_TIER_SIGNED;
    if (why == GZ_SIGN_WHY_HOST_RESTART) released = 1;      /* what left before the restart is not known */
    return released;
}

/* The aborts of a failed attempt, to every member. */
static void host_aborts(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    size_t n;
    for (uint8_t j = 1; j < r->def.n_participants; j++) {
        e->no_key = 0;
        n = host_abort_for(e, r, j, e->scratch, sizeof e->scratch);
        send_to(em, r, j, e->scratch, n);
    }
}

/* An attempt fails: round_ended is saved, then the outcome goes to the lobby (whose save joins that
 * batch, with nothing outward between them: composite-node.md 8.1 and 7.4), then the aborts leave
 * (P4.3 item 11). `outcome` 0: the lobby is not told (it ended the round itself: a cancel). */
static void host_fail_as(gz_sign_t *e, gz_sign_round_t *r, gz_pset_t blamed, uint8_t why, int outcome, emit_t *em)
{
    int released = may_have_released(r, why);
    gz_x_visit(em->out, gz_rule_area(GZ_RULE_SIGNING_INVALID_ROUND), GZ_X_SCOPE_FACTORY, r->def.outer_digest, 0);
    x_refused(em, why, r->def.outer_digest);
    wipe_secrets(e, r);
    r->state = GZ_SIGN_ROUND_FAILED; r->blamed = blamed; r->why = why;
    /* A fault the host saw itself, against a refusal or a silence it cannot show anyone. */
    if (why == GZ_SIGN_WHY_DEADLINE || why == GZ_SIGN_WHY_MEMBER_ABORT) e->counters[GZ_SIGN_COUNT_BLAME_SILENT] += !gz_pset_empty(&blamed);
    else e->counters[GZ_SIGN_COUNT_BLAME_FAULT] += !gz_pset_empty(&blamed);
    save_ended(e, r, GZ_SIGN_END_FAILED, gz_sign_reason(why, 0), em);
    if (outcome == GZ_SIGN_OUTCOME_FAILED) report(e, GZ_SIGN_OUTCOME_FAILED, r, released, em);   /* the budget: no further attempt */
    else if (outcome) host_retry(e, r, released, em);                     /* RULE:FAIL_SAVE_REPORT_ABORTS */
    host_aborts(e, r, em);
}

static void host_fail(gz_sign_t *e, gz_sign_round_t *r, gz_pset_t blamed, uint8_t why, emit_t *em)
{
    host_fail_as(e, r, blamed, why, GZ_SIGN_OUTCOME_RETRY, em);
}

static void host_distribute(gz_sign_t *e, gz_sign_round_t *r, uint8_t j, emit_t *em)
{
    size_t n;
    if (!count_items(r, j, r->tier)) return;   /* nothing of its own in this tier: it signs nothing, it is sent nothing */
    n = build_all_nonces(r, r->tier, j, e->scratch, sizeof e->scratch);
    send_to(em, r, j, e->scratch, n);
}

/* Every partial signature of the tier is in and verified: add the host's,
 * combine, check each result from its bytes, save. 0: the attempt failed. With the host's
 * keys under the scope held. */
static int host_result_held(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    /* The partial signatures and the signed transaction live in the engine's
     * work area, not on the stack: this function is inlined into
     * host_partials, and gcc's AddressSanitizer would guard such large
     * inlined locals with calls the isolation check refuses. */
    uint8_t t = r->tier, *tx = e->work_tx, mine[32];
    secp256k1_musig_partial_sig *ps = e->work_psig;
    const secp256k1_musig_partial_sig *ptrs[GZ_SIGN_MAX_SIGNERS];
    size_t len;
    for (int i = 0; i < r->def.n_items; i++) {
        const gz_sign_item_t *it = &r->def.items[i];
        if (it->tier != t) continue;
        if (!sign_item(e, r, i, mine) || !slots_full(r, i, GZ_SIGN_SLOT_PSIG)) { host_fail(e, r, none(), GZ_SIGN_WHY_BAD_PARTIAL, em); return 0; }
        for (int s = 0; s < it->n_signers; s++) {
            if (!secp256k1_musig_partial_sig_parse(e->cfg.ctx, &ps[s], r->psig[SLOT(r, i, s)])) { host_fail(e, r, none(), GZ_SIGN_WHY_BAD_PARTIAL, em); return 0; }
            ptrs[s] = &ps[s];
        }
        if (!secp256k1_musig_partial_sig_agg(e->cfg.ctx, r->final_sig[i], &r->session[i], ptrs, it->n_signers)) {
            host_fail(e, r, none(), GZ_SIGN_WHY_BAD_PARTIAL, em); return 0;
        }
        len = gz_sign_tx_attach(gz_sign_item_tx(&r->def, (uint16_t)i), it->tx_len, r->final_sig[i], tx, sizeof e->work_tx);
        if (!len || !gz_sign_tx_verify(e->cfg.ctx, tx, len, it->spent_amount, it->spent_script)) {   /* RULE:HOST_VERIFY_FINAL */
            host_fail(e, r, none(), GZ_SIGN_WHY_BAD_RESULT, em); return 0;
        }
        e->counters[GZ_SIGN_COUNT_FINALS_VERIFIED]++;
        r->have_final[i] = 1;
    }
    save_signed(e, r, t, em);                       /* the tier's finals, before any result leaves */
    r->result_saved = 1;
    return 1;
}

/* The tier's saved result released: round_completed saved with the last tier, then what each member is sent. */
static void host_release_held(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    uint8_t t = r->tier;
    msg_t c;
    size_t len;
    gz_rmsg_wr_t wc;
    gz_record_t rec;
    r->result_saved = 0;
    r->tier_state[t] = GZ_SIGN_TIER_DONE;
    if (t + 1 == r->def.n_tiers) {
        msg_begin(&c, r->complete_msg, sizeof r->complete_msg, GZ_SIGN_MSG_COMPLETE, r->def.outer_digest);
        c.purpose = r->def.purpose;
        gz_rmsg_put(&c.w, 2, r->id, 32);
        r->complete_len = (uint32_t)msg_end_signed(e, &c, 0);
        if (!r->complete_len) { em->st = GZ_ERR_NO_SPACE; return; }   /* the host's own key, held: a bug */
    }
    /* With the last tier round_completed, before any result leaves. */
    if (t + 1 == r->def.n_tiers) {
        completed_record(r, 0, &wc, e->work_rec2, sizeof e->work_rec2);
        if (rec_of(em, &rec, GZ_SIGN_REC_ROUND_COMPLETED, &wc)) emit_batch(em, &rec, 1);
        r->state = GZ_SIGN_ROUND_COMPLETE;
        r->ticks = 0;
        if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) {
            /* close.md 6.4 step 5: no acks to wait for; the embedding broadcasts at once (its close_status
             * joins this batch, HJ2), then the result and round_complete go to every member below. */
            r->state = GZ_SIGN_ROUND_DONE;                                                 /* RULE:CLOSE_HOST_DONE */
            report_of(e, GZ_SIGN_OUTCOME_CLOSE_HELD, r->def.outer_digest, r->check_id, r->attempt, r, 1, em);
        }
    }
    for (uint8_t j = 1; j < r->def.n_participants; j++) {
        if (count_items(r, j, t)) {
            len = build_result(e, r, t, j, e->scratch, sizeof e->scratch);
            send_to(em, r, j, e->scratch, len);
        }
        if (r->state == GZ_SIGN_ROUND_COMPLETE || r->state == GZ_SIGN_ROUND_DONE) send_to(em, r, j, r->complete_msg, r->complete_len);
    }
    if (r->state == GZ_SIGN_ROUND_COMPLETE || r->state == GZ_SIGN_ROUND_DONE) return;
    host_begin_tier(e, r, (uint8_t)(t + 1), em);
    /* Nonces of the next tier that came early, from members with nothing in this one (item 9). */
    if (r->state == GZ_SIGN_ROUND_ACTIVE) (void)host_nonces_complete(e, r, em);
}

/* Design 2 (G2; exit.md 3.3; #508's FACTORY_PAYOUTS): no final signature of a design-2 round leaves the host
 * before every member's commitment 0 is stored. Until then the round waits with every partial signature in,
 * re-checked at each tick and at gz_sign_commit0_stored, and fails at the step's deadline. */
static int host_may_release(gz_sign_t *e, const gz_sign_round_t *r)
{
    return !r->def.design2 || commit0_ok(e, r, NULL);                                   /* RULE:D2_HOST_RELEASE_ORDER */
}

/* Every partial signature of the tier under way is in, or its result is saved, and the host has not released it. */
static int host_waiting_release(const gz_sign_round_t *r)
{
    return r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED &&
           (r->result_saved || none_missing(r, 1));                                          /* RULE:D2_SAVED_WAITS */
}

/* The tier's result, made and saved if it is not yet, and with `release` released. */
static void host_combine(gz_sign_t *e, gz_sign_round_t *r, int release, emit_t *em)
{
    int took;
    if (!hold_keys(e, r, 1, &took)) { host_fail(e, r, none(), GZ_SIGN_WHY_NOT_MY_KEY, em); return; }
    if ((r->result_saved || host_result_held(e, r, em)) && release) host_release_held(e, r, em);
    put_keys(e, took);
}

/* Participant j's entries must name exactly its items of the tier, in
 * increasing index (messages.md 7.3, 7.5). */
static int exact_items(const gz_sign_round_t *r, uint8_t j, const gz_sign_msg_t *m)
{
    int k = 0;
    for (int i = 0; i < r->def.n_items; i++) {
        if (r->def.items[i].tier != m->tier || pos_of(&r->def.items[i], j) < 0) continue;
        if (k >= m->n || be32(m->entry[k]) != (uint32_t)i) return 0;
        k++;
    }
    return k == m->n;
}

/* 1 if member j's nonces for `tier` come early: a later tier than the one under way, from a member with
 * no item in any tier from the current one up to theirs. Such a member makes them as soon as it holds the
 * tier before it, and would not send them again (P4.3 item 9). */
static int early_nonces(const gz_sign_round_t *r, uint8_t j, uint8_t tier)
{
    int early = tier > r->tier && tier < r->def.n_tiers && r->tier_state[r->tier] >= GZ_SIGN_TIER_NONCES;
    for (int t = r->tier; early && t < tier; t++) early = !count_items(r, j, t);   /* RULE:EARLY_NONCES */
    return early;
}

static void host_nonces(gz_sign_t *e, gz_sign_round_t *r, uint8_t j, const gz_sign_msg_t *m, emit_t *em)
{
    uint8_t d[32];
    secp256k1_musig_pubnonce pn;
    /* Nonces for the tier under way, or early ones for a later tier (early_nonces). They are checked and
     * kept the same way. */
    int early = early_nonces(r, j, m->tier);
    if (!early && (m->tier != r->tier || r->tier_state[r->tier] != GZ_SIGN_TIER_NONCES)) {
        e->counters[GZ_SIGN_COUNT_DUPLICATES]++;
        return;
    }
    if (!exact_items(r, j, m)) { host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_BAD_MESSAGE, em); return; }
    for (int k = 0; k < m->n; k++) {
        const uint8_t *p = m->entry[k], *nonce = p + 4, *sig = p + 70;
        uint32_t i = be32(p);
        int s = pos_of(&r->def.items[i], j);
        gz_rmsg_nonce_hash(r->id, m->tier, i, nonce, d);
        if (!verify33(e, r->def.participants[j].contribution_key, d, sig) ||
            !secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pn, nonce)) {                      /* RULE:PARSE_NONCE_FIRST */
            host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_BAD_NONCE, em); return;
        }
        if (slot_has(r, (int)i, s, GZ_SIGN_SLOT_NONCE)) {                                                    /* RULE:SLOT_NONCE */
            if (same(r->nonce[SLOT(r, i, s)], nonce, 66)) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; continue; }
            host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_EQUIVOCATION, em); return;
        }
        memcpy(r->nonce[SLOT(r, i, s)], nonce, 66);
        memcpy(r->nonce_sig[SLOT(r, i, s)], sig, 64);
        slot_add(r, (int)i, s, GZ_SIGN_SLOT_NONCE);
    }
    if (!early) (void)host_nonces_complete(e, r, em);
}

static int host_nonces_complete(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    if (r->tier_state[r->tier] != GZ_SIGN_TIER_NONCES || !none_missing(r, 0)) return 0;
    for (int i = 0; i < r->def.n_items; i++)
        if (r->def.items[i].tier == r->tier && !make_session(e, r, i)) { host_fail(e, r, none(), GZ_SIGN_WHY_BAD_NONCE, em); return 0; }
    r->tier_state[r->tier] = GZ_SIGN_TIER_SIGNED;
    r->ticks = 0;
    for (uint8_t q = 1; q < r->def.n_participants; q++) host_distribute(e, r, q, em);
    return 1;
}

static void host_partials(gz_sign_t *e, gz_sign_round_t *r, uint8_t j, const gz_sign_msg_t *m, emit_t *em)
{
    secp256k1_pubkey pk;
    uint8_t sd[32];
    secp256k1_musig_partial_sig ps;
    secp256k1_musig_pubnonce pn;
    /* its result is saved: a member that sends its partial signatures again (a start of either side) changes nothing,
     * and after the host's own start there is no session to judge them with */
    if (r->result_saved) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; return; }                /* RULE:D2_SAVED_TAKES_NONE */
    if (!signed_by(e, m, r->def.participants[j].contribution_key)) { host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_BAD_MESSAGE, em); return; }
    if (m->tier != r->tier || r->tier_state[r->tier] != GZ_SIGN_TIER_SIGNED) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; return; }
    if (!exact_items(r, j, m)) { host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_BAD_MESSAGE, em); return; }
    if (!secp256k1_ec_pubkey_parse(e->cfg.ctx, &pk, r->def.participants[j].factory_key, 33)) return;
    for (int k = 0; k < m->n; k++) {
        const uint8_t *p = m->entry[k];
        uint32_t i = be32(p);
        int s = pos_of(&r->def.items[i], j);
        if (slot_has(r, (int)i, s, GZ_SIGN_SLOT_PSIG)) {                                                     /* RULE:SLOT_PSIG */
            if (same(r->psig[SLOT(r, i, s)], p + 4, 32)) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; continue; }
            host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_EQUIVOCATION, em); return;
        }
        set_digest(r, (int)i, sd);
        if (!same(sd, p + 36, 32) ||
            !secp256k1_musig_partial_sig_parse(e->cfg.ctx, &ps, p + 4) ||                  /* RULE:PARSE_PSIG_FIRST */
            !secp256k1_musig_pubnonce_parse(e->cfg.ctx, &pn, r->nonce[SLOT(r, i, s)]) ||
            !secp256k1_musig_partial_sig_verify(e->cfg.ctx, &ps, &pn, &pk, &r->cache[i], &r->session[i])) {   /* RULE:VERIFY_PARTIAL */
            host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_BAD_PARTIAL, em); return;
        }
        e->counters[GZ_SIGN_COUNT_PSIGS_VERIFIED]++;
        memcpy(r->psig[SLOT(r, i, s)], p + 4, 32);
        slot_add(r, (int)i, s, GZ_SIGN_SLOT_PSIG);
    }
    if (!none_missing(r, 1)) return;
    if (r->def.design2) {   /* d2-open.md 3.2 R4: the result is saved before the first opening message (R5) */
        host_combine(e, r, 0, em);                                                           /* RULE:D2_RESULT_SAVED */
        if (!r->result_saved) return;
    }
    if (host_may_release(e, r)) host_combine(e, r, 1, em);
}

/* Whom a member's signed abort blames, while the host's attempt runs (after
 * it ended, an abort changes nothing). Spec section 10: a fault costs a seat,
 * not the lobby; review A, F4; review B, B3, B4, N1, N1b. Every abort ends
 * the attempt; the question is only whether its sender sits in the next one.
 *   Reason 3 (it restarted, so it lost the secret nonces it had made) is
 *   honest only if this host already holds that member's nonces for the
 *   round's tier: only a member that made and sent them can have lost them.
 *   A member that never sent a nonce has nothing to have lost, and is blamed
 *   (review B's confirmation, P4.3 item 12: no allowance list, and no free
 *   pass for a member that never took part).
 *   Reason 4 (its step deadline passed) is blamed. A member's deadline for a
 *   nonce set is the host's own (the proposal's nonces_due_ms) and a margin,
 *   counted from later, so the host's deadline, which blames whoever is
 *   silent, always passes first and ends the attempt: a reason 4 that finds
 *   the attempt still running was sent early. An honest member never sends
 *   one then; a member that does is the one keeping the others from signing,
 *   whoever else is slow. (Once the nonce sets are out, a member that still
 *   waits for one owes its partial signatures and says it will not send
 *   them: it is the one the host's deadline would name.)
 *   Reason 6 (another round on its outputs) is honest only if this host's own
 *   records show another round on the same funding outpoint from which a
 *   partial signature may have left: only such a round can be unresolved at
 *   an honest member (C10; a round that ended before any partial signature
 *   is Aborted there and blocks nothing). Otherwise the member is blamed.
 *   Any other reason is blamed: the next attempt can only succeed without it.
 *   Reason 129 (its watch budget) is blamed too, but counted silent, not a fault. */
/* 1 if the host holds every nonce of participant j for the round's tier. */
static int holds_nonces_of(const gz_sign_round_t *r, uint8_t j)
{
    int any = 0;
    for (int i = 0; i < r->def.n_items; i++) {
        int s = pos_of(&r->def.items[i], j);
        if (r->def.items[i].tier != r->tier || s < 0) continue;
        if (!slot_has(r, i, s, GZ_SIGN_SLOT_NONCE)) return 0;
        any = 1;
    }
    return any;
}

/* 1 if participant j's key had a reason 3 excused already in another round of r's scope, held in full
 * or kept compactly (review A of PR 52, H1): a signed reason 3 is no proof of a restart, so it is
 * excused once per (scope, contribution key) for as long as the host holds the scope's rounds. */
static int excused_before(const gz_sign_t *e, const gz_sign_round_t *r, uint8_t j)
{
    const uint8_t *key = r->def.participants[j].contribution_key;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *o = &e->rounds[i];
        if (o == r || o->state == GZ_SIGN_ROUND_FREE || gz_pset_empty(&o->excused) || !same(o->def.outer_digest, r->def.outer_digest, 32)) continue;
        for (uint8_t q = 1; q < o->def.n_participants; q++)
            if (gz_pset_has(&o->excused, q) && same(o->def.participants[q].contribution_key, key, 33)) return 1;
    }
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) {
        const gz_sign_kept_t *o = &e->kept[k];
        if (!o->used || gz_pset_empty(&o->excused) || !same(o->scope, r->def.outer_digest, 32)) continue;
        for (uint8_t q = 1; q < o->n_participants; q++)
            if (gz_pset_has(&o->excused, q) && same(o->ckeys[q], key, 33)) return 1;
    }
    return 0;
}

static gz_pset_t abort_blame(gz_sign_t *e, gz_sign_round_t *r, uint8_t j, uint16_t reason)
{
    if (reason == 3) {
        if (!holds_nonces_of(r, j)) return gz_pset_one(j);                                   /* RULE:BLAME_RESTART_WITHOUT_NONCES */
        if (excused_before(e, r, j)) return gz_pset_one(j);                                  /* RULE:EXCUSE_RESTART_ONCE */
        gz_pset_add(&r->excused, j);
        return none();
    }
    if (reason == 4) return gz_pset_one(j);                                                /* RULE:BLAME_EARLY_DEADLINE */
    if (reason == 6) {
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
            const gz_sign_round_t *o = &e->rounds[i];
            if (o != r && o->state != GZ_SIGN_ROUND_FREE && may_have_released(o, o->why) &&   /* RULE:EXCUSE_ONLY_RELEASED */
                same(o->def.funding_txid, r->def.funding_txid, 32) && o->def.funding_vout == r->def.funding_vout) return none();
        }
        /* and the rounds that left the slots, kept compactly (P4.3 item 8) */
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) {
            const gz_sign_kept_t *o = &e->kept[k];
            if (o->used && o->released && same(o->funding_txid, r->def.funding_txid, 32) &&   /* RULE:EXCUSE_KEPT */
                o->funding_vout == r->def.funding_vout) return none();
        }
        return gz_pset_one(j);                                                             /* RULE:BLAME_FALSE_SUPERSEDED */
    }
    return gz_pset_one(j);
}

/* At most one answer to a member's status request, or to an ack that holds
 * something else, per round and member in status_ticks, and never more than
 * one in a tick (messages.md 7.10; review B, B9). */
static int answer_due(gz_sign_t *e, gz_sign_round_t *r, uint8_t j)
{
    uint64_t every = e->cfg.status_ticks ? e->cfg.status_ticks : 1;
    if (r->status_tick[j] && e->tick + 1 < r->status_tick[j] + every) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; return 0; }   /* RULE:ANSWER_RATE */
    r->status_tick[j] = e->tick + 1;
    return 1;
}

/* ack_received in `w` over `buf`: the member's key and its round_ack, whole. */
static void ack_record(const gz_sign_round_t *r, uint8_t j, const uint8_t *ack, size_t len, gz_rmsg_wr_t *w, uint8_t *buf, size_t cap)
{
    gz_rmsg_wr_init(w, buf, cap);
    gz_rmsg_put(w, 2, r->id, 32);
    gz_rmsg_put(w, 4, r->def.participants[j].contribution_key, 33);
    gz_rmsg_put(w, 6, ack, len);
}

static void kept_message(gz_sign_t *e, gz_sign_kept_t *k, const gz_link_t *link, const gz_sign_msg_t *m, emit_t *em);

static void host_message(gz_sign_t *e, const gz_link_t *link, const gz_sign_msg_t *m, emit_t *em)
{
    uint8_t j = 0, held[32];
    gz_sign_round_t *r;
    size_t n;
    gz_rmsg_wr_t wa;
    gz_record_t ra;
    if (!m->round_id || m->kind == GZ_SIGN_MSG_PROPOSE || m->kind == GZ_SIGN_MSG_FUNDED) return;
    r = find(e, m->round_id);
    if (!r) {
        /* A round that left the slots is answered from what is kept of it (H12, P4.3 item 8). */
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
            if (e->kept[k].used && same(e->kept[k].id, m->round_id, 32)) { kept_message(e, &e->kept[k], link, m, em); return; }
        return;                                       /* an unknown identifier is ignored (7.10) */
    }
    /* The sender is the participant whose link this is: (host key, its contribution key). */
    for (uint8_t q = 1; q < r->def.n_participants; q++)
        if (is_link_of(r, q, link)) j = q;                                         /* RULE:HOST_LINK */
    if (j == 0 || !same(m->scope, r->def.outer_digest, 32)) return;
    if (m->kind == GZ_SIGN_MSG_STATUS) {
        if (!answer_due(e, r, j)) return;
        if (r->state == GZ_SIGN_ROUND_FAILED) {
            e->no_key = 0;
            n = host_abort_for(e, r, j, e->scratch, sizeof e->scratch);
            send_to(em, r, j, e->scratch, n);
        } else host_send_results(e, r, j, em);
        return;
    }
    if (m->kind == GZ_SIGN_MSG_ACK) {
        if ((r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_DONE) || gz_pset_has(&r->acked, j)) return;
        /* The ack is saved whole, and what is saved must be what a start reads back: an ack longer than its
         * record's field (a member may pad one with unknown odd records, under its own signature) is counted
         * and dropped before anything changes, never saved and never an error (review B, B1). */
        if (GZ_RMSG_HEADER + m->records_len > GZ_SIGN_MAX_SMALL_MSG) { e->counters[GZ_SIGN_COUNT_REJECTED]++; return; }   /* RULE:ACK_BOUND */
        if (!signed_by(e, m, r->def.participants[j].contribution_key)) return;
        held_digest(r, j, held);
        if (!same(held, m->held, 32)) {                 /* it holds something else: resend (7.8), at the rate of status answers */
            if (answer_due(e, r, j)) host_send_results(e, r, j, em);
            return;
        }
        gz_pset_add(&r->acked, j);
        ack_record(r, j, m->records - GZ_RMSG_HEADER, GZ_RMSG_HEADER + m->records_len, &wa, e->work_rec2, sizeof e->work_rec2);
        if (rec_of(em, &ra, GZ_SIGN_REC_ACK_RECEIVED, &wa)) emit_batch(em, &ra, 1);
        if (all_acked(r)) {
            r->state = GZ_SIGN_ROUND_DONE;
            report(e, GZ_SIGN_OUTCOME_FUNDING, r, 1, em);                    /* the lobby moves to Funding */
        }
        return;
    }
    if (r->state != GZ_SIGN_ROUND_ACTIVE) return;
    if (m->kind == GZ_SIGN_MSG_NONCES) host_nonces(e, r, j, m, em);
    else if (m->kind == GZ_SIGN_MSG_PARTIALS) host_partials(e, r, j, m, em);
    else if (m->kind == GZ_SIGN_MSG_ABORT && signed_by(e, m, r->def.participants[j].contribution_key)) {
        r->abort_from = j; r->abort_reason = m->reason;
        host_fail(e, r, abort_blame(e, r, j, m->reason), GZ_SIGN_WHY_MEMBER_ABORT, em);
    }
}

/* A status request (or an ack) for a round that left the slots: answered from what is kept (H12), at
 * most once per kept round in status_ticks. The round is laid out again in the engine's work round
 * (`pending`, free outside a proposal's check) just far enough for the answers to be built as before. */
static void kept_message(gz_sign_t *e, gz_sign_kept_t *k, const gz_link_t *link, const gz_sign_msg_t *m, emit_t *em)
{
    gz_sign_round_t *r = &e->pending;
    uint8_t j = 0;
    uint64_t every = e->cfg.status_ticks ? e->cfg.status_ticks : 1;
    size_t n;
    if (m->kind != GZ_SIGN_MSG_STATUS && m->kind != GZ_SIGN_MSG_ACK) return;
    if (!same(m->scope, k->scope, 32)) return;
    for (uint8_t q = 1; q < k->n_participants; q++)
        if (same(link->local.key, k->ckeys[0], 33) && same(link->remote.key, k->ckeys[q], 33)) j = q;
    if (!j) return;
    if (gz_pset_has(&k->acked, j) && m->kind == GZ_SIGN_MSG_ACK) return;
    if (k->answered && e->tick + 1 < k->answered + every) { e->counters[GZ_SIGN_COUNT_DUPLICATES]++; return; }
    memset(r, 0, sizeof *r);
    memcpy(r->id, k->id, 32);
    memcpy(r->def.outer_digest, k->scope, 32);
    r->def.n_participants = k->n_participants; r->def.n_tiers = k->n_tiers; r->def.n_items = k->n_items;
    for (int q = 0; q < k->n_participants; q++) memcpy(r->def.participants[q].contribution_key, k->ckeys[q], 33);
    for (int i = 0; i < k->n_items; i++) {
        gz_sign_item_t *it = &r->def.items[i];
        it->tier = k->item_tier[i];
        for (int q = 0; q < k->n_participants; q++)
            if (gz_pset_has(&k->item_signers[i], (unsigned)q)) it->signers[it->n_signers++] = (uint8_t)q;
        memcpy(r->final_sig[i], k->final_sig[i], 64);
    }
    for (int t = 0; t < k->n_tiers; t++) r->tier_state[t] = (k->tiers_done >> t & 1u) ? GZ_SIGN_TIER_DONE : GZ_SIGN_TIER_NONE;
    r->complete_len = k->complete_len;
    memcpy(r->complete_msg, k->complete_msg, k->complete_len);
    r->state = k->state; r->why = k->why; r->blamed = k->blamed; r->me = 0;
    k->answered = e->tick + 1;
    if (k->state == GZ_SIGN_ROUND_FAILED) {
        e->no_key = 0;
        n = host_abort_for(e, r, j, e->scratch, sizeof e->scratch);
        send_to(em, r, j, e->scratch, n);
    } else host_send_results(e, r, j, em);
    memset(r, 0, sizeof *r);
}

/* The host's proposal: encoded once with a zero identifier and read back as
 * a member reads it, built, the identifier computed, then encoded with it,
 * signed, and read back through load_round like any received proposal. */
static gz_status_t host_begin(gz_sign_t *e, const gz_sign_begin_t *b, emit_t *em)
{
    /* Function scope, not inner blocks: no ASan use-after-scope calls (isolation). */
    uint8_t host_random[32], zero[32] = {0}, pre[48], id[32], sig[64];
    wr_t hw = {pre, 0, sizeof pre};
    gz_rmsg_propose_in_t in;
    gz_rmsg_wr_t w;
    gz_sign_msg_t m;
    size_t n, h;
    gz_sign_round_t *r = &e->pending;
    gz_sign_build_in_t bin;
    if (!b || !b->p || !b->check_id || !b->scope) return GZ_ERR_ARGUMENT;
    /* Rule 3 and H8: a (check, attempt) this engine has begun, running or ended, is ignored, and so is a
     * begin while a round of the same scope is Active (one Active round per scope, P4.3 item 3). */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *o = &e->rounds[i];
        if (o->state == GZ_SIGN_ROUND_FREE) continue;
        if ((same(o->check_id, b->check_id, 32) && o->attempt == b->attempt) ||                 /* RULE:BEGIN_FINISHED_IGNORED */
            (o->state == GZ_SIGN_ROUND_ACTIVE && same(o->def.outer_digest, b->scope, 32))) {   /* RULE:ONE_ACTIVE_PER_SCOPE */
            e->counters[GZ_SIGN_COUNT_IGNORED]++;
            return GZ_OK;
        }
    }
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
        if (e->kept[k].used && same(e->kept[k].check_id, b->check_id, 32) && e->kept[k].attempt == b->attempt) {
            e->counters[GZ_SIGN_COUNT_IGNORED]++;
            return GZ_OK;
        }
    /* Refusals of the hand-off are outcomes, never errors (composite-node.md 8.1): Failed, nothing saved. */
    if (!b->has_attempt || b->p->n_lstock_hashes || (b->p->has_distribution != 0) != (b->p->distribution != NULL) ||
        b->p->n_participants > GZ_SIGN_MAX_PARTICIPANTS ||                                      /* RULE:BEGIN_PARTICIPANTS_CEILING */
        b->p->nonces_due_ms < e->cfg.tick_ms ||                                                  /* RULE:NONCES_DUE_ONE_TICK */
        /* P4.3 item 13: a funding transaction past what members hold is refused here, as a member would
         * (reason 9); the funding engine (P4.5) caps its coin selection to stay within it. */
        b->p->funding_tx_len > GZ_SIGN_MAX_FUNDING_TX ||
        (b->budget_end_ms && e->ports.clock.now_ms && e->ports.clock.now_ms(e->ports.clock.ctx) >= b->budget_end_ms))
        return GZ_ERR_REFUSED;
    /* S4: a new attempt has a new identifier, also after a restore whose generator repeats. */
    e->ports.random.fill(e->ports.random.ctx, GZ_RANDOM_ORDINARY, pre, 32);
    hw.n = 32; put64(&hw, e->incarnation); put64(&hw, e->attempt_counter++);   /* RULE:HOST_RANDOM_MIX */
    tagged("gazpacho/host-random", pre, hw.n, NULL, 0, host_random);
    memset(&in, 0, sizeof in);
    in.round_id = zero; in.check_id = b->check_id; in.host_random = host_random;
    in.has_attempt = b->has_attempt; in.attempt = b->attempt; in.p = b->p;
    in.close_amounts = b->close_amounts; in.n_close_amounts = b->n_close_amounts; in.close_host_script = b->close_host_script;
    in.close_feerate = b->close_feerate; in.close_answers = b->close_answers; in.close_answers_len = b->close_answers_len;
    /* Design 2 (G1): the distribution (record 44) and the payout scripts (record 64, from p) go to
     * the members as they are; each member checks them against its own rebuild (C2). */
    if (b->p->has_distribution) { in.distribution = b->p->distribution; in.distribution_len = b->p->distribution_len; }
    /* Encodable at all (sizes, counts, ranges) before anything is built. */
    if (!gz_rmsg_propose_encode(&in, e->work_records, sizeof e->work_records - 67)) return GZ_ERR_REFUSED;
    /* The host's keys under the scope: its long-term key and the lobby's factory key. */
    if (!take_keys(e, b->scope, b->p->terms_digest, 1, b->p->purpose)) return GZ_ERR_REFUSED;
    /* The host's builder reads the same fields a member's reads. */
    memset(&e->prop, 0, sizeof e->prop);
    e->prop.p = *b->p;
    e->prop.round_id = zero; e->prop.check_id = b->check_id; e->prop.host_random = host_random;
    e->prop.has_attempt = 1; e->prop.attempt = b->attempt;
    e->prop.close_amounts = b->close_amounts; e->prop.n_close_amounts = b->n_close_amounts;
    e->prop.close_host_script = b->close_host_script; e->prop.close_feerate = b->close_feerate;
    e->prop.close_answers = b->close_answers; e->prop.close_answers_len = b->close_answers_len;
    memset(&e->scratch_def, 0, sizeof e->scratch_def);
    memset(&bin, 0, sizeof bin);
    bin.msg = &e->prop; bin.scope = NULL; bin.link = NULL; bin.replay = 0;
    bin.own_factory_key = e->work_fkey; bin.own_contribution_key = e->work_ckey;
    if (e->cfg.build(e->cfg.build_ctx, &bin, &e->scratch_def)) { drop_keys(e); return GZ_ERR_REFUSED; }
    memset(r, 0, sizeof *r);
    r->def = e->scratch_def;
    def_from_proposal(&r->def, b->p);
    if (!same(r->def.outer_digest, b->scope, 32) || check_def(e, &r->def, r) != GZ_SIGN_WHY_NONE) {
        memset(r, 0, sizeof *r); drop_keys(e); return GZ_ERR_REFUSED;
    }
    gz_sign_round_id(&r->def, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, host_random, id);
    in.round_id = id;
    h = gz_rmsg_header(e->scratch, sizeof e->scratch, GZ_SIGN_MSG_PROPOSE, r->def.outer_digest);
    n = h ? gz_rmsg_propose_encode(&in, e->scratch + h, GZ_SIGN_MAX_PROPOSAL - h - 67) : 0;
    if (!n) { memset(r, 0, sizeof *r); drop_keys(e); return GZ_ERR_REFUSED; }
    if (!sign_env(e, r->def.outer_digest, GZ_SIGN_MSG_PROPOSE, e->scratch + h, n, sig, 0, NULL, r->def.purpose)) {   /* RULE:HOST_PROPOSE_SIGNED */
        memset(r, 0, sizeof *r); drop_keys(e); return GZ_ERR_REFUSED;
    }
    gz_rmsg_wr_init(&w, e->scratch + h, GZ_SIGN_MAX_PROPOSAL - h);
    w.n = n; w.last = b->p->purpose == GZ_SIGN_PURPOSE_CLOSE ? 96 : 50;
    gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
    if (!gz_rmsg_wr_ok(&w)) { memset(r, 0, sizeof *r); drop_keys(e); return GZ_ERR_REFUSED; }
    /* Read back as a member reads it (load_round copies the bytes into the slot). */
    if (!gz_sign_decode(e->scratch, h + w.n, &m) || load_round(e, r, &m, e->scratch, h + w.n, NULL, 0) != GZ_SIGN_WHY_NONE) {
        memset(r, 0, sizeof *r);
        drop_keys(e);
        return GZ_ERR_REFUSED;
    }
    r->budget_end_ms = b->budget_end_ms;
    if (!(r = adopt(e, 0))) { drop_keys(e); return GZ_ERR_REFUSED; }   /* every slot runs a round: no room now (F3) */
    /* The signer port: the signer checks the host's own round (P-1a) before anything of it leaves. Opened
     * once the round has its slot, so that a round pushed out for it has closed its own first. */
    if (!port_open(e, r)) {                                                          /* RULE:PORT_HOST_OPEN */
        e->counters[GZ_SIGN_COUNT_REJECTED]++;
        memset(r, 0, sizeof *r); drop_keys(e); return GZ_ERR_REFUSED;
    }
    e->attempts++;
    host_begin_tier(e, r, 0, em);
    for (uint8_t j = 1; j < r->def.n_participants; j++) send_to(em, r, j, r->proposal, r->proposal_len);
    drop_keys(e);
    return GZ_OK;
}

/* The outcome to the embedding (the lobby), once per round. */
static void report_of(gz_sign_t *e, gz_sign_outcome_kind_t kind, const uint8_t scope[32], const uint8_t check[32],
                      uint16_t attempt, const gz_sign_round_t *r, int released, emit_t *em)
{
    uint8_t (*keys)[33] = e->work_keys;
    gz_sign_outcome_t o;
    size_t n = 0;
    if (!e->cfg.outcome || em->st != GZ_OK) return;
    for (uint8_t j = 1; r && kind == GZ_SIGN_OUTCOME_RETRY && e->cfg.host && j < r->def.n_participants; j++)
        if (gz_pset_has(&r->blamed, j)) memcpy(keys[n++], r->def.participants[j].contribution_key, 33);
    memset(&o, 0, sizeof o);
    o.kind = kind; o.scope = scope; o.check_id = check; o.attempt = attempt;
    o.round_id = r ? r->id : NULL; o.released = released;
    o.blamed = (const uint8_t (*)[33])keys; o.n_blamed = n;
    em->st = e->cfg.outcome(e->cfg.hook_ctx, &o, em->out);
}

static void report(gz_sign_t *e, gz_sign_outcome_kind_t kind, gz_sign_round_t *r, int released, emit_t *em)
{
    if (r->reported) return;                                                      /* RULE:REPORT_ONCE */
    r->reported = 1;
    if (kind == GZ_SIGN_OUTCOME_RETRY) r->retry_told = 1;                         /* RULE:RETRY_TOLD */
    report_of(e, kind, r->def.outer_digest, r->check_id, r->attempt, r, released, em);
}

/* After a failed attempt: the next one (the retry hook), or the outcome Retry. */
static void host_retry(gz_sign_t *e, gz_sign_round_t *r, int released, emit_t *em)
{
    gz_sign_begin_t next;
    gz_sign_retry_in_t in;
    in.failed = r; in.blamed = r->blamed; in.released = released;
    memset(&next, 0, sizeof next);
    if (em->st != GZ_OK) return;
    if (e->cfg.retry && e->cfg.retry(e->cfg.build_ctx, &in, &next) && host_begin(e, &next, em) == GZ_OK) { r->reported = 1; return; }
    report(e, GZ_SIGN_OUTCOME_RETRY, r, released, em);
}

/* The host's tick for one round, in two parts (composite-node.md 8.3, R3: one state change and one
 * round's resends per tick). host_tick_due: 1 if the round's deadline action is due now (a failed step,
 * a spent budget); with `act`, it is taken. host_tick_resend: the resends due. */
static int host_tick_due(gz_sign_t *e, gz_sign_round_t *r, uint64_t now_ms, int act, emit_t *em)
{
    int psigs;
    if (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_COMPLETE) return 0;
    /* The signing budget (9.4): from the hand-off on, the engine's. A Complete round waits for acks only;
     * it is past the budget's reach once every ack is in (Done), and fails at the budget otherwise. */
    if (r->budget_end_ms && now_ms >= r->budget_end_ms) {                         /* RULE:BUDGET_FAILS */
        if (act) host_fail_as(e, r, none(), GZ_SIGN_WHY_BUDGET, GZ_SIGN_OUTCOME_FAILED, em);
        return 1;
    }
    if (r->state == GZ_SIGN_ROUND_COMPLETE) {
        /* A member that withholds its ack costs the attempt (spec section 10). */
        if (r->ticks < e->cfg.deadline_ticks) return 0;
        if (act) { gz_pset_t m = members_of(r); host_fail(e, r, gz_pset_andnot(&m, &r->acked), GZ_SIGN_WHY_DEADLINE, em); }
        return 1;
    }
    psigs = r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED;
    /* The nonce step ends at the proposal's nonces_due_ms, for the host and (with a margin) its members alike. */
    if (r->ticks < (psigs ? e->cfg.deadline_ticks : r->nonce_ticks)) return 0;   /* RULE:NONCE_DUE_FROM_PROPOSAL */
    if (act) {
        gz_pset_t blamed = r->result_saved ? none() : members_missing(r, psigs);            /* RULE:D2_SAVED_BLAME */
        /* every partial signature in, held back for commitment 0 (G2): the members whose is not stored */
        if (gz_pset_empty(&blamed) && psigs && r->def.design2 && !r->resumed)              /* RULE:D2_RESUMED_BLAMES_NONE */
            (void)commit0_ok(e, r, &blamed);
        host_fail(e, r, blamed, GZ_SIGN_WHY_DEADLINE, em);
    }
    return 1;
}

/* The newest tier before r's current one in which participant j has items, or -1. */
static int last_tier_of(const gz_sign_round_t *r, uint8_t j)
{
    for (int t = (int)r->tier - 1; t >= 0; t--)
        if (count_items(r, j, t)) return t;
    return -1;
}

static void host_tick_resend(gz_sign_t *e, gz_sign_round_t *r, emit_t *em)
{
    gz_pset_t miss;
    size_t n;
    int psigs, t;
    if (r->state == GZ_SIGN_ROUND_COMPLETE) {
        for (uint8_t j = 1; j < r->def.n_participants; j++)
            if (!gz_pset_has(&r->acked, j)) host_send_results(e, r, j, em);
        return;
    }
    if (r->state != GZ_SIGN_ROUND_ACTIVE || r->result_saved) return;                         /* RULE:D2_SAVED_ASKS_NONE */
    psigs = r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED;
    miss = members_missing(r, psigs);
    /* The step timer (contract v2 section 3): the only repair of the nonce phase. */
    for (uint8_t j = 1; j < r->def.n_participants; j++) {
        if (!gz_pset_has(&miss, j)) continue;
        if (psigs) host_distribute(e, r, j, em);
        else if (r->tier == 0) send_to(em, r, j, r->proposal, r->proposal_len);
        else if ((t = last_tier_of(r, j)) >= 0) {
            /* the result of the newest tier it took part in, which asks it again for its nonces (item 9) */
            e->no_key = 0;
            n = build_result(e, r, (uint8_t)t, j, e->scratch, sizeof e->scratch);
            send_to(em, r, j, e->scratch, n);
        }
    }
}

/* ---- start ---- */

/* The fields of each record (journal.md 9; the table in signing.h). */
#define FX(type, size) {type, 1, GZ_RMSG_FIX, size, 0, 0}
#define FV(type, lo, hi) {type, 1, GZ_RMSG_VAR, 0, lo, hi}
#define FL(type, size, lo, hi) {type, 1, GZ_RMSG_LIST, size, lo, hi}
#define OX(type, size) {type, 0, GZ_RMSG_FIX, size, 0, 0}
#define OV(type, lo, hi) {type, 0, GZ_RMSG_VAR, 0, lo, hi}
/* The bounds are those of the writers (GZ_SIGN_REC_*_MAX in signing.h is the sum of each table's largest
 * fields): a record the engine saved is never refused here for its size (review B, B1). */
static const gz_rmsg_field_t T_STARTED[] = {FX(2, 32), FX(4, 36), FX(6, 1), FX(8, 2), FX(10, 1), FL(12, 4, 1, GZ_SIGN_MAX_ITEMS), FX(14, 33)};
static const gz_rmsg_field_t T_PROPOSAL[] = {FX(2, 32), FV(4, GZ_RMSG_HEADER, GZ_SIGN_MAX_PROPOSAL)};
static const gz_rmsg_field_t T_EXPOSURE[] = {FX(2, 32), FX(4, 1), FX(6, 36), FV(8, 60, GZ_SIGN_MAX_FUNDING_TX), FX(10, 32),
                                             FL(12, 72, 1, GZ_SIGN_MAX_OWN_ITEMS), FX(14, 8), FV(16, GZ_RMSG_HEADER, GZ_SIGN_MAX_LIST68_MSG)};   /* RULE:EXPOSURE_READER_OWN */
static const gz_rmsg_field_t T_SIGNED[] = {FX(2, 32), FX(4, 1), FL(6, 68, 1, GZ_SIGN_MAX_ITEMS), OV(8, GZ_RMSG_HEADER, GZ_SIGN_MAX_LIST68_MSG)};
static const gz_rmsg_field_t T_COMPLETED[] = {FX(2, 32), FV(4, GZ_RMSG_HEADER, GZ_SIGN_MAX_SMALL_MSG),
                                              OV(6, GZ_RMSG_HEADER, GZ_SIGN_MAX_SMALL_MSG), OX(8, 4),
                                              OV(10, GZ_RMSG_HEADER, GZ_SIGN_MAX_SMALL_MSG), OX(12, 1)};
static const gz_rmsg_field_t T_ACK[] = {FX(2, 32), FX(4, 33), FV(6, GZ_RMSG_HEADER, GZ_SIGN_MAX_SMALL_MSG)};
static const gz_rmsg_field_t T_ENDED[] = {FX(2, 32), FX(4, 1), FX(6, 2), OV(8, 4, GZ_PSET_BYTES), FX(10, 1), OV(12, GZ_RMSG_HEADER, GZ_SIGN_MAX_SMALL_MSG)};
static const gz_rmsg_field_t T_ARCHIVED[] = {FX(2, 32), FL(4, 32, 1, GZ_SIGN_ARCHIVE_MAX)};
#define NFIELDS(a) (sizeof (a) / sizeof (a)[0])

/* Drop every round and refused identifier held in memory (a start rebuilds
 * them from storage). The keys, the configuration and the counters that keep
 * session ids and host random values unique in this incarnation stay. */
static void reset_rounds(gz_sign_t *e)
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) wipe_secrets(e, &e->rounds[i]);
    wipe_secrets(e, &e->pending);
    memset(e->rounds, 0, sizeof e->rounds);
    memset(&e->pending, 0, sizeof e->pending);
    memset(e->known, 0, sizeof e->known);
    memset(e->known_filter, 0, sizeof e->known_filter);
    e->n_known = 0;
    memset(e->exposures, 0, sizeof e->exposures);
    memset(e->exposed, 0, sizeof e->exposed);
    e->n_exposures = 0;
    e->exposures_lost = 0;
    memset(e->kept, 0, sizeof e->kept);
    e->next_seq = 0;
    e->attempts = 0;
    e->load_have_prop = 0;
    e->load_bad_prop = 0;
    e->load_prop_len = 0;
    e->resume_at = 0;
    drop_keys(e);
}

/* After an error the engine's state may be ahead of what was handed out:
 * refuse everything until a start (review A, F1). */
static gz_status_t fail_engine(gz_sign_t *e, gz_status_t st)
{
    e->failed = 1;                                                            /* RULE:FAIL_ON_ERROR */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) wipe_secrets(e, &e->rounds[i]);
    wipe_secrets(e, &e->pending);
    drop_keys(e);
    e->timer_on = 0;                                /* what this call appended is not handed out */
    return st;
}


/* A saved message of the round: decoded, of `kind`, naming the round, and
 * signed by participant `by`. */
static int saved_msg(const gz_sign_t *e, const gz_sign_round_t *r, const uint8_t *b, size_t len, uint16_t kind, uint8_t by, gz_sign_msg_t *m)
{
    return gz_sign_decode(b, len, m) && m->kind == kind && m->round_id && same(m->round_id, r->id, 32) &&
           same(m->scope, r->def.outer_digest, 32) && signed_by(e, m, r->def.participants[by].contribution_key);
}

/* A round of an earlier key epoch (S5), or one that cannot be rebuilt: its
 * identifier stays refused, its exposure records stay in C7's set, and it is
 * never resumed or answered for. */
static int refuse_id(gz_sign_t *e, const uint8_t id[32])
{
    if (!is_known(e, id)) add_known(e, id);
    return 1;
}

/* One stored record of the Round area. Returns 0 if it is not one this
 * engine wrote, or does not fit what came before it. */
static int replay(gz_sign_t *e, const gz_record_t *rec, const uint8_t **pending_proposal, size_t *pending_len)
{
    const uint8_t *b = rec->bytes.data;
    size_t len = rec->bytes.len, n;
    gz_rmsg_got_t g[8];
    gz_sign_msg_t m;
    gz_sign_round_t *r;
    uint8_t t, why;
    uint8_t fin[GZ_SIGN_FUND_INPUTS_KEPT][36];   /* function scope, not per case: no ASan use-after-scope calls (isolation) */
    switch (rec->type) {
    case GZ_SIGN_REC_ROUND_PROPOSAL:
        /* kept until the round_started of its batch, which names its tier and our key */
        if (gz_rmsg_fields(b, len, T_PROPOSAL, NFIELDS(T_PROPOSAL), g, NULL) != GZ_RMSG_OK ||
            !gz_sign_decode(g[1].v, g[1].len, &m) || m.kind != GZ_SIGN_MSG_PROPOSE || !same(m.round_id, g[0].v, 32)) {
            if (!e->cfg.damaged) return 0;                                               /* RULE:DAMAGED_ASKED */
            e->load_bad_prop = 1;                   /* its round_started, next in the batch, says which round and which funding */
            *pending_proposal = NULL;
            return 1;
        }
        *pending_proposal = g[1].v; *pending_len = g[1].len;
        return 1;
    case GZ_SIGN_REC_ROUND_STARTED: {
        const uint8_t *id;
        const int bad = e->load_bad_prop;
        e->load_bad_prop = 0;
        if (gz_rmsg_fields(b, len, T_STARTED, NFIELDS(T_STARTED), g, NULL) != GZ_RMSG_OK) return 0;
        id = g[0].v; t = g[4].v[0];
        r = find(e, id);
        if (!r) {
            /* S5: the key saved with the round must be this party's current contribution key under the
             * round's scope (the key hook; the scope is the saved proposal's). A round of an earlier epoch
             * (a restore), or of a scope whose keys the hook no longer gives: never derived, never resumed. */
            int current = 0, newer = 0;
            uint8_t pp;
            if (!*pending_proposal && bad)
                return e->cfg.damaged(e->cfg.hook_ctx, NULL, g[1].v, 36, id) == 1 ? refuse_id(e, id) : 0;   /* RULE:DAMAGED_REFUSED */
            if (!*pending_proposal) return is_known(e, id);   /* a later tier of a round that left memory or is refused */
            /* the key the way the saved proposal's purpose signs (via_port): a creation's if it does not decode */
            if (gz_sign_decode(*pending_proposal, *pending_len, &m)) {
                const gz_rmsg_err_t err = gz_rmsg_propose_decode(m.records, m.records_len, &e->prop);
                pp = err == GZ_RMSG_OK ? e->prop.p.purpose : GZ_SIGN_PURPOSE_CREATION;   /* RULE:ROUTE_REPLAY */
                newer = err == GZ_RMSG_E_UNKNOWN_EVEN;
                if (take_keys(e, m.scope, NULL, 0, pp)) current = same(g[6].v, e->work_ckey, 33);
            }
            if (!current) {
                drop_keys(e);
                *pending_proposal = NULL;
                return refuse_id(e, id);                                             /* RULE:OLD_EPOCH_REFUSED */
            }
            /* A round's first round_started comes with its proposal: without one, this is a later tier of
             * a round that has left memory or is refused. With one, the round is taken up unless it is
             * among the identifiers held exactly: a hit of the filter alone, which may be false, never
             * drops a saved round (review B, B10). */
            if (known_exactly(e, id)) { drop_keys(e); *pending_proposal = NULL; return 1; }   /* RULE:REPLAY_EXACT */
            if (!same(m.round_id, id, 32)) { drop_keys(e); return 0; }
            why = load_round(e, &e->pending, &m, *pending_proposal, *pending_len, NULL, 1);
            drop_keys(e);
            if (why != GZ_SIGN_WHY_NONE || !same(e->pending.id, id, 32)) {
                memset(&e->pending, 0, sizeof e->pending);
                *pending_proposal = NULL;
                /* The saved bytes were a valid proposal when saved: any other refusal is damage.
                 * A builder that no longer rebuilds it (the lobby's records changed, or are gone):
                 * refused, never resumed. So is one with a record this software does not know: newer
                 * software's, whose factory the node locks down (journal.md 9.4). */
                return why == GZ_SIGN_WHY_BUILD || why == GZ_SIGN_WHY_IGNORE || newer ||               /* RULE:REPLAY_NEWER */
                       (e->cfg.damaged && e->cfg.damaged(e->cfg.hook_ctx, m.scope, m.records, m.records_len, id) == 1)   /* RULE:DAMAGED_READ */
                           ? refuse_id(e, id) : 0;
            }
            *pending_proposal = NULL;
            if (!(r = adopt(e, 1))) return 0;
            r->proposal_saved = 1;
            if (e->cfg.host) e->attempts++;
            /* As when it ran (member_propose): a new round left an older attempt of its check with partial
             * signatures out Unfinished, which no record says (review B, B5; P4.3 item 2). */
            for (int i = 0; !e->cfg.host && i < GZ_SIGN_MAX_ROUNDS; i++) {
                gz_sign_round_t *o = &e->rounds[i];
                if (o->state == GZ_SIGN_ROUND_ACTIVE && o->ever_partial && older_attempt(o, r)) { o->state = GZ_SIGN_ROUND_UNFINISHED; o->why = GZ_SIGN_WHY_SUPERSEDED; }   /* RULE:REPLAY_SUPERSEDES */
            }
        }
        if (t >= r->def.n_tiers || be32(g[1].v + 32) != r->def.funding_vout || !same(g[1].v, r->def.funding_txid, 32)) return 0;
        /* exactly this party's items of the tier */
        if (g[5].len / 4 != count_items(r, r->me, t)) return 0;
        r->tier = t; r->tier_state[t] = GZ_SIGN_TIER_NONCES;
        return 1;
    }
    case GZ_SIGN_REC_EXPOSURE: {
        if (e->cfg.host || gz_rmsg_fields(b, len, T_EXPOSURE, NFIELDS(T_EXPOSURE), g, NULL) != GZ_RMSG_OK) return 0;
        {   /* C7: whatever epoch it was made in; none lost silently. With its funding's first inputs (H11). */
            int is_close = exposure_is_close(g[3].v, g[3].len, g[2].v);
            int k = is_close ? 0 : gz_sign_tx_inputs(g[3].v, g[3].len, fin, GZ_SIGN_FUND_INPUTS_KEPT);
            (void)add_exposure(e, g[2].v, be32(g[2].v + 32), g[4].v, g[0].v, (const uint8_t (*)[36])fin, k > 0 ? (uint8_t)k : 0,
                               is_close ? GZ_SIGN_PURPOSE_CLOSE : GZ_SIGN_PURPOSE_CREATION);   /* RULE:REPLAY_IS_CLOSE */
        }
        {
            uint64_t at = 0;
            for (int k = 0; k < 8; k++) at = at << 8 | g[6].v[k];
            exposure_meta(e, g[0].v, g[7].v + 6, at);               /* the saved round_partial_sigs' scope */
            if (at > e->keep_now) e->keep_now = at;                 /* the keep clock never goes back across a start */
        }
        r = find(e, g[0].v);
        if (!r) {
            /* Partial signatures out for a round this start does not hold (an earlier epoch, one the builder
             * no longer rebuilds): Unfinished, so that gz_sign_resolve and the unfinished deadline reach it. */
            gz_sign_exposed_t *x = exposed_of(e, g[0].v);
            if (x && x->state == GZ_SIGN_ROUND_FREE) x->state = GZ_SIGN_ROUND_UNFINISHED;   /* RULE:REPLAY_UNHELD_UNFINISHED */
            return is_known(e, g[0].v);
        }
        t = g[1].v[0];
        if (t >= r->def.n_tiers || g[7].len > sizeof r->partials_msg[t] || !same(g[4].v, r->def.tree_digest, 32) ||
            !saved_msg(e, r, g[7].v, g[7].len, GZ_SIGN_MSG_PARTIALS, r->me, &m) || m.tier != t) return 0;
        r->tier_state[t] = GZ_SIGN_TIER_SIGNED; r->ever_partial = 1; r->tier = t;
        r->sg_rebuilt = 1;                            /* its partials came from a signer before this start; RULE:REBUILT_FLAG */
        memcpy(r->partials_msg[t], g[7].v, g[7].len); r->partials_len[t] = (uint32_t)g[7].len;
        return 1;
    }
    case GZ_SIGN_REC_ROUND_SIGNED: {
        uint32_t want = 0;
        if (gz_rmsg_fields(b, len, T_SIGNED, NFIELDS(T_SIGNED), g, NULL) != GZ_RMSG_OK) return 0;
        r = find(e, g[0].v);
        if (!r) return is_known(e, g[0].v);
        t = g[1].v[0];
        if (t >= r->def.n_tiers || g[3].present == e->cfg.host) return 0;      /* a member's carries its result, a host's none */
        for (int i = 0; i < r->def.n_items; i++) want += r->def.items[i].tier == t && (e->cfg.host || pos_of(&r->def.items[i], r->me) >= 0);
        if (g[2].len / 68 != want) return 0;
        if (!e->cfg.host) {
            if (g[3].len > sizeof r->result_msg[t] || !saved_msg(e, r, g[3].v, g[3].len, GZ_SIGN_MSG_RESULT, 0, &m) || m.tier != t ||
                !check_result(e, r, &m, 1)) return 0;
            memcpy(r->result_msg[t], g[3].v, g[3].len); r->result_len[t] = (uint32_t)g[3].len;
        }
        /* every final judged again from its transaction's bytes */
        for (size_t k = 0; k < g[2].len / 68; k++) {
            const uint8_t *q = g[2].v + 68 * k;
            uint32_t i = be32(q);
            if (i >= r->def.n_items || r->def.items[i].tier != t || (e->cfg.host && r->have_final[i])) return 0;
            n = gz_sign_tx_attach(gz_sign_item_tx(&r->def, (uint16_t)i), r->def.items[i].tx_len, q + 4, e->work_tx, sizeof e->work_tx);
            if (!n || !gz_sign_tx_verify(e->cfg.ctx, e->work_tx, n, r->def.items[i].spent_amount, r->def.items[i].spent_script)) return 0;
            if (!e->cfg.host && !same(r->final_sig[i], q + 4, 64)) return 0;
            memcpy(r->final_sig[i], q + 4, 64);
            r->have_final[i] = 1;
        }
        r->tier_state[t] = GZ_SIGN_TIER_DONE; r->tier = t;
        /* As when it ran (member_result): a verified result makes a round run again that a newer
         * proposal or a deadline had left Unfinished, so that it can still ack (review B's confirmation, N2). */
        if (!e->cfg.host && r->state == GZ_SIGN_ROUND_UNFINISHED) r->state = GZ_SIGN_ROUND_ACTIVE;   /* RULE:REPLAY_REVIVES */
        if (!e->cfg.host && r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) r->state = GZ_SIGN_ROUND_COMPLETE;   /* held, as at its result */   /* RULE:REPLAY_HELD */
        return 1;
    }
    case GZ_SIGN_REC_ROUND_COMPLETED:
        if (gz_rmsg_fields(b, len, T_COMPLETED, NFIELDS(T_COMPLETED), g, NULL) != GZ_RMSG_OK) return 0;
        r = find(e, g[0].v);
        if (!r) {
            /* A round this start does not hold whose ack was saved: Complete, as it was (the host may fund it),
             * never Unfinished and so Abandoned an hour later (review A of PR 81). */
            gz_sign_exposed_t *x = e->cfg.host ? NULL : evicted(e, g[0].v);
            if (g[5].present && (e->cfg.host || g[5].v[0] >= GZ_TREE_MAX_DEPTH)) return 0;   /* round 4, L6: never a host's */
            if (x && x->state == GZ_SIGN_ROUND_UNFINISHED && g[2].present && g[3].present) {
                x->state = GZ_SIGN_ROUND_COMPLETE;                                    /* RULE:REPLAY_UNHELD_COMPLETE */
                x->ack_tip = be32(g[3].v);
                x->has_ack_depth = g[5].present;
                x->ack_depth = g[5].present ? g[5].v[0] : 0;
            }
            return is_known(e, g[0].v);
        }
        if (g[2].present == e->cfg.host || g[3].present == e->cfg.host) return 0;   /* a member's carries its ack and tip */
        if (!saved_msg(e, r, g[1].v, g[1].len, GZ_SIGN_MSG_COMPLETE, 0, &m)) return 0;
        for (int k = 0; k < r->def.n_tiers; k++) if (r->tier_state[k] != GZ_SIGN_TIER_DONE && count_items(r, r->me, k)) return 0;
        memcpy(r->complete_msg, g[1].v, g[1].len); r->complete_len = (uint32_t)g[1].len;
        if (!e->cfg.host) {
            if (!saved_msg(e, r, g[2].v, g[2].len, GZ_SIGN_MSG_ACK, r->me, &m)) return 0;
            memcpy(r->tail_msg, g[2].v, g[2].len); r->tail_len = (uint32_t)g[2].len;
            r->ack_tip = be32(g[3].v);
            if (g[5].present && g[5].v[0] >= GZ_TREE_MAX_DEPTH) return 0;
            r->has_ack_depth = g[5].present;                                          /* RULE:ACK_DEPTH_LOADED */
            r->ack_depth = g[5].present ? g[5].v[0] : 0;
            /* the host gave this acked attempt up: its signed abort, saved (member_gave_up) */
            if (g[4].present) {
                if (!saved_msg(e, r, g[4].v, g[4].len, GZ_SIGN_MSG_ABORT, 0, &m)) return 0;
                r->host_gave_up = 1;
            }
        } else if (g[4].present || g[5].present) return 0;
        for (int k = 0; k < r->def.n_tiers; k++) r->tier_state[k] = GZ_SIGN_TIER_DONE;   /* an ack is made only with every tier done */
        r->state = e->cfg.host && r->def.purpose == GZ_SIGN_PURPOSE_CLOSE ? GZ_SIGN_ROUND_DONE : GZ_SIGN_ROUND_COMPLETE;   /* a close waits on no ack */   /* RULE:CLOSE_HOST_REPLAY_DONE */
        return 1;
    case GZ_SIGN_REC_ACK_RECEIVED: {
        uint8_t j = 0;
        if (!e->cfg.host || gz_rmsg_fields(b, len, T_ACK, NFIELDS(T_ACK), g, NULL) != GZ_RMSG_OK) return 0;
        r = find(e, g[0].v);
        if (!r) return is_known(e, g[0].v);
        for (uint8_t q = 1; q < r->def.n_participants; q++)
            if (same(r->def.participants[q].contribution_key, g[1].v, 33)) j = q;
        if (!j || !saved_msg(e, r, g[2].v, g[2].len, GZ_SIGN_MSG_ACK, j, &m)) return 0;
        gz_pset_add(&r->acked, j);
        return 1;
    }
    case GZ_SIGN_REC_ROUND_ENDED: {
        uint8_t outcome;
        gz_sign_exposed_t *x;
        if (gz_rmsg_fields(b, len, T_ENDED, NFIELDS(T_ENDED), g, NULL) != GZ_RMSG_OK) return 0;
        r = find(e, g[0].v);
        if (!r && !e->cfg.host && (x = evicted(e, g[0].v)) != NULL) {     /* resolved after it left memory (F3) */
            outcome = g[1].v[0];
            if (outcome == GZ_SIGN_END_LIVE) x->state = GZ_SIGN_ROUND_LIVE;
            else if (outcome == GZ_SIGN_END_DEAD) drop_exposure(e, g[0].v);   /* C4(d): the only end that drops one */
            else if (outcome == GZ_SIGN_END_NOT_LIVE) x->state = GZ_SIGN_ROUND_NOT_LIVE;           /* RULE:REPLAY_NOT_LIVE_KEPT */
            else if (outcome == GZ_SIGN_END_ABANDONED) x->state = GZ_SIGN_ROUND_ABANDONED;
            else return 0;
            return 1;
        }
        if (!r) return is_known(e, g[0].v);
        outcome = g[1].v[0];
        r->why = g[4].v[0];
        if (e->cfg.host) {
            /* the pre-2b u32 is read as participants 0 .. 31 (SIGNING-64.md 7.6) */
            if (outcome != GZ_SIGN_END_FAILED || !g[3].present || !gz_pset_get(&r->blamed, g[3].v, g[3].len)) return 0;   /* RULE:ENDED_BLAMED_SET */
            if (!within_round(&r->blamed, r->def.n_participants)) return 0;   /* RULE:ENDED_BLAMED_IN_ROUND (review A of #268, L-1) */
            r->state = GZ_SIGN_ROUND_FAILED;
            return 1;
        }
        switch (outcome) {
        case GZ_SIGN_END_ABORTED:
            /* The abort it sent; none if the key hook gave no key to sign one with (it sent none). */
            if (g[5].present && (g[5].len > sizeof r->tail_msg || !saved_msg(e, r, g[5].v, g[5].len, GZ_SIGN_MSG_ABORT, r->me, &m))) return 0;
            if (g[5].present) { memcpy(r->tail_msg, g[5].v, g[5].len); r->tail_len = (uint32_t)g[5].len; }
            r->state = GZ_SIGN_ROUND_ABORTED;
            return 1;
        case GZ_SIGN_END_ABANDONED: r->state = GZ_SIGN_ROUND_ABANDONED; return 1;
        case GZ_SIGN_END_DEAD: r->state = GZ_SIGN_ROUND_DEAD; drop_exposure(e, r->id); return 1;
        case GZ_SIGN_END_LIVE: r->state = GZ_SIGN_ROUND_LIVE; return 1;
        case GZ_SIGN_END_NOT_LIVE: r->state = GZ_SIGN_ROUND_NOT_LIVE; return 1;   /* RULE:REPLAY_NOT_LIVE_HELD: its record stays (C7) */
        default: return 0;
        }
    }
    case GZ_SIGN_REC_EXPOSURE_ARCHIVED: {
        /* safety-rule.md C7 "Watch budget": the attempts a drop archived. One this start holds no entry of (Dead
         * since, or a held round of which nothing was saved) is passed over. */
        gz_sign_exposed_t *x;
        if (e->cfg.host || gz_rmsg_fields(b, len, T_ARCHIVED, NFIELDS(T_ARCHIVED), g, NULL) != GZ_RMSG_OK) return 0;
        for (n = 0; n < g[1].len / 32; n++)
            if ((x = exposed_of(e, g[1].v + 32 * n)) != NULL && x->has_scope && same(x->scope, g[0].v, 32)) x->archived = 1;
        return 1;
    }
    default:
        return 0;
    }
}

gz_status_t gz_sign_load_begin(gz_sign_t *e)
{
    if (!e) return GZ_ERR_ARGUMENT;
    reset_rounds(e);
    e->failed = 1;                                  /* until this start has succeeded */
    return GZ_OK;
}

/* One record of the Round area. A round_proposal waits (copied) for the round_started of its batch. */
gz_status_t gz_sign_load(gz_sign_t *e, const gz_record_t *rec, gz_batch_id_t at)
{
    const uint8_t *p;
    size_t plen;
    if (!e || !rec) return GZ_ERR_ARGUMENT;
    if ((rec->type >> 16) != GZ_SIGN_REC_AREA) return fail_engine(e, GZ_ERR_CORRUPT);
    /* A proposal without its round_started: the batch ended before it. */
    if ((e->load_have_prop || e->load_bad_prop) && (at.incarnation != e->load_batch.incarnation || at.sequence != e->load_batch.sequence))
        return fail_engine(e, GZ_ERR_CORRUPT);
    p = e->load_have_prop ? e->load_prop : NULL;
    plen = e->load_have_prop ? e->load_prop_len : 0;
    if (!replay(e, rec, &p, &plen)) return fail_engine(e, GZ_ERR_CORRUPT);
    if (!p) { e->load_have_prop = 0; if (e->load_bad_prop) e->load_batch = at; return GZ_OK; }
    if (p != e->load_prop) {
        if (plen > sizeof e->load_prop) return fail_engine(e, GZ_ERR_CORRUPT);
        memcpy(e->load_prop, p, plen);
        e->load_prop_len = plen;
    }
    e->load_have_prop = 1;
    e->load_batch = at;
    return GZ_OK;
}

/* OF-6 (d2-open.md 6.1): the one place a host's running attempt is taken up again after a start, K-H3: the journal
 * holds the whole result, nothing of its last tier was released, and every member's commitment 0 is saved. */
static int host_resumes(gz_sign_t *e, const gz_sign_round_t *r)
{
    if (!r->def.design2 || r->def.purpose == GZ_SIGN_PURPOSE_CLOSE || r->complete_len || r->tier + 1 != r->def.n_tiers) return 0;
    for (int i = 0; i < r->def.n_items; i++) if (!r->have_final[i]) return 0;               /* RULE:D2_RESUME_WHOLE */
    return e->cfg.commit0_saved && e->cfg.commit0_saved(e->cfg.hook_ctx, r) == 1;            /* RULE:D2_RESUME_COMMIT0 */
}

/* What is left open after the load, one round a call: no secret nonce survived, so a member answers per
 * item (S2); a host fails each unfinished attempt (H13), but for one at K-H3 (host_resumes). Then the timer. */
gz_status_t gz_sign_resume(gz_sign_t *e, gz_action_list_t *out, int *more)
{
    size_t count, used;
    emit_t em;
    if (!e || !out || !more) return GZ_ERR_ARGUMENT;
    if (e->load_have_prop || e->load_bad_prop) return fail_engine(e, GZ_ERR_CORRUPT);    /* a proposal without its round_started */
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    *more = 0;
    /* First the round_ended (abandoned) of each exposure gz_sign_drop_scope abandoned, one a call. */
    for (size_t k = 0; k < e->n_exposures; k++)
        if (e->exposed[k].save_abandoned) {
            e->exposed[k].save_abandoned = 0;
            save_ended_of(e, e->exposed[k].round_id, 0, GZ_SIGN_WHY_STALE_EPOCH, NULL, 0, GZ_SIGN_END_ABANDONED,
                          gz_sign_reason(GZ_SIGN_WHY_STALE_EPOCH, 0), &em);                 /* RULE:STALE_ABANDON_SAVED */
            *more = 1;
            break;
        }
    /* Only the rounds the load found: an attempt the retry hook begins in this resume is new, and runs. */
    if (!e->resume_at) e->resume_seq = e->next_seq;
    while (!*more && e->resume_at < GZ_SIGN_MAX_ROUNDS) {
        gz_sign_round_t *r = &e->rounds[e->resume_at++];
        size_t before = out->count;
        if (r->state == GZ_SIGN_ROUND_FREE || r->seq > e->resume_seq) continue;            /* RULE:RESUME_LOADED_ONLY */
        if (e->cfg.host) {
            if (r->state == GZ_SIGN_ROUND_ACTIVE && host_resumes(e, r)) {                    /* RULE:D2_RESUME_AT_KH3 */
                r->tier_state[r->tier] = GZ_SIGN_TIER_SIGNED;
                r->result_saved = 1;
                r->resumed = 1;   /* every commitment 0 is on record: one missing now is this host's own doing */
                r->ticks = 0;
            } else if (r->state == GZ_SIGN_ROUND_ACTIVE) host_fail(e, r, none(), GZ_SIGN_WHY_HOST_RESTART, &em);   /* H13 */
            else if (r->state == GZ_SIGN_ROUND_COMPLETE && all_acked(r)) r->state = GZ_SIGN_ROUND_DONE;
            /* The host pushes nothing else at start: members ask (contract v2 section 3). */
        } else if (r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[r->tier] == GZ_SIGN_TIER_NONCES) {
            member_fail(e, r, GZ_SIGN_WHY_RESTARTED, &em);                                          /* RULE:RESTART_ANSWERS_ABORT */
        } else if (r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[r->tier] == GZ_SIGN_TIER_DONE && r->tier + 1 < r->def.n_tiers) {
            member_begin_tier(e, r, (uint8_t)(r->tier + 1), &em);
        } else {
            member_resend(e, r, &em);
        }
        if (em.st != GZ_OK) break;
        if (out->count != before) { *more = 1; break; }   /* one round's actions a call */
    }
    if (em.st == GZ_OK && !*more) { e->timer_on = 0; arm_timer(e, &em); }   /* a start: no timer is set yet */
    /* A start that fails leaves no secret behind: it may have begun a member's next tier, with new
     * secret nonces, before the list ran out (review B, B11). */
    if (em.st != GZ_OK) { out->count = count; out->used = used; *more = 0; return fail_engine(e, em.st); }   /* RULE:FAILED_START_WIPES */
    if (!*more) e->failed = 0;
    drop_keys(e);
    return GZ_OK;
}

gz_status_t gz_sign_start(gz_sign_t *e, const gz_storage_reader_t *storage, gz_action_list_t *out, int *more)
{
    gz_stored_batch_t batch;
    gz_status_t st;
    if (!e || !storage || !storage->next || !storage->rewind || !out || !more) return GZ_ERR_ARGUMENT;
    gz_sign_load_begin(e);
    storage->rewind(storage->ctx);
    while (storage->next(storage->ctx, &batch))
        for (size_t i = 0; i < batch.n_records; i++) {
            /* Only this engine's area: the node's own records (journal.md 9, key_epoch, restored, guard)
             * and other engines' records are theirs to read. */
            if ((batch.records[i].type >> 16) != GZ_SIGN_REC_AREA) continue;
            if ((st = gz_sign_load(e, &batch.records[i], batch.id)) != GZ_OK) return st;
        }
    do {
        if ((st = gz_sign_resume(e, out, more)) != GZ_OK) return st;
    } while (*more);
    return GZ_OK;
}

/* ---- the public calls ---- */

gz_status_t gz_sign_init(gz_sign_t *e, const gz_sign_config_t *cfg, const gz_ports_t *ports, uint64_t incarnation)
{
    const gz_sign_signer_t *sp = cfg ? &cfg->signer : NULL;
    int port = sp && sp->open, any = sp && (sp->pubs || sp->sign_msg || sp->open || sp->nonce || sp->partial || sp->final || sp->close);
    if (!e || !cfg || !ports || !cfg->ctx || !cfg->build || !ports->random.fill || !cfg->tick_ms) return GZ_ERR_ARGUMENT;
    /* The signer port whole, or none and the key hook (signing.h); routing by purpose only with both. */
    if (port ? !(sp->pubs && sp->sign_msg && sp->nonce && sp->partial && sp->final && sp->close)   /* RULE:PORT_WHOLE */
             : (any || !cfg->keys))
        return GZ_ERR_ARGUMENT;
    if (cfg->close_on_keys && !(port && cfg->keys)) return GZ_ERR_ARGUMENT;          /* RULE:ROUTE_NEEDS_BOTH */
    if (cfg->rebuilt_ack_on_keys && !cfg->close_on_keys) return GZ_ERR_ARGUMENT;     /* RULE:ROUTE_ACK_NEEDS_BOTH */
    memset(e, 0, sizeof *e);
    e->cfg = *cfg;
    e->ports = *ports;
    e->incarnation = incarnation;
    e->failed = 0;                                  /* fresh: nothing to rebuild yet */
    return GZ_OK;
}

/* The tick (composite-node.md 8.3, R3): every round counts it; then at most one round's deadline action
 * and one round's resends, each found round-robin from where the last tick stopped, so that a step stays
 * bounded whatever the number of rounds. The rest wait for the next tick. */
/* The unfinished deadline of a member's round: its ticks in this run, or the time since its exposure record
 * was saved on the keep clock, which a start does not set back (review A of PR 81, M1). */
static int unfinished_due(gz_sign_t *e, uint32_t ticks, const uint8_t round_id[32])
{
    const gz_sign_exposed_t *x = NULL;
    uint64_t now;
    if (!e->cfg.unfinished_ticks) return 0;
    if (ticks >= e->cfg.unfinished_ticks) return 1;
    for (size_t i = 0; i < e->n_exposures && !x; i++)
        if (same(e->exposed[i].round_id, round_id, 32)) x = &e->exposed[i];
    if (!x || !x->has_scope || !x->since_ms) return 0;
    now = keep_clock(e);
    return now > x->since_ms && now - x->since_ms >= (uint64_t)e->cfg.unfinished_ticks * e->cfg.tick_ms;   /* RULE:UNFINISHED_SAVED_TIME */
}

/* C11's funding deadline for a member (review B of PR 81, B-1): a Complete round, in memory or not, whose
 * funding has not been resolved once a tip is past its ack tip plus funding_deadline_blocks (C11: the
 * deadline block itself may still bury it; B-6) is
 * Abandoned and saved so; a funding seen buried later still makes it Live (gz_sign_resolve). A few in a
 * step, so that their records fit one step's actions. */
static void funding_deadline(gz_sign_t *e, uint32_t tip, emit_t *em)
{
    int ended = 0;
    if (e->cfg.host || !e->cfg.funding_deadline_blocks) return;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS && ended < GZ_SIGN_MAX_ROUNDS && em->st == GZ_OK; i++) {
        gz_sign_round_t *r = &e->rounds[i];
        if (r->state != GZ_SIGN_ROUND_COMPLETE || !r->ack_tip ||
            (uint64_t)tip <= (uint64_t)r->ack_tip + e->cfg.funding_deadline_blocks) continue;   /* RULE:FUNDING_DEADLINE_PAST */
        wipe_secrets(e, r);
        save_ended(e, r, GZ_SIGN_END_ABANDONED, 0, em);
        r->state = GZ_SIGN_ROUND_ABANDONED;                                          /* RULE:FUNDING_DEADLINE_HELD */
        ended++;
    }
    for (size_t i = 0; i < e->n_exposures && ended < GZ_SIGN_MAX_ROUNDS && em->st == GZ_OK; i++) {
        gz_sign_exposed_t *x = &e->exposed[i];
        if (x->state != GZ_SIGN_ROUND_COMPLETE || !x->ack_tip ||
            (uint64_t)tip <= (uint64_t)x->ack_tip + e->cfg.funding_deadline_blocks) continue;   /* RULE:FUNDING_DEADLINE_PAST_EVICTED */
        save_ended_of(e, x->round_id, 0, x->why, NULL, 0, GZ_SIGN_END_ABANDONED, 0, em);
        x->state = GZ_SIGN_ROUND_ABANDONED;                                          /* RULE:FUNDING_DEADLINE_EVICTED */
        ended++;
    }
}

static void tick(gz_sign_t *e, emit_t *em)
{
    uint64_t now = e->ports.clock.now_ms ? e->ports.clock.now_ms(e->ports.clock.ctx) : 0;
    int acted = 0, resent = 0;
    uint32_t start = e->rr % GZ_SIGN_MAX_ROUNDS;
    e->tick++;
    e->timer_on = 0;                                /* it has fired */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        gz_sign_round_t *r = &e->rounds[i];
        if (r->state != GZ_SIGN_ROUND_FREE) r->ticks++;
    }
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS && em->st == GZ_OK; k++) {
        gz_sign_round_t *r = &e->rounds[(start + (uint32_t)k) % GZ_SIGN_MAX_ROUNDS];
        int resend_due;
        if (r->state == GZ_SIGN_ROUND_FREE) continue;
        resend_due = e->cfg.resend_ticks && r->ticks % e->cfg.resend_ticks == 0;
        if (e->cfg.host) {
            if (!acted && host_waiting_release(r) && host_may_release(e, r)) {
                host_combine(e, r, 1, em);
                acted = 1; e->rr = start + (uint32_t)k + 1; continue;
            }
            if (!acted && host_tick_due(e, r, now, 1, em)) { acted = 1; e->rr = start + (uint32_t)k + 1; continue; }
            if (!resent && resend_due && !host_tick_due(e, r, now, 0, em)) { host_tick_resend(e, r, em); resent = 1; }
            continue;
        }
        /* The nonce step: the proposal's nonces_due_ms and a whole step timeout more, so later than the
         * host's own deadline: an honest member never gives up before the host does (N1, N1b, R1). */
        if (!acted && r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[r->tier] == GZ_SIGN_TIER_NONCES && r->ticks >= r->nonce_ticks) {
            member_fail(e, r, GZ_SIGN_WHY_DEADLINE, em);
            acted = 1; e->rr = start + (uint32_t)k + 1;
        } else if (!acted && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial && r->tier_state[r->tier] != GZ_SIGN_TIER_NONCES &&
                   r->ticks >= e->cfg.deadline_ticks) {
            /* the result has not come within the step timeout: Unfinished (spec section 6, step 8), and the
             * lobby hears of it (Retry, 9.3). Not in a later tier's nonce step, which has its margin (N1). */
            report(e, GZ_SIGN_OUTCOME_RETRY, r, 1, em);
            r->state = GZ_SIGN_ROUND_UNFINISHED; r->why = GZ_SIGN_WHY_DEADLINE; r->ticks = 0;
            member_resend(e, r, em);
            acted = 1; e->rr = start + (uint32_t)k + 1;
        } else if (!acted && r->state == GZ_SIGN_ROUND_UNFINISHED && r->def.purpose != GZ_SIGN_PURPOSE_CLOSE &&   /* RULE:CLOSE_NOT_ABANDONED */
                   unfinished_due(e, r->ticks, r->id)) {
            /* a creation round with nothing to exit: Abandoned (spec section 7) */
            r->state = GZ_SIGN_ROUND_ABANDONED;                                          /* RULE:UNFINISHED_ABANDONED */
            save_ended(e, r, GZ_SIGN_END_ABANDONED, gz_sign_reason(r->why, 0), em);
            acted = 1; e->rr = start + (uint32_t)k + 1;
        } else if (!resent && resend_due) {
            member_resend(e, r, em);
            resent = 1;
        }
    }
    /* The unfinished deadline of the rounds that have left memory (review B, B5): a few in a tick, so
     * that their records always fit one step's actions, whatever a start found. Saves only. */
    for (size_t i = 0, ended = 0; !e->cfg.host && e->cfg.unfinished_ticks && i < e->n_exposures; i++) {
        gz_sign_exposed_t *x = &e->exposed[i];
        if (x->state != GZ_SIGN_ROUND_UNFINISHED || x->purpose == GZ_SIGN_PURPOSE_CLOSE) continue;   /* RULE:CLOSE_NOT_ABANDONED_EXPOSED */
        if (x->ticks < e->cfg.unfinished_ticks) x->ticks++;
        if (!unfinished_due(e, x->ticks, x->round_id) || ended == GZ_SIGN_MAX_ROUNDS) continue;
        x->state = GZ_SIGN_ROUND_ABANDONED;                                          /* RULE:EVICTED_ABANDONED */
        save_ended_of(e, x->round_id, 0, x->why, NULL, 0, GZ_SIGN_END_ABANDONED, gz_sign_reason(x->why, 0), em);
        ended++;
    }
    arm_timer(e, em);
}

/* A received message as its whole envelope in the work area: its header (protocol, kind, scope), then
 * its records. 0 if it cannot be one (too long for any round message). */
static size_t envelope_of(gz_sign_t *e, const gz_event_t *ev)
{
    size_t len = ev->u.message.records.len;
    if (!ev->u.message.records.data || len > sizeof e->work_env - GZ_RMSG_HEADER) return 0;
    if (!gz_rmsg_header(e->work_env, sizeof e->work_env, ev->u.message.kind, ev->u.message.scope)) return 0;
    memcpy(e->work_env + GZ_RMSG_HEADER, ev->u.message.records.data, len);
    return GZ_RMSG_HEADER + len;
}

gz_status_t gz_sign_handle(gz_sign_t *e, const gz_event_t *ev, gz_action_list_t *out)
{
    size_t count, used;
    emit_t em;
    gz_sign_msg_t m;
    if (!e || !ev || !out) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    if (ev->kind == GZ_EVENT_MESSAGE_RECEIVED) {
        const uint8_t *b = e->work_env;
        size_t len = envelope_of(e, ev);
        if (!len || !gz_sign_decode(b, len, &m)) e->counters[GZ_SIGN_COUNT_REJECTED]++;   /* RULE:DECODE_FIRST */
        else if (e->cfg.host) host_message(e, &ev->u.message.link, &m, &em);
        else member_message(e, &ev->u.message.link, &m, b, len, &em);
    } else if (ev->kind == GZ_EVENT_TIMER_FIRED && ev->u.timer.timer_id == TIMER_ID) {
        tick(e, &em);
    } else if (ev->kind == GZ_EVENT_CHAIN && !e->cfg.host &&
               (ev->u.chain.kind == GZ_CHAIN_NEW_TIP || ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED)) {
        funding_deadline(e, ev->u.chain.height, &em);
    } else if (ev->kind == GZ_EVENT_PEER_CONNECTED && !e->cfg.host) {
        /* The reconnect step (contract v2 node rule 6) for every round held on this link. */
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
            if (e->rounds[i].state != GZ_SIGN_ROUND_FREE && is_link_of(&e->rounds[i], 0, &ev->u.peer.link))
                member_resend(e, &e->rounds[i], &em);
    }
    arm_timer(e, &em);                                 /* a member's first round */
    drop_keys(e);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    return GZ_OK;
}

gz_status_t gz_sign_begin(gz_sign_t *e, const gz_sign_begin_t *b, gz_action_list_t *out)
{
    size_t count, used;
    emit_t em;
    gz_status_t st;
    if (!e || !out || !b || !b->scope || !b->check_id || !b->p || !e->cfg.host) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    st = host_begin(e, b, &em);
    drop_keys(e);
    if (st == GZ_ERR_REFUSED && em.st == GZ_OK) {
        /* Refused before anything changed or was appended: the outcome Failed (composite-node.md 8.1). */
        memset(&e->pending, 0, sizeof e->pending);
        out->count = count; out->used = used;
        e->counters[GZ_SIGN_COUNT_REJECTED]++;
        report_of(e, GZ_SIGN_OUTCOME_FAILED, b->scope, b->check_id, b->attempt, NULL, 0, &em);   /* RULE:BEGIN_REFUSAL_OUTCOME */
        st = GZ_OK;
    } else if (st == GZ_OK) {
        arm_timer(e, &em);                             /* the host's first round */
    }
    if (st != GZ_OK || em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, st != GZ_OK ? st : em.st); }
    return GZ_OK;
}

/* The scope's Active round, or NULL. */
static gz_sign_round_t *active_in(gz_sign_t *e, const uint8_t scope[32])
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if ((e->rounds[i].state == GZ_SIGN_ROUND_ACTIVE || (e->cfg.host && e->rounds[i].state == GZ_SIGN_ROUND_COMPLETE)) &&
            same(e->rounds[i].def.outer_digest, scope, 32)) return &e->rounds[i];
    return NULL;
}

gz_status_t gz_sign_cancel(gz_sign_t *e, const uint8_t scope[32], gz_action_list_t *out)
{
    size_t count, used;
    emit_t em;
    gz_sign_round_t *r;
    if (!e || !scope || !out) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    if (e->cfg.host) {
        /* A cancel never leaves a round running (A9): failed, no outcome (the lobby ended), then aborts. */
        if ((r = active_in(e, scope)) != NULL) host_fail_as(e, r, none(), GZ_SIGN_WHY_CANCELLED, 0, &em);   /* RULE:CANCEL_FAILS_ROUND */
    } else {
        /* The member erases its secret nonces under the scope; its records stay, and a round with
         * partial signatures out stays unresolved. */
        for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
            if (e->rounds[i].state != GZ_SIGN_ROUND_FREE && same(e->rounds[i].def.outer_digest, scope, 32)) {
                wipe_failed(e, &e->rounds[i]);                                          /* RULE:CANCEL_WIPES */
                e->rounds[i].nonces_len = 0;
                e->rounds[i].reported = 1;   /* the lobby has ended: nothing more to tell it */
            }
    }
    drop_keys(e);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    return GZ_OK;
}

gz_status_t gz_sign_member_left(gz_sign_t *e, const uint8_t scope[32], const uint8_t ckey[33], gz_action_list_t *out)
{
    size_t count, used;
    emit_t em;
    gz_sign_round_t *r;
    gz_pset_t owes;
    uint8_t j = 0;
    if (!e || !scope || !ckey || !out) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    if (!e->cfg.host || !(r = active_in(e, scope)) || r->state != GZ_SIGN_ROUND_ACTIVE) return GZ_OK;
    for (uint8_t q = 1; q < r->def.n_participants; q++)
        if (same(r->def.participants[q].contribution_key, ckey, 33)) j = q;
    if (!j) return GZ_OK;
    /* It still owes nonces or partial signatures in the tier under way: silent at once (R7). */
    owes = members_missing(r, r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED);
    if (!gz_pset_has(&owes, j)) return GZ_OK;                                             /* RULE:LEFT_ONLY_WHILE_OWING */
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    host_fail(e, r, gz_pset_one(j), GZ_SIGN_WHY_MEMBER_LEFT, &em);
    drop_keys(e);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    return GZ_OK;
}

gz_status_t gz_sign_commit0_stored(gz_sign_t *e, const uint8_t scope[32], gz_action_list_t *out)
{
    size_t count, used;
    emit_t em;
    gz_sign_round_t *r;
    if (!e || !scope || !out || !e->cfg.host) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    if (!(r = active_in(e, scope)) || !host_waiting_release(r) || !host_may_release(e, r)) return GZ_OK;
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    host_combine(e, r, 1, &em);
    drop_keys(e);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    return GZ_OK;
}

int gz_sign_waits_opening(const gz_sign_t *e, const gz_sign_round_t *r)
{
    return e && r && e->cfg.host && r->def.design2 && host_waiting_release(r);
}

void gz_sign_opening_step(gz_sign_t *e, const uint8_t round_id[32])
{
    gz_sign_round_t *r;
    if (!e || !round_id || !e->cfg.host || e->failed || !(r = find(e, round_id))) return;
    if (r->def.design2 && host_waiting_release(r)) r->ticks = 0;                          /* RULE:D2_OPENING_STEP */
}

gz_status_t gz_sign_opening_failed(gz_sign_t *e, const uint8_t round_id[32], uint8_t j, gz_action_list_t *out)
{
    size_t count, used, n;
    emit_t em;
    gz_sign_round_t *r;
    if (!e || !round_id || !out) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    if (!(r = find(e, round_id)) || !r->def.design2) return GZ_OK;
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    e->no_key = 0;
    if (e->cfg.host) {
        if (!host_waiting_release(r)) return GZ_OK;                                       /* RULE:D2_OPENING_FAILS_ALL */
        host_fail(e, r, j >= 1 && j < r->def.n_participants ? gz_pset_one(j) : none(), GZ_SIGN_WHY_OPENING, &em);
    } else {
        if (r->ack_refused || !r->ever_partial ||
            (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED))
            return GZ_OK;
        member_refuse_ack(e, r, GZ_SIGN_WHY_OPENING, &em);                                /* RULE:D2_OPENING_NO_ACK */
        n = build_abort(e, r, r->id, r->def.outer_digest, gz_sign_reason(GZ_SIGN_WHY_OPENING, 0), -1, 0, r->def.purpose,
                        e->scratch, sizeof e->scratch);
        send_host(&em, r, e->scratch, n);
    }
    drop_keys(e);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    return GZ_OK;
}

void gz_sign_forget_scope(gz_sign_t *e, const uint8_t scope[32])
{
    if (!e || !scope) return;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
        if (e->kept[k].used && same(e->kept[k].scope, scope, 32)) memset(&e->kept[k], 0, sizeof e->kept[k]);
}

/* An exposure made Abandoned because its seat's epoch was replaced (BD2): its deadline counts from now, and
 * a round_ended (abandoned, reason 12) is saved for it in the engine's resume, so that the state survives a
 * restart (review A of #115, M1). */
static void abandon_stale(gz_sign_exposed_t *x)
{
    x->state = GZ_SIGN_ROUND_ABANDONED;
    x->why = GZ_SIGN_WHY_STALE_EPOCH;
    x->ticks = 0;
    x->save_abandoned = 1;
}

void gz_sign_drop_scope(gz_sign_t *e, const uint8_t scope[32])
{
    if (!e || !scope || e->cfg.host) return;
    /* A held round of a stale scope is defence in depth: at a start, no key of a stale seat's epoch is given
     * while the journal loads (signslot.c, KEYS_LOAD_EPOCH), so S5 refuses its rounds and none is held here.
     * Its exposures are then the ones out of memory, which the second loop below takes. */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        gz_sign_round_t *r = &e->rounds[i];
        if (r->state == GZ_SIGN_ROUND_FREE || !same(r->def.outer_digest, scope, 32)) continue;
        /* A close (purpose 4) ends only by the chain, Closed or Dead (close.md 2, 6.5, R2): its exposure keeps its
         * state (a running one's as Unfinished), so a member with its partial signature out stays paused. */
        if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) {                                      /* RULE:CLOSE_STALE_KEEPS */
            keep_exposed_state(e, r);
            wipe_secrets(e, r);
            memset(r, 0, sizeof *r);
            continue;
        }
        /* An unresolved running round's exposure leaves with it as Abandoned (review B of #98): the
         * partials-out check, the unresolved-funding list and the funding deadline see a round that will
         * never end otherwise. A final state stays (Live, Dead, Aborted, Abandoned), and so does Complete:
         * its ack is out and the host may fund it, so C11's funding deadline still watches it (review A of
         * PR 81; reviews A and B of #115, M2 and L1). Never Free (held), which would read as settled for good
         * while an acked factory may still be funded (re-reviews of #137, round 3, Low 1). */
        if (r->state == GZ_SIGN_ROUND_ACTIVE || r->state == GZ_SIGN_ROUND_UNFINISHED) {      /* RULE:STALE_DROP_UNRESOLVED */
            for (size_t k = 0; k < e->n_exposures; k++)
                if (same(e->exposed[k].round_id, r->id, 32)) abandon_stale(&e->exposed[k]);   /* RULE:STALE_EXPOSURE_ABANDONED */
        } else {
            keep_exposed_state(e, r);                                                        /* RULE:STALE_KEEP_FINAL RULE:STALE_SCOPE_KEEPS_STATE */
        }
        wipe_secrets(e, r);                                                   /* RULE:STALE_SCOPE_DROPPED */
        memset(r, 0, sizeof *r);
    }
    /* An exposure of this scope whose round had already left memory unresolved and running: Abandoned too.
     * Complete stays (C11), as above; one with no scope known is not touched (fail closed); a close's stays. */
    for (size_t k = 0; k < e->n_exposures; k++)
        if (e->exposed[k].has_scope && same(e->exposed[k].scope, scope, 32) &&                /* RULE:STALE_GONE_SCOPE */
            e->exposed[k].purpose != GZ_SIGN_PURPOSE_CLOSE &&                                  /* RULE:CLOSE_STALE_GONE_KEEPS */
            (e->exposed[k].state == GZ_SIGN_ROUND_UNFINISHED || e->exposed[k].state == GZ_SIGN_ROUND_ACTIVE))
            abandon_stale(&e->exposed[k]);                                                   /* RULE:STALE_GONE_ABANDONED */
    gz_sign_forget_scope(e, scope);
}

void gz_sign_forget_kept_unless(gz_sign_t *e, int (*keep)(void *ctx, const uint8_t scope[32]), void *ctx)
{
    if (!e || !keep) return;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
        if (e->kept[k].used && !keep(ctx, e->kept[k].scope)) memset(&e->kept[k], 0, sizeof e->kept[k]);
}

/* A round's state that is not resolved, for gz_sign_partials_out. */
static int unresolved_state(uint8_t s)
{
    return s == GZ_SIGN_ROUND_ACTIVE || s == GZ_SIGN_ROUND_UNFINISHED || s == GZ_SIGN_ROUND_COMPLETE;   /* RULE:UNRESOLVED_STATES RULE:UNRESOLVED_ENDED */
}

int gz_sign_partials_out(const gz_sign_t *e, const uint8_t scope[32])
{
    if (!e || !scope) return GZ_SIGN_OUT_NONE;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &e->rounds[i];
        if (r->ever_partial && unresolved_state(r->state) && same(r->def.outer_digest, scope, 32)) return GZ_SIGN_OUT_THIS;   /* RULE:PARTIALS_OUT_HELD RULE:PARTIALS_OUT_HELD_SCOPE RULE:PARTIALS_OUT_EVER_PARTIAL */
    }
    int unknown = 0;
    for (size_t i = 0; i < e->n_exposures; i++) {
        const gz_sign_exposed_t *x = &e->exposed[i];
        if (x->state == GZ_SIGN_ROUND_FREE || !unresolved_state(x->state)) continue;   /* held: the round's own test above */
        if (!x->has_scope) unknown = 1;                                                  /* RULE:PARTIALS_OUT_FAIL_CLOSED */
        else if (same(x->scope, scope, 32)) return GZ_SIGN_OUT_THIS;                    /* RULE:PARTIALS_OUT_EVICTED RULE:PARTIALS_OUT_EVICTED_SCOPE */
    }
    return unknown ? GZ_SIGN_OUT_UNKNOWN : GZ_SIGN_OUT_NONE;
}

/* Reads only: no state changes, nothing is sent (a test build's node uses it, signslot.c). */
int gz_sign_partials_missing(const gz_sign_t *e, const uint8_t scope[32], gz_pset_t *missing, int *last_tier)
{
    if (!e || !scope || !missing || !last_tier || !e->cfg.host) return 0;   /* RULE:PARTIALS_MISSING_HOST */
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &e->rounds[i];
        if (r->state != GZ_SIGN_ROUND_ACTIVE || !same(r->def.outer_digest, scope, 32)) continue;   /* RULE:PARTIALS_MISSING_ACTIVE */
        if (r->tier_state[r->tier] != GZ_SIGN_TIER_SIGNED) return 0;   /* RULE:PARTIALS_MISSING_SIGNED */
        *missing = members_missing(r, 1);
        *last_tier = r->tier + 1 == r->def.n_tiers;   /* RULE:PARTIALS_MISSING_LAST */
        return 1;
    }
    return 0;
}

int gz_sign_holds_scope(const gz_sign_t *e, const uint8_t scope[32])
{
    if (!e || !scope) return 0;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (e->rounds[i].state != GZ_SIGN_ROUND_FREE && same(e->rounds[i].def.outer_digest, scope, 32)) return 1;
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++)
        if (e->kept[k].used && same(e->kept[k].scope, scope, 32)) return 1;
    return 0;
}

gz_status_t gz_sign_resolve(gz_sign_t *e, const uint8_t round_id[32], uint8_t outcome, gz_action_list_t *out)
{
    size_t count, used;
    emit_t em;
    gz_sign_round_t *r;
    gz_sign_exposed_t *x = NULL;
    uint8_t state, purpose;
    if (!e || !round_id || !out || e->cfg.host) return GZ_ERR_ARGUMENT;
    if (outcome != GZ_SIGN_END_LIVE && outcome != GZ_SIGN_END_DEAD && outcome != GZ_SIGN_END_ABANDONED &&
        outcome != GZ_SIGN_END_NOT_LIVE)
        return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    /* A round that has left memory is reached through its exposure entry (review A, F3). A round not
     * found, or not in a state that takes this end, is a counted no-op (composite-node.md 8.1): the
     * funding engine judges from the chain, which may tell it twice. */
    if (!(r = find(e, round_id)) && !(x = evicted(e, round_id))) { e->counters[GZ_SIGN_COUNT_IGNORED]++; return GZ_OK; }   /* RULE:RESOLVE_EVICTED */
    state = r ? r->state : x->state;
    if ((state != GZ_SIGN_ROUND_COMPLETE && state != GZ_SIGN_ROUND_UNFINISHED && state != GZ_SIGN_ROUND_ABANDONED) ||
        /* Abandoned moves to Live or Dead; Live and Dead are final (spec section 7). */
        (state == GZ_SIGN_ROUND_ABANDONED && outcome == GZ_SIGN_END_ABANDONED)) {
        e->counters[GZ_SIGN_COUNT_IGNORED]++;
        return GZ_OK;
    }
    /* A close (purpose 4) ends only by the chain: Closed (Live) or Dead (close.md 2, 6.5, R2). Abandoned and
     * funded-not-live are a creation's ends; told for a close, in memory or left memory, they are a counted
     * no-op, so that a member with its partial signature out stays paused (revclose1 L1). */
    purpose = r ? r->def.purpose : x->purpose;
    if (purpose == GZ_SIGN_PURPOSE_CLOSE && (outcome == GZ_SIGN_END_ABANDONED || outcome == GZ_SIGN_END_NOT_LIVE)) {   /* RULE:CLOSE_RESOLVE_CHAIN_ONLY */
        e->counters[GZ_SIGN_COUNT_IGNORED]++;
        return GZ_OK;
    }
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    if (r) { wipe_secrets(e, r); save_ended(e, r, outcome, 0, &em); }
    else save_ended_of(e, round_id, 0, x->why, NULL, 0, outcome, 0, &em);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    state = outcome == GZ_SIGN_END_LIVE ? GZ_SIGN_ROUND_LIVE : outcome == GZ_SIGN_END_DEAD ? GZ_SIGN_ROUND_DEAD
          : outcome == GZ_SIGN_END_NOT_LIVE ? GZ_SIGN_ROUND_NOT_LIVE : GZ_SIGN_ROUND_ABANDONED;
    if (r) r->state = state; else x->state = state;
    /* Dead alone: the output of a creation funded, not live exists, and its record stays for ever (C7). */
    if (state == GZ_SIGN_ROUND_DEAD) drop_exposure(e, round_id);            /* RULE:DEAD_LEAVES_C7 RULE:DEAD_LEAVES_C7_ALONE */
    return GZ_OK;
}

int gz_sign_archived(const gz_sign_t *e, const uint8_t round_id[32])
{
    return e && round_id && archived_id(e, round_id);
}

/* safety-rule.md C7 "Watch budget" (reviews of #141, round 2: B R2-1, A L1): per attempt, never per lobby, so
 * that an attempt of a later seat in the same lobby is followed and checked as usual. */
gz_status_t gz_sign_archive_scope(gz_sign_t *e, const uint8_t scope[32], gz_action_list_t *out)
{
    size_t count, used, n = 0, pick[GZ_SIGN_ARCHIVE_MAX];
    emit_t em;
    gz_rmsg_wr_t w;
    gz_record_t rec;
    if (!e || !scope || !out || e->cfg.host) return GZ_ERR_ARGUMENT;
    if (e->failed) return GZ_ERR_FAILED;
    for (size_t i = 0; i < e->n_exposures; i++) {
        const gz_sign_exposed_t *x = &e->exposed[i];
        const gz_sign_round_t *r = x->state == GZ_SIGN_ROUND_FREE ? find(e, x->round_id) : NULL;
        if (x->archived || !x->has_scope || !same(x->scope, scope, 32) ||
            (r ? r->state : x->state) != GZ_SIGN_ROUND_ABANDONED) continue;
        if (n == GZ_SIGN_ARCHIVE_MAX) {   /* past C7's 16 creations of a lobby: none archived, the lobby stays refused */
            e->counters[GZ_SIGN_COUNT_IGNORED]++;                                     /* RULE:ARCHIVE_PAST_MAX */
            return GZ_OK;
        }
        memcpy(e->scratch + 32 * n, x->round_id, 32);
        pick[n++] = i;
    }
    if (!n) return GZ_OK;
    count = out->count; used = out->used;
    em.out = out; em.st = GZ_OK; em.e = e;
    gz_rmsg_wr_init(&w, e->work_records, sizeof e->work_records);
    gz_rmsg_put(&w, 2, scope, 32);
    gz_rmsg_put(&w, 4, e->scratch, 32 * n);
    if (rec_of(&em, &rec, GZ_SIGN_REC_EXPOSURE_ARCHIVED, &w)) emit_batch(&em, &rec, 1);
    if (em.st != GZ_OK) { out->count = count; out->used = used; return fail_engine(e, em.st); }
    for (size_t k = 0; k < n; k++) e->exposed[pick[k]].archived = 1;
    return GZ_OK;
}

size_t gz_sign_exposures(const gz_sign_t *e, const gz_tree_exposure_t **out)
{
    if (out) *out = e->exposures;
    return e->n_exposures;
}

const gz_sign_round_t *gz_sign_latest(const gz_sign_t *e)
{
    const gz_sign_round_t *best = NULL;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (e->rounds[i].state != GZ_SIGN_ROUND_FREE && (!best || e->rounds[i].seq > best->seq)) best = &e->rounds[i];
    return best;
}

void gz_sign_wipe(gz_sign_t *e)
{
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) wipe_secrets(e, &e->rounds[i]);
    wipe_secrets(e, &e->pending);
    drop_keys(e);
    wipe(e->work_sk, sizeof e->work_sk);
}
