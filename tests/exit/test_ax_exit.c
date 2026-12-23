/* SPDX-License-Identifier: MIT */
/* The distribution transaction (AX-9, spec/safety-rule.md 3b and 3b.1) at the
 * exit engine's entry points: the payouts_held record made (gz_xe_held_make),
 * set and journaled (gz_xe_set_payouts), replayed from the journal (gz_xe_load)
 * and handed to the locked watcher's bundle (gz_xb_entry, watch.gzw). The
 * held record carries exactly one distribution, so a build whose register
 * does not admit AX-9 refuses the record at each of them, first, before any
 * other check, with an error of its own (review b H-1, fix round 1).
 *
 * Built four times: ctest exit_ax (the full register: each entry point
 * answers as before, by its own checks) and ctests ax_drop_exit_5, _8 and _9
 * (GZ_AX_TEST_DROP, the register compiled without AX-5, the payouts, AX-8,
 * the leaf transaction, or AX-9, the distribution: each refuses for the
 * family). The same inputs go to every build, so the difference is the
 * register alone.
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/autospend.h"
#include "gazpacho/envelope.h"
#include "gazpacho/exit_bundle.h"
#include "gazpacho/exit_engine.h"
#include "../check.h"

#include <stdlib.h>
#include <string.h>

static const uint8_t SCOPE[32] = {0x5c, 0x5c, 0x5c};
static gz_xe_t X;
static gz_xe_held_t H;
static uint8_t REC[512], OUT[4096];
static gz_action_t SLOTS[8];
static uint8_t BYTES[8192];

static int no_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)ctx; (void)tx; (void)len; (void)amount; (void)script;
    return 1;
}

/* A payouts_held record of this factory whose body is not a held set: the scope, then one byte. */
static gz_bytes_t junk_held(void)
{
    size_t at = 0;
    gz_bytes_t b;
    static const uint8_t one = 1;
    CHECK(gz_rec_put(REC, sizeof REC, &at, 0, SCOPE, 32) == GZ_OK);
    CHECK(gz_rec_put(REC, sizeof REC, &at, 2, &one, 1) == GZ_OK);
    b.data = REC;
    b.len = at;
    return b;
}

static void entry_points(void)
{
    gz_record_t rec;
    gz_action_list_t out;
    gz_tree_t *t = calloc(1, sizeof *t);
    gz_payouts_t *ps = calloc(1, sizeof *ps);
    static const uint8_t scripts[1][34] = {{0x51, 0x20}};
    static const uint8_t sigs[1][64], leaf[64];
    int refused = -1;
    size_t len = 0;
    gz_status_t st;
    gz_xe_held_err_t he;
    gz_xb_err_t xe;
    CHECK(t && ps);
    if (!t || !ps) return;
    t->n_members = 1;
    t->n_nodes = 1;
    ps->n_members = 1;
    ps->n = 0;
    he = gz_xe_held_make(SCOPE, t, ps, scripts, 0, sigs, leaf, no_verify, NULL, &H);
    CHECK(gz_xe_init(&X, SCOPE, NULL) == GZ_OK);
    rec.type = GZ_XE_REC_PAYOUTS_HELD;
    rec.bytes = junk_held();
    {
        gz_batch_id_t at;
        memset(&at, 0, sizeof at);
        st = gz_xe_load(&X, &rec, at);
    }
    gz_action_list_init(&out, SLOTS, 8, BYTES, sizeof BYTES);
    memset(&H, 0, sizeof H);
    memcpy(H.scope, SCOPE, 32);
    gz_status_t sp = gz_xe_set_payouts(&X, &H, &out, &refused);
    xe = gz_xb_entry(SCOPE, rec.bytes, rec.bytes, OUT, sizeof OUT, &len);
#ifdef GZ_AX_TEST_DROP
    CHECK(gz_ax_admit(GZ_AX_TEST_DROP) == GZ_AX_E_UNREGISTERED && !gz_xe_held_admitted());
    CHECK(he == GZ_XE_HELD_FAMILY);
    CHECK(st == GZ_ERR_VERSION);                           /* another build's record: nothing of it acted on */
    CHECK(sp == GZ_OK && refused == GZ_XE_REFUSED_FAMILY && out.count == 0);
    CHECK(xe == GZ_XB_FAMILY && len == 0);
#else
    CHECK(gz_ax_admit(GZ_AX_DISTRIBUTION) == GZ_AX_OK && gz_xe_held_admitted());
    CHECK(he != GZ_XE_HELD_OK && he != GZ_XE_HELD_FAMILY); /* refused by its own checks */
    CHECK(st == GZ_ERR_CORRUPT);
    CHECK(sp != GZ_OK || refused != GZ_XE_REFUSED_FAMILY);
    CHECK(xe == GZ_XB_CORRUPT);
#endif
    free(t);
    free(ps);
}

int main(void)
{
    RUN_COUNTED(entry_points);
    return check_done();
}
