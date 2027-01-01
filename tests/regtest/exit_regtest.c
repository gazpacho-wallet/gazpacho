/* exit_regtest: the member's exit engine on its design-2 payouts, driven
 * against a real regtest node (tests/regtest/exit_regtest.py; DESIGN-2-BUILD.md
 * 4.1 pieces W1 and W2, scenarios RD2-1, RD2-2, RD2-3 and RD2-6). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers. THE KEYS ARE TEST KEYS (terms.md section 11); never use
 * them for coins.
 *
 *   exit_regtest params N RATE
 *       -> "funding AMOUNT script HEX"   (as payout_regtest)
 *   exit_regtest run N RATE TXID VOUT AMOUNT E OWN [JOURNAL]
 *       With JOURNAL (a file), every record the engine saves is appended to
 *       it ("INC SEQ TYPE HEX", one batch a save, written before the line
 *       that reports it), and a run whose JOURNAL already holds records is a
 *       start after a crash: the engine is loaded from them and resumed
 *       (gz_xe_load, gz_xe_resume) instead of being given its plan and
 *       payouts again.
 *       Builds the design-2 tree and its payouts with the rules, signs every
 *       transaction with the test keys, plans member OWN's exit
 *       (gz_xe_plan_member, every signature checked under its spent output)
 *       and gives the engine its held payouts (gz_xe_held_make, every
 *       signature checked again). Prints the facts ("node K txid T tx HEX",
 *       "held J kind K txid T spent T V own I amount A"), then reads one
 *       command a line and answers with the engine's actions, then "end":
 *         tip H HASH | synced H HASH            NEW_TIP, TIP_SYNCED
 *         spent TXID V SPENDER HEIGHT CONF      OUTPOINT_SPENT
 *         wsynced TXID V | wsyncedtx TXID       WATCH_SYNCED
 *         txconf TXID HEIGHT CONF | txgone TXID TX_CONFIRMED, TX_UNCONFIRMED
 *         result TXID ok|fee|nonfinal|missing|other  BROADCAST_RESULT
 *         owed SAT                              gz_xe_set_owed
 *         cap SAT                               gz_xe_set_fee_cap (the person's fee cap)
 *         rate SAT_PER_KVB                      the wallet's fee estimate (port fee_rate;
 *                                               0, the start's, none: B0-1's spike bump)
 *         commitment FEE                        prints "commitment HEX": the host and the
 *                                               member's spend of the channel output,
 *                                               paying the host (the host's commitment)
 *         hostspend TXID V AMOUNT SCRIPT         prints "hostspend HEX": a spend of that output
 *                                               to the host's key, signed by the host alone
 *                                               (BIP 340 with its own key; RD2-9)
 *         children on|off                       the wallet child port (B0-15; cycle_regtest.py):
 *                                               off at the start, so every step goes with
 *                                               its anchor-only child as before
 *         estimate RATE                         the estimate the port answers, sat/kvB
 *         begin                                 gz_xe_begin now (leaving alone, reason user)
 *       With children on, a step's wallet child is asked of the caller: "child PARENT VOUT ANCHOR
 *       FEE LOCKTIME", answered with one line, "signed HEX COIN" (the child, signed, and the
 *       reserved coin's value) or "none".
 *       Actions: "save TYPE BATCH HEX [index I state S kind K]" (the
 *       three for a step record: where a crash test stops), "broadcast HEX", "package PARENT CHILD",
 *       "watch TXID V", "watchtx TXID", "unwatch TXID V", "log TEXT",
 *       "bump FEE", "ended HOW". TXIDs in display order throughout. The bump
 *       port signs the child with the member's payout key (key path), paying
 *       the member's own output back to its payout script less the fee asked.
 *   exit_regtest bundle N RATE TXID VOUT AMOUNT E OWN DIR STORE CHAIN
 *       As run, then the unlocked node's side of W3 (DESIGN-2-BUILD 4.1): the
 *       factory's exit_plan and payouts_held records, as the engine saved
 *       them, into the bundle DIR/watch.gzw (gazpacho/exit_bundle.h), sealed
 *       under the key store's KB (STORE/kb, made when missing) for the chain
 *       CHAIN (64 hex). Prints the facts and "bundle BYTES", then "end".
 *   exit_regtest locked DIR STORE CHAIN
 *       The locked watcher (W3): no tree, no keys, no journal; only the
 *       bundle and KB. Loads its entry into a member engine whose port signs
 *       nothing (gz_xb_load), prints the facts it holds (from the bundle
 *       alone), then serves the commands of `run`.
 *
 * With GZ_TEST_SOLO=1 in the environment (solo-4 part 2c; solo_leave_regtest.py)
 * the tree is the solo tree (terms.md 4.2b) and the engine walks it
 * (gz_xe_solo_on, the Normal fee help); a test driver's switch: no program
 * loads a solo factory. Then also:
 *         leaving        prints "leaving S C L W T": gz_xe_solo_leaving's steps, confirmed,
 *                        leaving, waits and last_start
 *       and the wallet's three fee servers are asked of the caller: "observe TXID V PAYOUT",
 *       answered with one line, "servers EST KIND TXID FEE VSIZE HC" (KIND 0 no conflict, 1 on the
 *       spent output, 2 on the payout's anchor; TXID "-" for none).
 * Exit 0 on "quit", 1 on a refusal, 2 on bad arguments. */
#include "../tree/tree_test.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_bundle.h"
#include "gazpacho/exit_engine.h"
#include "gz_storage_files.h"
#include "gazpacho/tree_import.h"
#include "exit_test_keys.h"   /* the test keys and every signature, under signer/ (signer/tests) */

static gz_tree_t TREE;
static gz_payouts_t PAY;
static gz_xe_plan_t PLAN;
static gz_xe_held_t HELD;
static gz_xe_t X;
static uint8_t HOST[33], MEMBERS[GZ_TREE_MAX_MEMBERS][33], SCRIPTS[GZ_TREE_MAX_MEMBERS][34];
static uint8_t SIGS[GZ_TREE_MAX_NODES][64], PSIGS[GZ_PAYOUT_MAX][64];
static uint32_t OWN;
static uint8_t SCOPE[32];
static FILE *JOURNAL;
static uint64_t INCARNATION = 1, SEQUENCE;
static gz_action_t SLOTS[GZ_XE_MAX_STEP_ACTIONS];
static uint8_t BYTES[1u << 20];
static gz_action_list_t OUT;

static int hexbyte(const char *s, uint8_t *out)
{
    unsigned v;
    if (sscanf(s, "%2x", &v) != 1) return 0;
    *out = (uint8_t)v;
    return 1;
}

static int txid_in(const char *s, uint8_t txid[32])   /* display order -> internal */
{
    if (strlen(s) != 64) return 0;
    for (int i = 0; i < 32; i++)
        if (!hexbyte(s + 2 * (31 - i), &txid[i])) return 0;
    return 1;
}

static void print_hex(const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) printf("%02x", b[i]);
}

static void print_txid(const uint8_t txid[32])
{
    for (int j = 31; j >= 0; j--) printf("%02x", txid[j]);
}

/* The spare rule of the factory this driver builds (terms.md 4.2a): 0, the
 * half split of a design-2 factory saved before rule 1, unless the
 * environment names rule 1 (GZ_TEST_SPARE_RULE=1, the host's builder since
 * B0-3; d2_hostgone_regtest.py --rule 1). A test driver's switch, never the
 * node's: the node reads the rule from the saved proposal's record 52. */
static uint8_t RULE;
static int SOLO;                                  /* GZ_TEST_SOLO=1 */
static gz_xe_solo_t WALK;

static int params_for(uint32_t n, uint64_t rate, gz_tree_params_t *p)
{
    gz_terms_outer_t t;
    const char *r;
    t1_terms(&t);
    t.target = 16;
    t.tree_feerate = (uint32_t)rate;
    r = getenv("GZ_TEST_SOLO");
    SOLO = r && strcmp(r, "1") == 0;
    if (SOLO) return gz_tree_params_solo(&t, n, p) == GZ_TREE_P_OK && p->leaf_form == GZ_TREE_LEAF_FORM_SOLO;
    r = getenv("GZ_TEST_SPARE_RULE");
    RULE = r && strcmp(r, "1") == 0 ? GZ_TREE_SPARE_RULE_1 : GZ_TREE_SPARE_RULE_0;
    if (RULE == GZ_TREE_SPARE_RULE_1)   /* R1(root): every channel c, every spare S_min(R), bottom-up */
        return gz_tree_params_rule(&t, n, GZ_TREE_PROFILE_D2, RULE, p) == GZ_TREE_P_OK;
    if (gz_tree_params(&t, n, p) != GZ_TREE_P_OK) return 0;
    return gz_tree_requirement(p->levels, p->n_levels, n, t.channel_sat + gz_tree_payout_reserve(rate), rate,
                               &p->funding_amount);
}

/* As payout_regtest: the host and members [first, first + count), tweaked with merkle. */
static int sign(uint32_t first, uint32_t count, const uint8_t *merkle, const uint8_t sighash[32],
                const uint8_t spent_script[34], uint8_t sig[64])
{
    secp256k1_xonly_pubkey x;
    return gzst_xk_sign_tree(test_ctx(), first, count, merkle, sighash, sig)
           && secp256k1_xonly_pubkey_parse(test_ctx(), &x, spent_script + 2)
           && secp256k1_schnorrsig_verify(test_ctx(), sig, sighash, 32, &x);
}

/* The unsigned one-input transaction with one 64-byte key-path signature. */
static size_t with_sig(const uint8_t *tx, size_t len, const uint8_t sig[64], uint8_t *out)
{
    size_t at = 0;
    memcpy(out, tx, 4); at = 4;
    out[at++] = 0; out[at++] = 1;
    memcpy(out + at, tx + 4, len - 8); at += len - 8;
    out[at++] = 1; out[at++] = 64;
    memcpy(out + at, sig, 64); at += 64;
    memcpy(out + at, tx + len - 4, 4); at += 4;
    return at;
}

/* The program's BIP 340 check of a signed one-input transaction (the engine's verifier). */
static int verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    static uint8_t bare[GZ_XE_HELD_MAX_TX];
    uint8_t sh[32];
    size_t bl;
    int wit;
    secp256k1_xonly_pubkey x;
    (void)ctx;
    if (len < 72 || !gz_xe_strip_witness(tx, len, bare, sizeof bare, &bl, &wit) || !wit) return 0;
    if (!gz_tx_sighash1(bare, bl, amount, script, 34, sh)) return 0;
    return secp256k1_xonly_pubkey_parse(test_ctx(), &x, script + 2)
           && secp256k1_schnorrsig_verify(test_ctx(), tx + len - 4 - 64, sh, 32, &x);
}

static int no_sweep(void *ctx, const uint8_t scope[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t locktime,
                    uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    (void)ctx; (void)scope; (void)in; (void)n; (void)locktime; (void)rate; (void)tx; (void)cap; (void)tx_len;
    return 0;                                     /* a member's plan sweeps nothing */
}

/* The wallet's fee estimate the engine reads (command "rate"; 0: none, as before). */
static uint32_t RATE_NOW;
static uint32_t no_rate(void *ctx) { (void)ctx; return RATE_NOW; }

static void le32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void le64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* A version-3 one-input, one-output transaction spending (txid, vout) of `amount`
 * to `script`, less `fee`, with its key-path signature by `sign_fn`. */
static size_t spend_one(const uint8_t txid[32], uint32_t vout, uint64_t amount, uint64_t fee, const uint8_t script[34],
                        const uint8_t spent_script[34], uint8_t *out, uint8_t sh[32])
{
    uint8_t tx[128];
    size_t at = 0;
    le32(tx, 3); at = 4;
    tx[at++] = 1;
    memcpy(tx + at, txid, 32); at += 32;
    le32(tx + at, vout); at += 4;
    tx[at++] = 0;
    le32(tx + at, 0xfffffffdu); at += 4;
    tx[at++] = 1;
    le64(tx + at, amount - fee); at += 8;
    tx[at++] = 34;
    memcpy(tx + at, script, 34); at += 34;
    le32(tx + at, 0); at += 4;
    if (!gz_tx_sighash1(tx, at, amount, spent_script, 34, sh)) return 0;
    memcpy(out, tx, at);
    return at;
}

/* The port's child (W2): the member's own output back to its payout script, less `fee`. */
static int bump(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t amount, uint64_t fee,
                uint8_t *tx, size_t cap, size_t *tx_len)
{
    uint8_t u[128], sh[32], sig[64];
    size_t n;
    (void)ctx;
    if (memcmp(scope, SCOPE, 32) != 0 || fee + 330u > amount || cap < 256) return 0;
    if ((n = spend_one(txid, vout, amount, fee, SCRIPTS[OWN], SCRIPTS[OWN], u, sh)) == 0) return 0;
    if (!gzst_xk_sign_payout(test_ctx(), OWN, sh, sig)) return 0;
    *tx_len = with_sig(u, n, sig, tx);
    printf("bump %llu\n", (unsigned long long)fee);
    return 1;
}

/* B0-15 (cycle_regtest.py): the estimate, and the wallet child the caller builds and signs
 * from the coin its wallet reserved for the exit. */
static uint32_t EST;
static uint32_t est_port(void *ctx, uint32_t blocks)
{
    (void)ctx; (void)blocks;
    return EST;
}

static int child_port(void *ctx, const uint8_t scope[32], const uint8_t txid[32], uint32_t vout, uint64_t anchor,
                      uint64_t fee, uint32_t locktime, uint8_t *tx, size_t cap, size_t *tx_len, uint64_t *coin)
{
    static char line[8192], hex[8192];
    unsigned long long c;
    size_t n;
    (void)ctx;
    if (memcmp(scope, SCOPE, 32) != 0) return 0;
    printf("child ");
    print_txid(txid);
    printf(" %u %llu %llu %u\n", vout, (unsigned long long)anchor, (unsigned long long)fee, locktime);
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "signed %8191s %llu", hex, &c) != 2) return 0;
    if ((n = strlen(hex)) % 2 || n / 2 > cap) return 0;
    for (size_t k = 0; k < n / 2; k++)
        if (!hexbyte(hex + 2 * k, &tx[k])) return 0;
    *tx_len = n / 2;
    *coin = c;
    return 1;
}

/* The solo walk's fee servers: what the caller's node says, three times over (three honest servers). */
static int observe(void *ctx, const uint8_t scope[32], const gz_outpoint_t *spent, const uint8_t payout_txid[32],
                   uint32_t tip, gz_xso_server_t srv[GZ_XSO_MAX_SERVERS])
{
    char line[512], id[80];
    unsigned long long est, kind, fee, vs, hc;
    gz_xso_server_t v;
    (void)ctx; (void)tip;
    if (memcmp(scope, SCOPE, 32) != 0) return 0;
    printf("observe ");
    print_txid(spent->txid);
    printf(" %u ", spent->vout);
    print_txid(payout_txid);
    printf("\n");
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin)
        || sscanf(line, "servers %llu %llu %79s %llu %llu %llu", &est, &kind, id, &fee, &vs, &hc) != 6)
        return 0;
    memset(&v, 0, sizeof v);
    v.answered = 1;
    v.estimate = (uint32_t)est;
    v.conflict = (uint8_t)kind;
    if (kind && !txid_in(id, v.txid)) return 0;
    v.pkg_fee = fee;
    v.pkg_vsize = (uint32_t)vs;
    v.host_commitment = (uint8_t)hc;
    for (int i = 0; i < 3; i++) srv[i] = v;
    return 3;
}

static unsigned SAVES;
static void put_actions(void)
{
    for (size_t i = 0; i < OUT.count; i++) {
        const gz_action_t *a = &OUT.slots[i];
        switch (a->kind) {
        case GZ_ACTION_SAVE:
            /* "save TYPE BATCH HEX": the record as saved, BATCH counting the engine's saves;
             * with a JOURNAL, the record is appended to it first */
            SEQUENCE++;
            for (size_t k = 0; k < a->u.save.n_records; k++) {
                const gz_record_t *r = &a->u.save.records[k];
                gz_bytes_t v;
                if (JOURNAL) {
                    fprintf(JOURNAL, "%llu %llu %08x ", (unsigned long long)INCARNATION, (unsigned long long)SEQUENCE,
                            (unsigned)r->type);
                    for (size_t b = 0; b < r->bytes.len; b++) fprintf(JOURNAL, "%02x", r->bytes.data[b]);
                    fprintf(JOURNAL, "\n");
                    fflush(JOURNAL);
                }
                printf("save %08x %u ", (unsigned)r->type, SAVES);
                print_hex(r->bytes.data, r->bytes.len);
                if (r->type == GZ_XE_REC_STEP) {   /* index, state and kind: where a crash test stops */
                    if (gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 2) printf(" index %u", (unsigned)(v.data[0] << 8 | v.data[1]));
                    if (gz_rec_find(r->bytes, 6, &v) == 1 && v.len == 1) printf(" state %u", v.data[0]);
                    if (gz_rec_find(r->bytes, 10, &v) == 1 && v.len == 1) printf(" kind %u", v.data[0]);
                }
                printf("\n");
            }
            SAVES++;
            break;
        case GZ_ACTION_BROADCAST:
            printf("broadcast ");
            print_hex(a->u.broadcast.tx.data, a->u.broadcast.tx.len);
            printf("\n");
            break;
        case GZ_ACTION_BROADCAST_PACKAGE:
            printf("package ");
            print_hex(a->u.broadcast_package.txs.data, a->u.broadcast_package.parent_len);
            printf(" ");
            print_hex(a->u.broadcast_package.txs.data + a->u.broadcast_package.parent_len,
                      a->u.broadcast_package.txs.len - a->u.broadcast_package.parent_len);
            printf("\n");
            break;
        case GZ_ACTION_WATCH_OUTPOINT:
            printf("watch ");
            print_txid(a->u.watch_outpoint.outpoint.txid);
            printf(" %u\n", a->u.watch_outpoint.outpoint.vout);
            break;
        case GZ_ACTION_WATCH_TX:
            printf("watchtx ");
            print_txid(a->u.watch_tx.txid);
            printf("\n");
            break;
        case GZ_ACTION_UNWATCH:
            printf("unwatch ");
            print_txid(a->u.unwatch.what.txid);
            printf(" %u\n", a->u.unwatch.is_tx ? 0xffffffffu : a->u.unwatch.what.vout);
            break;
        case GZ_ACTION_NOTIFY: {
            gz_bytes_t v;
            if (a->u.notify.code == GZ_NOTIFY_LOG && gz_rec_find(a->u.notify.bytes, 0, &v) == 1)
                printf("log %.*s\n", (int)v.len, (const char *)v.data);
            break;
        }
        default:
            break;
        }
    }
    {
        uint8_t how = 0;
        if (gz_xe_has_ended(&X, &how)) printf("ended %u\n", how);
    }
    printf("end\n");
    fflush(stdout);
}

static int feed(gz_chain_event_t *c)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = *c;
    gz_action_list_reset(&OUT);
    if (gz_xe_handle(&X, &ev, &OUT) != GZ_OK) return 0;
    put_actions();
    return 1;
}

static int hash_in(const char *s, uint8_t h[32]) { return txid_in(s, h); }

static int serve(void)
{
    char line[512], a[80], b[80];
    unsigned long long u1, u2, u3;
    while (fgets(line, sizeof line, stdin)) {
        gz_chain_event_t c;
        memset(&c, 0, sizeof c);
        if (sscanf(line, "tip %llu %79s", &u1, a) == 2 && hash_in(a, c.block_hash)) {
            c.kind = GZ_CHAIN_NEW_TIP; c.height = (uint32_t)u1;
        } else if (sscanf(line, "synced %llu %79s", &u1, a) == 2 && hash_in(a, c.block_hash)) {
            c.kind = GZ_CHAIN_TIP_SYNCED; c.height = (uint32_t)u1;
        } else if (sscanf(line, "spent %79s %llu %79s %llu %llu", a, &u1, b, &u2, &u3) == 5 && txid_in(a, c.outpoint.txid)
                   && txid_in(b, c.txid)) {
            c.kind = GZ_CHAIN_OUTPOINT_SPENT; c.outpoint.vout = (uint32_t)u1; c.height = (uint32_t)u2; c.confirmations = (uint32_t)u3;
        } else if (sscanf(line, "wsynced %79s %llu", a, &u1) == 2 && txid_in(a, c.outpoint.txid)) {
            c.kind = GZ_CHAIN_WATCH_SYNCED; c.outpoint.vout = (uint32_t)u1;
        } else if (sscanf(line, "wsyncedtx %79s", a) == 1 && txid_in(a, c.txid)) {
            c.kind = GZ_CHAIN_WATCH_SYNCED; c.is_tx = 1;
        } else if (sscanf(line, "txconf %79s %llu %llu", a, &u1, &u2) == 3 && txid_in(a, c.txid)) {
            c.kind = GZ_CHAIN_TX_CONFIRMED; c.height = (uint32_t)u1; c.confirmations = (uint32_t)u2;
        } else if (sscanf(line, "txgone %79s", a) == 1 && txid_in(a, c.txid)) {
            c.kind = GZ_CHAIN_TX_UNCONFIRMED;
        } else if (sscanf(line, "result %79s %79s", a, b) == 2 && txid_in(a, c.txid)) {
            c.kind = GZ_CHAIN_BROADCAST_RESULT;
            c.outcome = strcmp(b, "ok") == 0 ? GZ_BROADCAST_ACCEPTED : GZ_BROADCAST_REFUSED;
            if (c.outcome == GZ_BROADCAST_REFUSED) {
                c.reason.data = (const uint8_t *)b;
                c.reason.len = strlen(b);
                c.refusal = strcmp(b, "nonfinal") == 0 ? GZ_REFUSAL_NON_FINAL
                            : strcmp(b, "fee") == 0     ? GZ_REFUSAL_FEE
                            : strcmp(b, "missing") == 0 ? GZ_REFUSAL_MISSING_INPUTS
                                                        : GZ_REFUSAL_OTHER;
            }
        } else if (strncmp(line, "children ", 9) == 0) {
            X.port.child = strncmp(line + 9, "on", 2) == 0 ? child_port : NULL;
            printf("end\n");
            fflush(stdout);
            continue;
        } else if (sscanf(line, "estimate %llu", &u1) == 1) {
            EST = (uint32_t)u1;
            printf("end\n");
            fflush(stdout);
            continue;
        } else if (strncmp(line, "begin", 5) == 0) {
            int refused = -1;
            gz_action_list_reset(&OUT);
            if (gz_xe_begin(&X, NULL, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED, 0, &OUT, &refused) != GZ_OK || refused) {
                fprintf(stderr, "begin refused %d\n", refused);
                return 1;
            }
            put_actions();
            continue;
        } else if (strncmp(line, "leaving", 7) == 0) {
            gz_xe_solo_leave_t l;
            if (gz_xe_solo_leaving(&X, &l)) printf("leaving %u %u %u %u %u\n", l.steps, l.confirmed, l.leaving, l.waits, l.last_start);
            printf("end\n");
            fflush(stdout);
            continue;
        } else if (sscanf(line, "owed %llu", &u1) == 1) {
            gz_xe_set_owed(&X, u1);
            printf("end\n");
            fflush(stdout);
            continue;
        } else if (sscanf(line, "cap %llu", &u1) == 1) {
            gz_xe_set_fee_cap(&X, (uint64_t)u1);
            printf("end\n");
            fflush(stdout);
            continue;
        } else if (sscanf(line, "rate %llu", &u1) == 1 && u1 <= 0xffffffffull) {
            RATE_NOW = (uint32_t)u1;
            printf("end\n");
            fflush(stdout);
            continue;
        } else if (sscanf(line, "commitment %llu", &u1) == 1) {
            /* the host's commitment: the channel output to the host, signed by its signers */
            const gz_payout_t *q = NULL;
            uint8_t u[128], sh[32], sig[64], host_script[34], tx[256];
            size_t n;
            for (uint32_t k = 0; k < PAY.n; k++)
                if (PAY.p[k].kind == GZ_PAYOUT_CHANNEL && PAY.p[k].first == OWN) q = &PAY.p[k];
            if (!q) return 1;
            host_script[0] = 0x51; host_script[1] = 0x20;
            memcpy(host_script + 2, HOST + 1, 32);
            if ((n = spend_one(q->spent_txid, q->spent_vout, q->spent_amount, u1, host_script, q->spent_script, u, sh)) == 0
                || !sign(q->first, q->count, q->has_merkle ? q->merkle : NULL, sh, q->spent_script, sig))
                return 1;
            n = with_sig(u, n, sig, tx);
            printf("commitment ");
            print_hex(tx, n);
            printf("\nend\n");
            fflush(stdout);
            continue;
        } else if (sscanf(line, "hostspend %79s %llu %llu %79s", a, &u1, &u2, b) == 4 && txid_in(a, c.txid) && strlen(b) == 68) {
            /* the host alone: its own key signs the key-path spend of an output whose key
             * is the host's and its members' aggregate; a node must refuse it */
            uint8_t u[128], sh[32], sig[64], spent[34], host_script[34], tx[256];
            size_t n2;
            for (int i = 0; i < 34; i++)
                if (!hexbyte(b + 2 * i, &spent[i])) return 2;
            host_script[0] = 0x51; host_script[1] = 0x20;
            memcpy(host_script + 2, HOST + 1, 32);
            if ((n2 = spend_one(c.txid, (uint32_t)u1, u2, 300, host_script, spent, u, sh)) == 0
                || !gzst_xk_sign_host(test_ctx(), sh, sig))
                return 1;
            n2 = with_sig(u, n2, sig, tx);
            printf("hostspend ");
            print_hex(tx, n2);
            printf("\nend\n");
            fflush(stdout);
            continue;
        } else if (strncmp(line, "quit", 4) == 0) {
            return check_done();          /* no CHECK failed: "RESULT: PASS (0 checks)" on stdout */
        } else {
            fprintf(stderr, "bad command: %s", line);
            return 2;
        }
        if (!feed(&c)) { fprintf(stderr, "the engine failed on: %s", line); return 1; }
    }
    return 0;
}

/* ---- W3: the bundle (the unlocked node writes it, the locked watcher reads it) ---- */

static int file_read(const char *path, uint8_t *buf, size_t cap, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    *len = fread(buf, 1, cap, f);
    int ok = !ferror(f) && fgetc(f) == EOF;   /* the whole file, nothing past cap */
    fclose(f);
    return ok;
}

static int file_write(const char *path, const uint8_t *buf, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(buf, 1, len, f) == len;
    return fclose(f) == 0 && ok;
}

static int hex32(const char *s, uint8_t out[32])
{
    if (strlen(s) != 64) return 0;
    for (int i = 0; i < 32; i++)
        if (!hexbyte(s + 2 * i, &out[i])) return 0;
    return 1;
}

static int store_kb(const char *store, uint8_t kb[32], int create)
{
    char p[4096];
    size_t n = 0;
    snprintf(p, sizeof p, "%s/kb", store);
    if (file_read(p, kb, 32, &n) && n == 32) return 1;
    if (!create || gz_sc_random(kb, 32) != GZ_SC_OK) return 0;
    return file_write(p, kb, 32);
}

static uint8_t BUNDLE[1u << 20], CONTENTS[1u << 20], ENTRY[1u << 19];

static void print_facts(void)
{
    printf("B %u\n", PLAN.c.B);
    for (uint16_t k = 0; k < PLAN.n_nodes; k++) {
        printf("node %u txid ", k);
        print_txid(PLAN.node[k].txid);
        printf(" tx ");
        print_hex(PLAN.step[k].tx, PLAN.step[k].len);
        printf("\n");
    }
    for (size_t j = 0; j < HELD.n; j++) {
        printf("held %zu kind %u txid ", j, HELD.p[j].kind);
        print_txid(HELD.p[j].txid);
        printf(" spent ");
        print_txid(HELD.p[j].spent.txid);
        printf(" %u own %u amount %llu tx ", HELD.p[j].spent.vout, HELD.p[j].own_index, (unsigned long long)HELD.p[j].own_amount);
        print_hex(HELD.p[j].tx, HELD.p[j].len);
        printf("\n");
    }
}

/* The records of the saves in OUT: the plan and the payouts, as the journal holds them. */
static int bundle_write(const char *dir, const char *store, const char *chainhex)
{
    gz_bytes_t plan = { NULL, 0 }, held = { NULL, 0 }, e;
    uint8_t kb[32], chain[32], id[16];
    size_t el = 0, cl = 0, bl = 0;
    char p[4096];
    for (size_t i = 0; i < OUT.count; i++) {
        const gz_action_t *a = &OUT.slots[i];
        if (a->kind != GZ_ACTION_SAVE) continue;
        for (size_t k = 0; k < a->u.save.n_records; k++) {
            if (a->u.save.records[k].type == GZ_XE_REC_PLAN) plan = a->u.save.records[k].bytes;
            if (a->u.save.records[k].type == GZ_XE_REC_PAYOUTS_HELD) held = a->u.save.records[k].bytes;
        }
    }
    if (!plan.data || !held.data || !hex32(chainhex, chain) || !store_kb(store, kb, 1)) return 0;
    if (gz_xb_entry(SCOPE, plan, held, ENTRY, sizeof ENTRY, &el) != GZ_XB_OK) return 0;
    e.data = ENTRY;
    e.len = el;
    if (gz_xb_contents(&e, 1, CONTENTS, sizeof CONTENTS, &cl) != GZ_XB_OK || gz_sc_random(id, 16) != GZ_SC_OK) return 0;
    if (gz_sc_bundle_seal(kb, chain, id, 1, CONTENTS, cl, BUNDLE, sizeof BUNDLE, &bl) != GZ_SC_OK) return 0;
    snprintf(p, sizeof p, "%s/watch.gzw", dir);
    if (!file_write(p, BUNDLE, bl)) return 0;
    printf("bundle %zu\n", bl);
    return 1;
}

static int locked_main(const char *dir, const char *store, const char *chainhex)
{
    static const gz_xe_port_t locked = { NULL, NULL, NULL, NULL, NULL, NULL, NULL };   /* signs nothing */
    uint8_t kb[32], chain[32], id[16];
    uint64_t counter = 0;
    size_t bl = 0, cl = 0;
    gz_bytes_t c, e;
    gz_xb_err_t r;
    int more = 1;
    char p[4096];
    if (!hex32(chainhex, chain) || !store_kb(store, kb, 0)) { fprintf(stderr, "no key store\n"); return 2; }
    snprintf(p, sizeof p, "%s/watch.gzw", dir);
    if (!file_read(p, BUNDLE, sizeof BUNDLE, &bl)) { fprintf(stderr, "no bundle\n"); return 1; }
    if (gz_sc_bundle_open(kb, chain, BUNDLE, bl, id, &counter, CONTENTS, sizeof CONTENTS, &cl) != GZ_SC_OK) {
        fprintf(stderr, "the bundle does not open\n");
        return 1;
    }
    c.data = CONTENTS;
    c.len = cl;
    if (gz_xb_contents_get(c, 0, &e) != 1) { fprintf(stderr, "no entry\n"); return 1; }
    if ((r = gz_xb_load(&X, &locked, e)) != GZ_XB_OK) { fprintf(stderr, "entry refused %u\n", (unsigned)r); return 1; }
    memcpy(SCOPE, X.scope, 32);
    PLAN = X.plan;
    HELD = X.held;
    OWN = X.plan.member;
    print_facts();
    gz_action_list_init(&OUT, SLOTS, sizeof SLOTS / sizeof SLOTS[0], BYTES, sizeof BYTES);
    gz_action_list_reset(&OUT);
    if (gz_xe_resume(&X, &OUT, &more) != GZ_OK || more) { fprintf(stderr, "resume failed\n"); return 1; }
    put_actions();
    return serve();
}

int main(int argc, char **argv)
{
    gz_tree_crypto_t cr;
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    gz_xe_tree_in_t ti;
    gz_xe_port_t port;
    uint8_t internal[32], out_key[32];
    char label[64];
    int refused = -1;
    int bundle = 0;
    if (gz_sc_init() != GZ_SC_OK) return 1;
    if (argc == 5 && strcmp(argv[1], "locked") == 0) return locked_main(argv[2], argv[3], argv[4]);
    if (argc == 12 && strcmp(argv[1], "bundle") == 0) {
        bundle = 1;
        argc = 9;                                  /* the rest are run's */
    }
    if (argc < 4) { fprintf(stderr, "usage: see the top of tests/regtest/exit_regtest.c\n"); return 2; }
    uint32_t n = (uint32_t)strtoul(argv[2], NULL, 10);
    uint64_t rate = strtoull(argv[3], NULL, 10);
    if (n < 3 || n > 16 || rate < 100 || rate > 1000000 || !params_for(n, rate, &p)) { fprintf(stderr, "no T1 tree\n"); return 2; }
    gz_tree_secp_crypto(test_ctx(), &cr);
    for (uint32_t i = 0; i <= n; i++) {
        uint8_t sk[32];
        if (i == 0) snprintf(label, sizeof label, "host");
        else snprintf(label, sizeof label, "member %u factory", i);
        test_secret(label, sk);
        if (!gzst_xk_factory(test_ctx(), i, sk, NULL)) return 1;
        if (i == 0) test_pub(label, HOST);
        else test_pub(label, MEMBERS[i - 1]);
    }
    for (uint32_t i = 0; i < n; i++) {
        uint8_t pub[33], sk[32];
        snprintf(label, sizeof label, "member %u payout", i + 1);
        test_pub(label, pub);
        test_secret(label, sk);
        SCRIPTS[i][0] = 0x51; SCRIPTS[i][1] = 0x20;
        memcpy(SCRIPTS[i] + 2, pub + 1, 32);
        /* the payout script is the key itself (no tweak): BIP 340 signs with the even-y key */
        if (!gzst_xk_payout(test_ctx(), i, sk)) return 1;
    }
    if (!cr.agg_tweak(cr.ctx, HOST, (const uint8_t(*)[33])MEMBERS, n, NULL, internal, out_key)) return 1;
    if (strcmp(argv[1], "params") == 0) {
        printf("funding %llu script 5120", (unsigned long long)p.funding_amount);
        print_hex(out_key, 32);
        printf("\n");
        return 0;
    }
    if ((!bundle && strcmp(argv[1], "run") != 0) || (argc != 9 && !(argc == 10 && !bundle)) || strlen(argv[4]) != 64) { fprintf(stderr, "bad arguments\n"); return 2; }
    memset(&in, 0, sizeof in);
    if (!txid_in(argv[4], in.funding_txid)) return 2;
    in.profile = GZ_TREE_PROFILE_D2;
    in.funding_vout = (uint32_t)strtoul(argv[5], NULL, 10);
    in.funding_amount = strtoull(argv[6], NULL, 10);
    uint32_t E = (uint32_t)strtoul(argv[7], NULL, 10);
    OWN = (uint32_t)strtoul(argv[8], NULL, 10);
    if (OWN >= n) return 2;
    in.end_height = E;
    in.levels = p.levels;
    in.n_levels = p.n_levels;
    in.fixed_levels = p.D;
    in.n_members = n;
    in.host_key = HOST;
    in.member_keys = (const uint8_t(*)[33])MEMBERS;
    in.tree_feerate = rate;
    in.lstock_csv = 144;
    in.funding_script[0] = 0x51; in.funding_script[1] = 0x20;
    memcpy(in.funding_script + 2, out_key, 32);
    in.spare_rule = RULE;
    in.capacity = p.capacity;
    if (SOLO) in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    if (in.funding_amount != p.funding_amount) { fprintf(stderr, "not the D2 funding\n"); return 1; }
    if (gz_tree_build(&in, &cr, &TREE) != GZ_TREE_B_OK) { fprintf(stderr, "the rules refuse the tree\n"); return 1; }
    for (uint32_t i = 0; i < TREE.n_nodes; i++) {
        const gz_tree_node_t *m = &TREE.node[i];
        if (!sign(m->first, m->count, NULL, m->sighash, m->spent_script, SIGS[i])) { fprintf(stderr, "node %u: no signature\n", i); return 1; }
    }
    if (gz_tree_payouts(&TREE, E, rate, &PAY) != GZ_PAYOUT_OK) { fprintf(stderr, "no payouts\n"); return 1; }
    for (uint32_t k = 0; k < PAY.n; k++) {
        static uint8_t tx[64 + 43 * GZ_PAYOUT_MAX_MEMBERS];
        const gz_payout_t *q = &PAY.p[k];
        uint8_t txid[32], sighash[32];
        size_t len;
        if (gz_payout_tx(&PAY, q, (const uint8_t(*)[34])SCRIPTS, tx, sizeof tx, &len, txid, sighash) != GZ_PAYOUT_OK) return 1;
        if (!sign(q->first, q->count, q->has_merkle ? q->merkle : NULL, sighash, q->spent_script, PSIGS[k])) {
            fprintf(stderr, "payout %u: no signature\n", k);
            return 1;
        }
    }
    /* the scope: any 32 bytes naming this factory */
    memcpy(SCOPE, in.funding_txid, 32);
    SCOPE[0] ^= 0x5c;
    memset(&ti, 0, sizeof ti);
    memcpy(ti.scope, SCOPE, 32);
    ti.tree = &TREE;
    ti.sigs = (const uint8_t(*)[64])SIGS;
    ti.member_keys = (const uint8_t(*)[33])MEMBERS;
    ti.host_key = HOST;
    ti.n_members = n;
    ti.end_height = E;
    ti.c = gz_exit_signet();
    ti.verify = verify;
    ti.d2 = 1;
    ti.has_channel = 1;                            /* design 2: a member with a channel is planned */
    ti.balance_sat = 1;
    ti.solo = SOLO;
    if (gz_xe_plan_member(&ti, OWN, MEMBERS[OWN], &PLAN) != GZ_XE_PLAN_OK) { fprintf(stderr, "no plan\n"); return 1; }
    if (gz_xe_held_make(SCOPE, &TREE, &PAY, (const uint8_t(*)[34])SCRIPTS, OWN, (const uint8_t(*)[64])PSIGS,
                        SOLO ? NULL : SIGS[TREE.leaf_state[OWN]], verify, NULL, &HELD) != GZ_XE_HELD_OK) {
        fprintf(stderr, "the held payouts are refused\n");
        return 1;
    }
    memset(&port, 0, sizeof port);
    port.sweep = no_sweep;
    port.fee_rate = no_rate;
    port.bump = bump;
    port.child = NULL;                             /* "children on" (B0-15): off, as every other driver expects */
    port.estimate = est_port;
    port.verify = verify;                          /* a child read back is checked (B0-1 fix round 4) */
    gz_action_list_init(&OUT, SLOTS, sizeof SLOTS / sizeof SLOTS[0], BYTES, sizeof BYTES);
    if (gz_xe_init(&X, SCOPE, &port) != GZ_OK) return 1;
    if (SOLO) {
        static const gz_xe_solo_port_t servers = { observe, NULL };
        gz_xso_setting_t normal;
        memset(&normal, 0, sizeof normal);
        normal.preset = GZ_XSO_NORMAL;
        if (gz_xe_solo_on(&X, &WALK, NULL, &normal, &servers) != GZ_OK) return 1;
    }
    gz_action_list_reset(&OUT);
    {
        int restored = 0;
        if (argc == 10) {
            /* a start after a crash: the records saved, in order, then resume */
            static char jl[1u << 18];
            static uint8_t rb[1u << 17];
            FILE *f = fopen(argv[9], "r");
            while (f && fgets(jl, sizeof jl, f)) {
                unsigned long long inc, seq;
                unsigned type;
                static char hex[1u << 18];
                gz_record_t rec;
                gz_batch_id_t at;
                size_t hl, k;
                if (sscanf(jl, "%llu %llu %x %262143s", &inc, &seq, &type, hex) != 4 || (hl = strlen(hex)) % 2 || hl / 2 > sizeof rb) {
                    fprintf(stderr, "a journal line that does not read\n");
                    return 1;
                }
                for (k = 0; k < hl / 2; k++)
                    if (!hexbyte(hex + 2 * k, &rb[k])) return 1;
                rec.type = type;
                rec.bytes.data = rb;
                rec.bytes.len = hl / 2;
                at.incarnation = inc;
                at.sequence = seq;
                if (gz_xe_load(&X, &rec, at) != GZ_OK) { fprintf(stderr, "the engine refuses its journal\n"); return 1; }
                if (inc >= INCARNATION) INCARNATION = inc + 1;
                restored = 1;
            }
            if (f) fclose(f);
            if (!(JOURNAL = fopen(argv[9], "a"))) return 1;
        }
        if (restored) {
            int more = 1;
            while (more) {
                if (gz_xe_resume(&X, &OUT, &more) != GZ_OK) { fprintf(stderr, "resume failed\n"); return 1; }
                if (more && OUT.count == 0) break;
            }
            printf("restored\n");
        } else {
            if (gz_xe_set_plan(&X, &PLAN, &OUT, &refused) != GZ_OK || refused) { fprintf(stderr, "plan refused %d\n", refused); return 1; }
            if (gz_xe_set_payouts(&X, &HELD, &OUT, &refused) != GZ_OK || refused) { fprintf(stderr, "payouts refused %d\n", refused); return 1; }
        }
    }
    print_facts();
    if (bundle) {
        if (!bundle_write(argv[9], argv[10], argv[11])) { fprintf(stderr, "the bundle was not written\n"); return 1; }
        printf("end\n");
        return 0;
    }
    put_actions();
    return serve();
}
