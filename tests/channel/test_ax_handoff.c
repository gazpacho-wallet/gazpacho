/* SPDX-License-Identifier: MIT */
/* The penalties (AX-1, spec/safety-rule.md 3b) handed on from the journal:
 * to a tower, sealed in a state blob (gz_twc_state_build), and to the locked
 * watcher's penalty file, watch.gzp (gz_chpf_encode writes an entry,
 * gz_chpf_decode reads one back). Each hand-off is an entry point of AX-R1
 * ("nor hands to a tower or the watcher"): each asks the register first,
 * before any other check, and refuses with an error of its own when the
 * register does not admit AX-1 (review a M2, fix round 1).
 *
 * Built twice: ctest channel_ax_handoff (the full register: each answers by
 * its own checks, as before) and ax_drop_handoff_1 (GZ_AX_TEST_DROP=1, the
 * register compiled without AX-1: each refuses for the family). The same
 * inputs go to both, so the difference is the register alone. A valid
 * entry is sealed and filed by test_channel_blob and test_channel_pfile.
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/autospend.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/channel_watch.h"
#include "gazpacho/tower_chan.h"
#include "../check.h"

#include <stdlib.h>
#include <string.h>

static void handoffs(void)
{
    gz_chpf_entry_t *e = calloc(1, sizeof *e), *back = calloc(1, sizeof *back);
    uint8_t *pt = calloc(1, 1u << 16), buf[64];
    static const uint8_t junk[8] = {2, 0, 1, 7};
    size_t len = 99;
    int sb;
    gz_chpf_err_t en, de;
    CHECK(e && back && pt);
    if (!e || !back || !pt) return;
    e->n_pen = 0;   /* no penalties: not one commitment's ladders */
    sb = gz_twc_state_build(e, 144, pt);
    en = gz_chpf_encode(e, buf, sizeof buf, &len);
    de = gz_chpf_decode(junk, sizeof junk, back);
#ifdef GZ_AX_TEST_DROP
    CHECK(gz_ax_admit(GZ_AX_PENALTY) == GZ_AX_E_UNREGISTERED);
    CHECK(sb == -2);                                     /* the tower gets no blob */
    CHECK(en == GZ_CHPF_E_FAMILY && len == 0);           /* watch.gzp gets no entry */
    CHECK(de == GZ_CHPF_E_FAMILY);                       /* and reads none back */
#else
    CHECK(gz_ax_admit(GZ_AX_PENALTY) == GZ_AX_OK);
    CHECK(sb == -1);                                     /* refused by the profile's shape */
    CHECK(en != GZ_CHPF_OK && en != GZ_CHPF_E_FAMILY && len == 0);
    CHECK(de != GZ_CHPF_OK && de != GZ_CHPF_E_FAMILY);
#endif
    free(e);
    free(back);
    free(pt);
}

int main(void)
{
    RUN_COUNTED(handoffs);
    return check_done();
}
