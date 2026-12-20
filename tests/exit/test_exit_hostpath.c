/* The host's own defence against replacement cycling (core/exit/exit_hostpath.c;
 * docs/design-2026-12/REPLACEMENT-CYCLING.md 6.2, 7.3; spec/exit.md 5.4 as
 * reworked; B0-14, B0-15, B0-16's scan). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * A router path of two levels: the host's commitment (vsize 300, own fee 30,
 * a keyless P2A anchor of 240 at output 3, the member's no-CSV to_remote at
 * output 1, the payment output at 2) and the HTLC-timeout of the payment the
 * host forwarded (vsize 160, no fee of its own, a keyed anchor of 330 at
 * output 1, lock time 1,100, nSequence 10 on the commitment), dated at 1,200,
 * a stake of 100,000, the operator's budget 25% / 90% (schedule C's
 * measured figures).
 *
 * Outcomes:
 *   - unattacked, each level at the start fee, the HTLC-timeout only once its
 *     locks allow, and its wait is not a block lost; DONE once on the chain;
 *   - the commitment held: x2 per block lost, the climb carried to the
 *     HTLC-timeout's first push across the lock wait;
 *   - the eviction trigger: a foreign spend of the keyless anchor, or of the
 *     member's to_remote, pushes again at once, the increment higher, once
 *     per spender and once a tip, never a climb; the host's own child is not
 *     an eviction;
 *   - the classic attack's trigger: a conflicting spend of the HTLC-timeout's
 *     input, its witness scanned for the secret (settle once), the level
 *     pushed again; a conflict seen on two servers that vanishes counts
 *     cycling_suspected, on one it does not; never an alert;
 *   - the conflict's disappearance: re-pushed at once, before the next
 *     block, once a tip, only for the spender reported;
 *   - alerts on chain facts only: TAKEN (a confirmed conflict), PAST, DONE;
 *     TAKEN undone by a reorganisation (UNTAKEN), the pushes resumed;
 *   - no climb: the estimate every block, fresh txids;
 *   - every push bounded: the path's ceiling min(stake, max_sat) less what is
 *     paid, and the host's fee cap on the package; over it nothing is pushed
 *     (`held`), and gz_xh_pushed refuses a child above it;
 *   - a restart: paid from the journal's children and the anchor's spender;
 *   - the witness scan to the byte. */
#include "../check.h"
#include "gazpacho/exit_hostpath.h"
#include <string.h>

void tr_sha256(const uint8_t *data, size_t len, uint8_t out[32]);

static const gz_xc_budget_t OP = { 2500, 9000, UINT64_MAX };
static uint8_t C_TXID[32], H_TXID[32], SECRET[32], HASH[32];

static void fill(uint8_t b[32], uint8_t v) { memset(b, v, 32); }

static void router_cfg(gz_xh_cfg_t *c)
{
    memset(c, 0, sizeof *c);
    fill(C_TXID, 0xc1);
    fill(H_TXID, 0xd2);
    fill(SECRET, 0x5e);
    tr_sha256(SECRET, 32, HASH);
    c->stake = 100000;
    c->deadline = 1200;
    c->A = 6;
    c->budget = OP;
    c->incr_relay = 1000;
    c->has_hash = 1;
    memcpy(c->hash, HASH, 32);
    c->sha256 = tr_sha256;
    c->n_levels = 2;
    memcpy(c->level[0].txid, C_TXID, 32);
    c->level[0].vsize = 300;
    c->level[0].fee = 30;
    c->level[0].anchor_vout = 3;
    c->level[0].anchor_value = 240;
    c->level[0].keyless = 1;
    c->level[0].handle_vout = 1;
    memcpy(c->level[1].txid, H_TXID, 32);
    c->level[1].vsize = 160;
    c->level[1].fee = 0;
    c->level[1].anchor_vout = 1;
    c->level[1].anchor_value = 330;
    c->level[1].keyless = 0;
    c->level[1].handle_vout = GZ_XH_NONE;
    c->level[1].contested = 1;
    memcpy(c->level[1].contested_txid, C_TXID, 32);
    c->level[1].contested_vout = 2;
    c->level[1].lock = 1100;
    c->level[1].csv = 10;
}

static uint64_t start0(uint32_t rate) { return gz_xc_fee_at(rate, 300 + GZ_XC_CHILD_VSIZE, 30); }
static uint64_t start1(uint32_t rate) { return gz_xc_fee_at(rate, 160 + GZ_XC_CHILD_VSIZE, 0); }

/* A distinct child txid for each push. */
static uint32_t NCHILD;
static void child_id(uint8_t id[32])
{
    memset(id, 0, 32);
    id[0] = 0xcc;
    id[1] = (uint8_t)(++NCHILD);
    id[2] = (uint8_t)(NCHILD >> 8);
}

/* The push at `tip`, recorded by the caller as sent; *child its txid. */
static int push_at(gz_xh_t *h, uint32_t tip, uint32_t est, gz_xh_push_t *p, uint8_t *alert, uint8_t child[32])
{
    if (!gz_xh_tip(h, tip, est, p, alert)) return 0;
    child_id(child);
    CHECK(gz_xh_pushed(h, p->level, child, p->fee));
    return 1;
}

static void test_begin(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(h.path.stake == 100000 && h.path.n == 2 && h.path.date == 1200 && h.climbs);
    CHECK(!gz_xh_begin(NULL, &c, 1000, 0));
    CHECK(!gz_xh_begin(&h, NULL, 1000, 0));
    c.n_levels = 0;
    CHECK(!gz_xh_begin(&h, &c, 1000, 0) && h.cfg.n_levels == 0);
    c.n_levels = GZ_XH_MAX_LEVELS + 1u;
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.level[1].vsize = 0;
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.has_hash = 0;                                  /* a contested level needs the hash */
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.sha256 = NULL;
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.stake = 0;
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.budget.early_bp = 9500;                        /* above late_bp */
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.budget.max_sat = 0;                            /* no ceiling: refused (rev260a M1) */
    CHECK(!gz_xh_begin(&h, &c, 1000, 0));
    router_cfg(&c);
    c.budget.early_bp = c.budget.late_bp = 0;
    c.budget.max_sat = 1;                            /* shares 0: valid, no climb */
    CHECK(gz_xh_begin(&h, &c, 1000, 0) && !h.climbs);
    c.budget.late_bp = 1;
    CHECK(gz_xh_begin(&h, &c, 1000, 0) && h.climbs);
}

/* Unattacked: a block a level, at the start fee; the HTLC-timeout first
 * pushed when its lock time lets it into a mempool (tip 1,100, valid in
 * 1,101), its wait not counted as blocks lost. */
static void test_calm(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    uint8_t alert = 9, k0[32], k1[32];
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 150));
    CHECK(push_at(&h, 1000, 150, &p, &alert, k0));
    CHECK(p.kind == GZ_XH_PUSH_CLIMB && p.level == 0 && p.lock == 1000 && alert == GZ_XH_ALERT_NONE);
    CHECK(p.fee == start0(150) && p.fee == 38);
    CHECK(!gz_xh_tip(&h, 1000, 150, &p, &alert) && p.kind == GZ_XH_PUSH_NONE);   /* one a tip */
    gz_xh_confirmed(&h, 0, 1001, k0);
    CHECK(gz_xh_paid(&h) == 38);
    for (uint32_t t = 1001; t < 1100; t++) {
        CHECK(!gz_xh_tip(&h, t, 150, &p, &alert));  /* lock time 1,100: not yet */
        CHECK(alert == GZ_XH_ALERT_NONE);
    }
    CHECK(h.path.L == 0);                            /* the wait is not a block lost */
    CHECK(push_at(&h, 1100, 150, &p, &alert, k1));
    CHECK(p.kind == GZ_XH_PUSH_CLIMB && p.level == 1 && p.lock == 1100 && p.fee == start1(150) && p.fee == 47);
    gz_xh_confirmed(&h, 1, 1101, k1);
    CHECK(gz_xh_paid(&h) == 38 + 47);
    CHECK(!gz_xh_tip(&h, 1101, 150, &p, &alert) && alert == GZ_XH_ALERT_DONE);
    CHECK(!gz_xh_tip(&h, 1102, 150, &p, &alert) && alert == GZ_XH_ALERT_NONE);   /* once */
    /* the csv binds when it is the later lock: confirmed at 1,095, valid at 1,105 */
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1094, 150));
    CHECK(push_at(&h, 1094, 150, &p, &alert, k0));
    gz_xh_confirmed(&h, 0, 1095, k0);
    for (uint32_t t = 1095; t < 1104; t++) CHECK(!gz_xh_tip(&h, t, 150, &p, &alert));
    CHECK(push_at(&h, 1104, 150, &p, &alert, k1) && p.level == 1 && p.fee == 47);
    CHECK(h.path.L == 0);
}

/* The commitment held five blocks: x2 per block lost to the share; released,
 * the climb is carried across the lock wait to the HTLC-timeout's first push. */
static void test_carried(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    uint8_t alert, k[32], seen[16][32];
    uint32_t n = 0;
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    for (uint32_t t = 1000; t <= 1005; t++) {
        CHECK(push_at(&h, t, 0, &p, &alert, k));
        CHECK(p.level == 0 && p.kind == GZ_XH_PUSH_CLIMB && p.lock == t);
        CHECK(h.path.L == t - 1000);
        CHECK(p.fee == start0(110u << (t - 1000)));  /* 110 x 2^L on 453 vB, less 30 */
        memcpy(seen[n++], k, 32);
    }
    CHECK(p.fee == 1565);                            /* 3,520 x 453 / 1,000 = 1,595, less 30: inside the share */
    gz_xh_confirmed(&h, 0, 1006, k);                 /* released: the last child confirms it */
    CHECK(gz_xh_paid(&h) == p.fee);
    for (uint32_t t = 1006; t < 1100; t++) CHECK(!gz_xh_tip(&h, t, 0, &p, &alert));
    CHECK(h.path.L == 5);                            /* lost 5, never goes down, the wait not counted */
    CHECK(push_at(&h, 1100, 0, &p, &alert, k));
    CHECK(p.level == 1 && p.fee == start1(110u << 5));   /* carried: not back at the start */
    CHECK(p.fee > start1(110));
    CHECK(gz_xh_tip(&h, 1101, 0, &p, &alert) && p.fee == start1(110u << 6));
}

/* Evictions: the keyless anchor or the member's to_remote spent in a
 * mempool by someone else. */
static void test_evict(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32], foe2[32];
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    CHECK(p.fee == 20);
    fill(foe, 0xf0);
    fill(foe2, 0xf1);
    /* our own child on the anchor: not an eviction */
    gz_xh_spend_seen(&h, C_TXID, 3, k, 0, 3, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && !s.settle && s.alert == GZ_XH_ALERT_NONE);
    /* a foreign child on the keyless anchor: pushed at once, +153, L unchanged */
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.level == 0 && s.push.fee == 20 + 153);
    CHECK(s.push.lock == 999);                       /* a block back: a fresh txid at the same tip */
    CHECK(s.alert == GZ_XH_ALERT_NONE && h.path.L == 0);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 0, k, s.push.fee));
    /* told again, or another spender in the same tip: no second push (D-cyc-10) */
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_seen(&h, C_TXID, 3, foe2, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    /* the next tip: the climb, then one eviction push again */
    CHECK(push_at(&h, 1001, 0, &p, &alert, k) && p.fee == start0(220));
    gz_xh_spend_seen(&h, C_TXID, 1, foe2, 0, 1, NULL, 0, 0, &s);   /* the member's to_remote (CN-D4) */
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == p.fee + 153 && s.push.lock == 1000);
    /* a spend of an output that is no handle (the payment output on a
     * level without one, or an unknown output): nothing */
    gz_xh_spend_seen(&h, C_TXID, 0, foe, 0, 3, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && s.alert == GZ_XH_ALERT_NONE);
    /* a confirmed foreign anchor spend is not an eviction (the level is mined) */
    gz_xh_spend_seen(&h, C_TXID, 3, foe2, 1, 3, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    CHECK(h.conflicts == 0 && h.cycling_suspected == 0);
}

/* A segwit transaction: input 0 spends (0xaa.., 0) with one witness item
 * `in0` (64 bytes of 0x55 when NULL), input 1 `op` with the items given; one
 * P2TR output. */
static const uint8_t *IN0;
static size_t IN0_LEN;
static size_t claim_tx(uint8_t *tx, const uint8_t op_txid[32], uint32_t op_vout, const uint8_t *const *items,
                       const size_t *lens, size_t n_items)
{
    size_t at = 0;
    tx[at++] = 3; tx[at++] = 0; tx[at++] = 0; tx[at++] = 0;
    tx[at++] = 0; tx[at++] = 1;                      /* marker, flag */
    tx[at++] = 2;
    memset(tx + at, 0xaa, 32); at += 32;
    memset(tx + at, 0, 4); at += 4;
    tx[at++] = 0;
    memset(tx + at, 0xff, 4); at += 4;
    memcpy(tx + at, op_txid, 32); at += 32;
    tx[at++] = (uint8_t)op_vout; tx[at++] = 0; tx[at++] = 0; tx[at++] = 0;
    tx[at++] = 0;
    tx[at++] = 1; tx[at++] = 0; tx[at++] = 0; tx[at++] = 0;
    tx[at++] = 1;
    memset(tx + at, 0, 8); tx[at] = 0x10; tx[at + 1] = 0x27; at += 8;
    tx[at++] = 34; tx[at++] = 0x51; tx[at++] = 0x20;
    memset(tx + at, 0xcd, 32); at += 32;
    tx[at++] = 1;                                    /* input 0: one item */
    if (IN0) { tx[at++] = (uint8_t)IN0_LEN; memcpy(tx + at, IN0, IN0_LEN); at += IN0_LEN; }
    else { tx[at++] = 64; memset(tx + at, 0x55, 64); at += 64; }
    tx[at++] = (uint8_t)n_items;
    for (size_t i = 0; i < n_items; i++) {
        tx[at++] = (uint8_t)lens[i];
        memcpy(tx + at, items[i], lens[i]);
        at += lens[i];
    }
    memset(tx + at, 0, 4); at += 4;
    return at;
}

static void test_secret_scan(void)
{
    uint8_t tx[1024], out[32], sig[64], script[40], other[32], payop[32];
    const uint8_t *items[3];
    size_t lens[3], len;
    router_cfg(&(gz_xh_cfg_t){ 0 });
    memset(sig, 0x77, 64);
    memset(script, 0x63, 40);
    fill(other, 0x5f);
    fill(payop, 0xc1);
    items[0] = sig; lens[0] = 64;
    items[1] = SECRET; lens[1] = 32;
    items[2] = script; lens[2] = 40;
    len = claim_tx(tx, payop, 2, items, lens, 3);
    CHECK(gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out) && memcmp(out, SECRET, 32) == 0);
    CHECK(!gz_xh_secret(tx, len, payop, 1, HASH, tr_sha256, out));      /* another output */
    CHECK(!gz_xh_secret(tx, len, other, 2, HASH, tr_sha256, out));
    CHECK(!gz_xh_secret(tx, len, payop, 2, other, tr_sha256, out));     /* another hash */
    CHECK(!gz_xh_secret(tx, len - 5, payop, 2, HASH, tr_sha256, out));  /* truncated */
    CHECK(!gz_xh_secret(tx, len + 1, payop, 2, HASH, tr_sha256, out));  /* trailing bytes */
    CHECK(!gz_xh_secret(NULL, len, payop, 2, HASH, tr_sha256, out));
    CHECK(!gz_xh_secret(tx, len, payop, 2, HASH, NULL, out));
    /* a 32-byte item that is not the secret */
    items[1] = other;
    len = claim_tx(tx, payop, 2, items, lens, 3);
    CHECK(!gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out));
    /* the secret in the OTHER input's witness: not this spend's */
    IN0 = SECRET;
    IN0_LEN = 32;
    len = claim_tx(tx, payop, 2, items, lens, 3);
    CHECK(!gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out));
    CHECK(gz_xh_secret(tx, len, (const uint8_t[32]){ 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
                                                     0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
                                                     0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa },
                       0, HASH, tr_sha256, out));   /* ... which is input 0's */
    IN0 = NULL;
    /* no witness at all (a legacy serialisation, one input): nothing to find */
    {
        uint8_t legacy[64];
        size_t at = 0;
        legacy[at++] = 2; legacy[at++] = 0; legacy[at++] = 0; legacy[at++] = 0;
        legacy[at++] = 1;
        memcpy(legacy + at, payop, 32); at += 32;
        legacy[at++] = 2; legacy[at++] = 0; legacy[at++] = 0; legacy[at++] = 0;
        legacy[at++] = 0;
        memset(legacy + at, 0xff, 4); at += 4;
        legacy[at++] = 1;
        memset(legacy + at, 0, 8); at += 8;
        legacy[at++] = 0;
        memset(legacy + at, 0, 4); at += 4;
        CHECK(!gz_xh_secret(legacy, at, payop, 2, HASH, tr_sha256, out));
    }
}

/* The classic attack's trigger on the HTLC-timeout: a conflicting spend of
 * its input, the payment output, by the member's direct claim. */
static void test_conflict(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], claim[32], claim2[32], tx[1024], sig[64];
    const uint8_t *items[2];
    size_t lens[2], len;
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_confirmed(&h, 0, 1001, k);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k) && p.level == 1);
    fill(claim, 0xe1);
    fill(claim2, 0xe2);
    memset(sig, 0x44, 64);
    items[0] = sig; lens[0] = 64;
    items[1] = SECRET; lens[1] = 32;
    len = claim_tx(tx, C_TXID, 2, items, lens, 2);
    /* the HTLC-timeout itself spending its input: no conflict */
    gz_xh_spend_seen(&h, C_TXID, 2, H_TXID, 0, 3, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && !s.settle && h.conflicts == 0);
    /* the member's claim in two servers' mempools: settle with the secret at
     * once; the HTLC-timeout pushed again, the increment higher */
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 2, tx, len, 0, &s);
    CHECK(s.settle && memcmp(s.secret, SECRET, 32) == 0);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.level == 1 && s.push.fee == p.fee + 153 && s.push.lock == 1099);
    CHECK(s.alert == GZ_XH_ALERT_NONE);               /* a mempool fact: never an alert */
    CHECK(h.conflicts == 1);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 1, k, s.push.fee));
    /* told again: no second settle, no second push */
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 2, tx, len, 0, &s);
    CHECK(!s.settle && s.push.kind == GZ_XH_PUSH_NONE && h.conflicts == 1);
    /* the claim double-spent away: it vanishes, seen on two servers:
     * suspected, and the HTLC-timeout re-pushed at once (7.3), the
     * increment higher again, before the next block */
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(h.cycling_suspected == 1);
    CHECK(s.push.kind == GZ_XH_PUSH_GONE && s.push.level == 1 && s.push.fee == p.fee + 2u * 153u);
    CHECK(s.push.lock == 1099 && s.alert == GZ_XH_ALERT_NONE && !s.settle);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 1, k, s.push.fee));
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);      /* gone twice counts once, pushes once */
    CHECK(h.cycling_suspected == 1 && s.push.kind == GZ_XH_PUSH_NONE);
    /* the next tip: the climb; a second claim on ONE server, without the
     * secret's bytes: pushed against, not settled; it vanishes: not counted */
    CHECK(push_at(&h, 1101, 0, &p, &alert, k) && p.level == 1);
    gz_xh_spend_seen(&h, C_TXID, 2, claim2, 0, 1, NULL, 0, 0, &s);
    CHECK(!s.settle && s.push.kind == GZ_XH_PUSH_EVICT && h.conflicts == 2);
    gz_xh_spend_gone(&h, C_TXID, 2, claim2, &s);
    CHECK(h.cycling_suspected == 1 && s.push.kind == GZ_XH_PUSH_GONE);
    /* a confirmed claim: TAKEN (a chain fact), once; nothing pushed */
    gz_xh_spend_seen(&h, C_TXID, 2, claim2, 1, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN && s.push.kind == GZ_XH_PUSH_NONE && !s.settle);
    gz_xh_spend_seen(&h, C_TXID, 2, claim2, 2, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_NONE);
    CHECK(!gz_xh_tip(&h, 1102, 0, &p, &alert));      /* the level can no longer confirm: no push */
}

/* A confirmed claim that shows the secret, the first time it is seen: the
 * settle and TAKEN together. */
static void test_taken_with_secret(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], claim[32], tx[1024], sig[64];
    const uint8_t *items[2];
    size_t lens[2], len;
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_confirmed(&h, 0, 1001, k);
    fill(claim, 0xe3);
    memset(sig, 0x45, 64);
    items[0] = sig; lens[0] = 64;
    items[1] = SECRET; lens[1] = 32;
    len = claim_tx(tx, C_TXID, 2, items, lens, 2);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 1, 1, tx, len, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN && s.settle && memcmp(s.secret, SECRET, 32) == 0);
    CHECK(h.conflicts == 0 && s.push.kind == GZ_XH_PUSH_NONE);
}

/* Past the date: PAST once, a chain fact; the pushes go on at the estimate
 * (the HTLC-timeout still recovers the payment), never a climb. */
static void test_past(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    uint8_t alert, k[32];
    router_cfg(&c);
    c.deadline = 1104;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_confirmed(&h, 0, 1001, k);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k) && p.kind == GZ_XH_PUSH_CLIMB);
    CHECK(push_at(&h, 1103, 0, &p, &alert, k) && p.kind == GZ_XH_PUSH_CLIMB && alert == GZ_XH_ALERT_NONE);
    /* tip 1,104: tip + 1 past the date, the date can no longer be met */
    CHECK(push_at(&h, 1104, 0, &p, &alert, k));
    CHECK(p.kind == GZ_XH_PUSH_PLAIN && p.fee == start1(110) && alert == GZ_XH_ALERT_PAST);
    CHECK(push_at(&h, 1105, 0, &p, &alert, k) && p.kind == GZ_XH_PUSH_PLAIN && alert == GZ_XH_ALERT_NONE);
    CHECK(p.lock == 1105);
}

/* No climb in the operator's budget: the estimate every block, a fresh txid, the
 * eviction increment, never a climb. */
static void test_no_budget(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32];
    router_cfg(&c);
    c.budget.early_bp = c.budget.late_bp = 0;
    c.budget.max_sat = 100000;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    for (uint32_t t = 1000; t < 1020; t++) {
        CHECK(push_at(&h, t, 0, &p, &alert, k));
        CHECK(p.kind == GZ_XH_PUSH_PLAIN && p.fee == 20 && p.lock == t);
    }
    CHECK(push_at(&h, 1020, 2000, &p, &alert, k) && p.fee == start0(2000));   /* the estimate read afresh */
    fill(foe, 0xf3);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 2000, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == start0(2000) + 153);
}

/* Fresh txids: the same child is never recorded twice. */
static void test_fresh(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    uint8_t alert, k[32];
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(gz_xh_tip(&h, 1000, 0, &p, &alert));
    child_id(k);
    CHECK(gz_xh_pushed(&h, 0, k, p.fee));
    CHECK(gz_xh_tip(&h, 1001, 0, &p, &alert));
    CHECK(!gz_xh_pushed(&h, 0, k, p.fee));           /* not fresh: never sent again */
    CHECK(!gz_xh_pushed(&h, 9, k, p.fee));           /* no such level */
    child_id(k);
    CHECK(gz_xh_pushed(&h, 0, k, p.fee));
}

/* A restart: the children from the journal; what a confirmed level paid
 * from the anchor's spender, or the most any paid when it is not known. */
static void test_restore(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    uint8_t alert, a[32], b[32], d[32];
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    child_id(a);
    child_id(b);
    child_id(d);
    gz_xh_restore(&h, 0, a, 20);
    gz_xh_restore(&h, 0, b, 900);
    gz_xh_restore(&h, 0, a, 20);                     /* twice: once */
    CHECK(h.lv[0].n_ring == 2);
    gz_xh_confirmed(&h, 0, 1003, a);
    CHECK(gz_xh_paid(&h) == 20);
    gz_xh_confirmed(&h, 0, 1003, NULL);              /* buried, spender not followed: the most */
    CHECK(gz_xh_paid(&h) == 900);
    gz_xh_confirmed(&h, 0, 1003, d);                 /* not ours: nothing */
    CHECK(gz_xh_paid(&h) == 0);
    /* L from the due tip and the heights: lost 2 before the commitment confirmed */
    CHECK(!gz_xh_tip(&h, 1010, 0, &p, &alert));
    CHECK(h.path.L == 2);
    /* a reorganisation puts the commitment back: it is the level pushed */
    gz_xh_confirmed(&h, 0, 0, NULL);
    CHECK(gz_xh_tip(&h, 1011, 0, &p, &alert) && p.level == 0);
    CHECK(h.path.L == 11);
    /* the ring: eleven children, the first confirming: its own fee, from the
     * most a child that left the ring paid */
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    for (uint32_t i = 0; i < 11; i++) {
        uint8_t x[32];
        child_id(x);
        if (i == 0) memcpy(a, x, 32);
        gz_xh_restore(&h, 0, x, 100u + i);
    }
    gz_xh_confirmed(&h, 0, 1001, a);
    CHECK(gz_xh_paid(&h) == 102);                    /* children 0..2 left the ring: at most 102 */
}

/* The operator's ceiling binds: 2,000 sat for the whole path. The share less
 * one increment caps each push; what a confirmed level paid comes off the
 * next level's share; an eviction never passes the share. */
static void test_ceiling(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32];
    router_cfg(&c);
    c.budget.max_sat = 2000;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    for (uint32_t t = 1000; t <= 1005; t++) CHECK(push_at(&h, t, 0, &p, &alert, k) && p.kind == GZ_XH_PUSH_CLIMB);
    CHECK(h.path.L == 5);
    CHECK(p.fee == 847);                             /* 1,565 at L = 5, capped: 2,000 / 2 - 153 */
    gz_xh_confirmed(&h, 0, 1006, k);
    CHECK(gz_xh_paid(&h) == 847);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k) && p.level == 1 && p.kind == GZ_XH_PUSH_CLIMB);
    CHECK(p.fee == 1000);                            /* 1,102 at L = 5, capped: 2,000 - 847 - 153 */
    /* an eviction never passes the share: the caller rebuilt the capped
     * child one sat dearer (not fresh), the increment stops at the share */
    router_cfg(&c);
    c.budget.max_sat = 2000;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    for (uint32_t t = 1000; t <= 1005; t++) CHECK(gz_xh_tip(&h, t, 0, &p, &alert));
    CHECK(p.fee == 847);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 0, k, p.fee + 1u));
    fill(foe, 0xf4);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == 1000);   /* not 848 + 153 */
}

/* The bid prices every remaining level: an HTLC-timeout dearer than the
 * commitment (600 vB here) decides whether the whole path still fits. */
static void test_level_fee(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    uint8_t alert;
    router_cfg(&c);
    c.budget.max_sat = 2000;
    c.level[1].vsize = 600;
    CHECK(gz_xh_begin(&h, &c, 1000, 1500));
    /* 1.5 sat/vB: the commitment's child 650, the HTLC-timeout's 1,130 > 2,000 / 2 */
    CHECK(gz_xh_tip(&h, 1000, 1500, &p, &alert) && p.kind == GZ_XH_PUSH_PLAIN && p.fee == 650);
    /* 1.3 sat/vB: 979 fits */
    CHECK(gz_xh_begin(&h, &c, 1000, 1300));
    CHECK(gz_xh_tip(&h, 1000, 1300, &p, &alert) && p.kind == GZ_XH_PUSH_CLIMB && p.fee == 559);
}

/* The relay increment is the caller's: 2 sat/vB, +306 on an eviction. */
static void test_increment(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32];
    router_cfg(&c);
    c.incr_relay = 2000;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k) && p.fee == 20);
    fill(foe, 0xf5);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == 20 + 306);
}

/* What is not an eviction: a foreign spend before any child of ours is out,
 * on a level already confirmed, on the host's keyed anchor, a confirmed one,
 * or the same spender at a later tip. */
static void test_not_evictions(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32], foe2[32], foe3[32];
    router_cfg(&c);
    fill(foe, 0xf6);
    fill(foe2, 0xf7);
    fill(foe3, 0xf8);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);   /* nothing of ours out yet */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_spend_seen(&h, C_TXID, 3, foe2, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT);
    CHECK(push_at(&h, 1001, 0, &p, &alert, k) && p.level == 0);
    gz_xh_spend_seen(&h, C_TXID, 3, foe2, 0, 1, NULL, 0, 0, &s);  /* the same spender, a later tip */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_seen(&h, C_TXID, 3, foe3, 1, 1, NULL, 0, 0, &s);  /* a new spender, confirmed */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_confirmed(&h, 0, 1002, k);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);   /* the level is confirmed */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k) && p.level == 1);
    gz_xh_spend_seen(&h, H_TXID, 1, foe, 0, 1, NULL, 0, 0, &s);   /* the keyed anchor: the host's own */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
}

/* A conflict told first by one server, then by two: suspected once it vanishes. */
static void test_servers_grow(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], claim[32];
    router_cfg(&c);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_confirmed(&h, 0, 1001, k);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k));
    fill(claim, 0xe4);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 1, NULL, 0, 0, &s);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 2, NULL, 0, 0, &s);
    CHECK(h.conflicts == 1);
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(h.cycling_suspected == 1);
}

/* Every push bounded (rev260a M1, rev260b M2): a 2,000-sat payment, the
 * operator's ceiling 1,000, no climb, at 500 sat/vB: the estimate's child
 * (226,470) would be 113 times the ceiling, so nothing is pushed and `held`
 * counts it once a tip; the bound to the sat; a child above it refused. */
static void test_bound(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32];
    router_cfg(&c);
    c.stake = 2000;
    c.budget.early_bp = c.budget.late_bp = 0;
    c.budget.max_sat = 1000;
    CHECK(gz_xh_begin(&h, &c, 1000, 500000));
    CHECK(start0(500000) == 226470);
    CHECK(!gz_xh_tip(&h, 1000, 500000, &p, &alert) && p.kind == GZ_XH_PUSH_NONE && h.held == 1);
    CHECK(!gz_xh_tip(&h, 1000, 2000, &p, &alert) && h.held == 1);   /* once a tip */
    /* min(stake, max_sat) = 1,000 exactly: pushed; one sat over: held */
    CHECK(start0(2273) == 1000 && start0(2275) == 1001);
    CHECK(gz_xh_tip(&h, 1001, 2273, &p, &alert) && p.kind == GZ_XH_PUSH_PLAIN && p.fee == 1000);
    child_id(k);
    CHECK(!gz_xh_pushed(&h, 0, k, 1001));            /* one sat dearer than the bound: never sent */
    CHECK(gz_xh_pushed(&h, 0, k, 1000));
    CHECK(!gz_xh_tip(&h, 1002, 2275, &p, &alert) && h.held == 2);
    /* the eviction push at the bound: the same fee (a block back), never past it */
    fill(foe, 0xf9);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == 1000 && h.held == 2);
    /* the stake binds when it is the smaller: stake 900 */
    c.stake = 900;
    CHECK(gz_xh_begin(&h, &c, 1000, 2000));
    CHECK(start0(2000) == 876 && start0(2100) == 922);
    CHECK(gz_xh_tip(&h, 1000, 2000, &p, &alert) && p.fee == 876);
    CHECK(!gz_xh_tip(&h, 1001, 2100, &p, &alert) && h.held == 1);
    /* what a confirmed level paid comes off: the HTLC-timeout's room is
     * 900 - 876 = 24 */
    child_id(k);
    CHECK(gz_xh_pushed(&h, 0, k, 876));
    gz_xh_confirmed(&h, 0, 1002, k);
    CHECK(start1(110) == 35);
    CHECK(!gz_xh_tip(&h, 1100, 0, &p, &alert) && h.held == 2);
    /* a child from the journal dearer than the bound: no eviction push */
    router_cfg(&c);
    c.stake = 2000;
    c.budget.early_bp = c.budget.late_bp = 0;
    c.budget.max_sat = 1000;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    child_id(k);
    gz_xh_restore(&h, 0, k, 5000);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && h.held == 1);
    fill(foe, 0xfb);
    gz_xh_spend_seen(&h, C_TXID, 1, foe, 0, 1, NULL, 0, 0, &s);   /* another spender: once a tip */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && h.held == 1);
}

/* The host's absolute fee cap on the package (the level's own fee and the
 * child): 500 sat. The climb stops at 470 (500 less the commitment's 30),
 * a level whose own fee is above the cap is never pushed. */
static void test_fee_cap(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], foe[32];
    router_cfg(&c);
    c.fee_cap = 500;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    for (uint32_t t = 1000; t <= 1003; t++) CHECK(push_at(&h, t, 0, &p, &alert, k) && p.fee == start0(110u << (t - 1000)));
    CHECK(p.fee == 369);
    CHECK(push_at(&h, 1004, 0, &p, &alert, k) && p.kind == GZ_XH_PUSH_CLIMB && p.fee == 470);   /* 768 capped */
    CHECK(start0(110u << 4) == 768);
    fill(foe, 0xfa);
    gz_xh_spend_seen(&h, C_TXID, 3, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == 470);   /* not 470 + 153 */
    child_id(k);
    CHECK(!gz_xh_pushed(&h, 0, k, 471));
    /* the default cap (GZ_FC_DEFAULT_SAT) when none is set */
    router_cfg(&c);
    c.budget.early_bp = c.budget.late_bp = 0;
    c.budget.max_sat = UINT64_MAX;
    c.stake = 1000000;
    CHECK(gz_xh_begin(&h, &c, 1000, 22075));
    CHECK(start0(22075) == 10000 - 30 && start0(22076) == 9971);
    CHECK(gz_xh_tip(&h, 1000, 22075, &p, &alert) && p.fee == 9970);
    CHECK(!gz_xh_tip(&h, 1001, 22076, &p, &alert) && h.held == 1);
    /* the level's own fee above the cap: nothing */
    router_cfg(&c);
    c.fee_cap = 29;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(!gz_xh_tip(&h, 1000, 0, &p, &alert) && h.held == 1);
}

/* The conflict's disappearance (7.3): re-pushed at once, once a tip, only
 * for the spender reported; not for a level not yet valid or with no child
 * of ours out. */
static void test_gone(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], claim[32], claim2[32], other[32];
    router_cfg(&c);
    fill(claim, 0xa1);
    fill(claim2, 0xa2);
    fill(other, 0xa3);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_confirmed(&h, 0, 1001, k);
    /* a claim in the D window, before the HTLC-timeout is valid: no push,
     * neither on the conflict nor when it vanishes */
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k) && p.level == 1 && p.fee == 35);
    /* vanished without a conflict reported, or another spender: nothing */
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.fee == 35 + 153);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 1, k, s.push.fee));
    gz_xh_spend_gone(&h, C_TXID, 2, other, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && h.conflict_on);
    gz_xh_spend_gone(&h, C_TXID, 3, claim, &s);      /* another output */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && h.conflict_on);
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_GONE && s.push.fee == 35 + 2u * 153u && s.push.lock == 1099 && !h.conflict_on);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 1, k, s.push.fee));
    /* cycled again in the same tip: the eviction and the re-push already
     * spent their one a tip (D-cyc-10) */
    gz_xh_spend_seen(&h, C_TXID, 2, claim2, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_gone(&h, C_TXID, 2, claim2, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    /* the next tip: both again (a spender not pushed against before) */
    CHECK(push_at(&h, 1101, 0, &p, &alert, k));
    gz_xh_spend_seen(&h, C_TXID, 2, other, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT);
    gz_xh_spend_gone(&h, C_TXID, 2, other, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_GONE && s.push.lock == 1100);
    gz_xh_spend_gone(NULL, C_TXID, 2, claim, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_gone(&h, C_TXID, 2, NULL, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
}

/* TAKEN and reorganisations (4.3; rev260a L2, rev260b M3): one confirmation
 * (the host's own node) alerts TAKEN and pauses the pushes; reorganised back
 * into the mempool or out altogether, UNTAKEN, the pushes resume at once and
 * at the next tip; confirmed again, TAKEN again. */
static void test_taken_reorg(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k[32], claim[32], other[32];
    router_cfg(&c);
    fill(claim, 0xb1);
    fill(other, 0xb2);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k));
    gz_xh_confirmed(&h, 0, 1001, k);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k));
    CHECK(GZ_XH_TAKEN_CONF == 1u);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 1, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN && h.taken_on && s.push.kind == GZ_XH_PUSH_NONE);
    CHECK(!gz_xh_tip(&h, 1101, 0, &p, &alert));      /* paused */
    gz_xh_spend_seen(&h, C_TXID, 2, other, 0, 1, NULL, 0, 0, &s);   /* another spender while taken */
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && s.alert == GZ_XH_ALERT_NONE && h.taken_on);
    gz_xh_spend_gone(&h, C_TXID, 2, other, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && s.alert == GZ_XH_ALERT_NONE && h.taken_on);
    /* reorganised back into the mempool: UNTAKEN, a conflict again, pushed at once */
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_UNTAKEN && !h.taken_on);
    CHECK(s.push.kind == GZ_XH_PUSH_EVICT && s.push.level == 1);
    child_id(k);
    CHECK(gz_xh_pushed(&h, 1, k, s.push.fee));
    CHECK(push_at(&h, 1102, 0, &p, &alert, k) && p.level == 1);   /* the tip pushes resume */
    /* confirmed again: TAKEN again, once */
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 1, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 3, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_NONE);
    /* reorganised out and gone: UNTAKEN and the re-push at once */
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(s.alert == GZ_XH_ALERT_UNTAKEN && !h.taken_on);
    CHECK(s.push.kind == GZ_XH_PUSH_GONE && s.push.level == 1 && s.push.fee == p.fee + 153);
    CHECK(gz_xh_tip(&h, 1103, 0, &p, &alert) && p.level == 1);
    /* a different confirmed spender: TAKEN for it */
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 1, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN);
    gz_xh_spend_seen(&h, C_TXID, 2, other, 1, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN && memcmp(h.taken_txid, other, 32) == 0);
}

/* A push again needs the level valid now and no taking spend confirmed: a
 * reorganisation that confirms the commitment later moves the
 * HTLC-timeout's CSV past the tip; a keyless anchor on the contested level
 * spent while its input is taken. */
static void test_again_guards(void)
{
    gz_xh_t h;
    gz_xh_cfg_t c;
    gz_xh_push_t p;
    gz_xh_seen_t s;
    uint8_t alert, k0[32], k[32], claim[32], foe[32];
    router_cfg(&c);
    fill(claim, 0xc5);
    fill(foe, 0xc6);
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k0));
    gz_xh_confirmed(&h, 0, 1001, k0);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k) && p.level == 1);
    gz_xh_confirmed(&h, 0, 0, NULL);                 /* reorganised: mined again at 1,095, valid at 1,105 */
    gz_xh_confirmed(&h, 0, 1095, k0);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE && h.conflict_on);
    gz_xh_spend_gone(&h, C_TXID, 2, claim, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    CHECK(!gz_xh_tip(&h, 1103, 0, &p, &alert));
    CHECK(gz_xh_tip(&h, 1104, 0, &p, &alert) && p.level == 1);
    /* a keyless anchor on the HTLC-timeout, spent while its input is taken */
    router_cfg(&c);
    c.level[1].keyless = 1;
    CHECK(gz_xh_begin(&h, &c, 1000, 0));
    CHECK(push_at(&h, 1000, 0, &p, &alert, k0));
    gz_xh_confirmed(&h, 0, 1001, k0);
    CHECK(push_at(&h, 1100, 0, &p, &alert, k));
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 1, 1, NULL, 0, 0, &s);
    CHECK(s.alert == GZ_XH_ALERT_TAKEN);
    gz_xh_spend_seen(&h, H_TXID, 1, foe, 0, 1, NULL, 0, 0, &s);
    CHECK(s.push.kind == GZ_XH_PUSH_NONE);
    gz_xh_spend_seen(&h, C_TXID, 2, claim, 0, 1, NULL, 0, 0, &s);   /* back in the mempool */
    CHECK(s.alert == GZ_XH_ALERT_UNTAKEN && s.push.kind == GZ_XH_PUSH_EVICT);
}

/* The secret is written only when the whole transaction parses. */
static void test_secret_untouched(void)
{
    uint8_t tx[1024], out[32], sig[64], payop[32], zero32[32];
    const uint8_t *items[2];
    size_t lens[2], len;
    router_cfg(&(gz_xh_cfg_t){ 0 });
    memset(sig, 0x79, 64);
    memset(zero32, 0, 32);
    fill(payop, 0xc1);
    items[0] = sig; lens[0] = 64;
    items[1] = SECRET; lens[1] = 32;
    len = claim_tx(tx, payop, 2, items, lens, 2);
    memset(out, 0, 32);
    CHECK(!gz_xh_secret(tx, len - 1u, payop, 2, HASH, tr_sha256, out));   /* the lock time cut short */
    CHECK(memcmp(out, zero32, 32) == 0);
    CHECK(gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out) && memcmp(out, SECRET, 32) == 0);
}

/* The secret is a 32-byte item exactly; a serialisation whose flag is not 1
 * is not a witness one. */
static void test_secret_strict(void)
{
    uint8_t tx[1024], out[32], sig[64], longer[33], payop[32];
    const uint8_t *items[2];
    size_t lens[2], len;
    router_cfg(&(gz_xh_cfg_t){ 0 });
    memset(sig, 0x78, 64);
    fill(payop, 0xc1);
    memcpy(longer, SECRET, 32);
    longer[32] = 0x01;
    items[0] = sig; lens[0] = 64;
    items[1] = longer; lens[1] = 33;
    len = claim_tx(tx, payop, 2, items, lens, 2);
    CHECK(!gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out));      /* 33 bytes: not the secret */
    items[1] = SECRET; lens[1] = 32;
    len = claim_tx(tx, payop, 2, items, lens, 2);
    CHECK(gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out));
    tx[5] = 2;                                       /* flag 2: no witness serialisation */
    CHECK(!gz_xh_secret(tx, len, payop, 2, HASH, tr_sha256, out));
}

int main(void)
{
    test_bound();
    test_fee_cap();
    test_gone();
    test_taken_reorg();
    test_secret_untouched();
    test_again_guards();
    test_ceiling();
    test_level_fee();
    test_increment();
    test_not_evictions();
    test_servers_grow();
    test_secret_strict();
    test_begin();
    test_calm();
    test_carried();
    test_evict();
    test_secret_scan();
    test_conflict();
    test_taken_with_secret();
    test_past();
    test_no_budget();
    test_fresh();
    test_restore();
    return check_done();
}
