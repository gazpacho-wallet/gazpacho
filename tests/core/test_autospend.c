/* SPDX-License-Identifier: MIT */
/* The register of automatic pre-signed spends (gazpacho/autospend.h;
 * spec/safety-rule.md 3b; owner ruling 9): its own lookups. The register
 * against the spec's table and the map is ctest ax_register's; each entry
 * point's refusal is its own test's (test_signer_chan_sign, ax_drop_signer_1
 * and _2, tower_member, hostile_hh18_auto_unregistered).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/autospend.h"
#include "../check.h"
#include <string.h>

/* labels 1 to 21 in order, each once; names as the X-macro gives them */
static void table(void)
{
    size_t n = 0, i;
    const gz_ax_family_t *f = gz_ax_families(&n);
    CHECK(f != NULL && n == 21 && n == (size_t)(GZ_AX_END_ - 1));
    for (i = 0; i < n; i++) {
        CHECK(f[i].label == i + 1);
        CHECK(gz_ax_family(f[i].label) == &f[i]);
        CHECK(f[i].name && f[i].map_rows && f[i].map_rows[0]);
        CHECK(f[i].state == GZ_AX_ST_IN_CODE || f[i].state == GZ_AX_ST_PLANNED);
    }
    CHECK(gz_ax_families(NULL) == f);
    CHECK(strcmp(gz_ax_family(GZ_AX_PENALTY)->name, "PENALTY") == 0);
    CHECK(strcmp(gz_ax_family(GZ_AX_HOST_SWEEP)->name, "HOST_SWEEP") == 0);
    CHECK(strcmp(gz_ax_family(GZ_AX_PAYOUT)->map_rows, "3 5") == 0);
    /* the rows the definition admits through the counterparty (fix round 1, a M1 and b M-1) */
    CHECK(strcmp(gz_ax_family(GZ_AX_HOST_HTLC)->map_rows, "9 10") == 0);
    CHECK(strcmp(gz_ax_family(GZ_AX_TIMED_VERSION)->map_rows, "4") == 0);
    CHECK(strcmp(gz_ax_family(GZ_AX_RENEWAL)->map_rows, "21") == 0);
    CHECK(strcmp(gz_ax_family(GZ_AX_DESTROY_TIMEOUT)->map_rows, "22") == 0);
    CHECK(strcmp(gz_ax_family(GZ_AX_HELD_CLOSE)->map_rows, "29") == 0);
}

/* fail-closed: only the nine families signed today are admitted (b H-1: the distribution is signed today; a M1,
 * b M-1: the host's HTLC second stages and the withheld co-signed close are too) */
static void admit(void)
{
    uint32_t l;
    unsigned ok = 0, planned = 0;
    for (l = 1; l < GZ_AX_END_; l++) {
        gz_ax_err_t e = gz_ax_admit(l);
        CHECK(e == (gz_ax_family(l)->state == GZ_AX_ST_IN_CODE ? GZ_AX_OK : GZ_AX_E_PLANNED));
        ok += e == GZ_AX_OK;
        planned += e == GZ_AX_E_PLANNED;
    }
    CHECK(ok == 9 && planned == 12);
    CHECK(gz_ax_admit(GZ_AX_PENALTY) == GZ_AX_OK && gz_ax_admit(GZ_AX_CLAIM) == GZ_AX_OK);
    CHECK(gz_ax_admit(GZ_AX_LATE) == GZ_AX_E_PLANNED && gz_ax_admit(GZ_AX_COVER) == GZ_AX_E_PLANNED);
    CHECK(gz_ax_admit(GZ_AX_BACKED) == GZ_AX_E_PLANNED && gz_ax_admit(GZ_AX_DISTRIBUTION) == GZ_AX_OK);
    CHECK(gz_ax_admit(GZ_AX_HOST_HTLC) == GZ_AX_OK && gz_ax_admit(GZ_AX_HELD_CLOSE) == GZ_AX_OK);
    CHECK(gz_ax_admit(GZ_AX_TIMED_VERSION) == GZ_AX_E_PLANNED && gz_ax_admit(GZ_AX_RENEWAL) == GZ_AX_E_PLANNED &&
          gz_ax_admit(GZ_AX_DESTROY_TIMEOUT) == GZ_AX_E_PLANNED);
    /* unknown labels: 0, one past the end, and wide values a 16-bit field cannot hold */
    CHECK(gz_ax_admit(GZ_AX_NONE) == GZ_AX_E_UNREGISTERED && gz_ax_family(GZ_AX_NONE) == NULL);
    CHECK(gz_ax_admit(GZ_AX_END_) == GZ_AX_E_UNREGISTERED && gz_ax_family(GZ_AX_END_) == NULL);
    CHECK(gz_ax_admit(0x7e57u) == GZ_AX_E_UNREGISTERED);
    CHECK(gz_ax_admit(0x10001u) == GZ_AX_E_UNREGISTERED && gz_ax_family(0x10001u) == NULL);
    CHECK(gz_ax_admit(0xffffffffu) == GZ_AX_E_UNREGISTERED);
}

/* the compile-time label: every family signed today passes the assertion (a planned one would not build) */
GZ_AX_LABEL(PENALTY);
GZ_AX_LABEL(CLAIM);
GZ_AX_LABEL(PAYOUT);
GZ_AX_LABEL(TREE);
GZ_AX_LABEL(ANCHOR_CHILD);
GZ_AX_LABEL(HOST_COMMIT);
GZ_AX_LABEL(DISTRIBUTION);
GZ_AX_LABEL(HOST_HTLC);
GZ_AX_LABEL(HELD_CLOSE);

int main(void)
{
    table();
    admit();
    CHECK(GZ_AX_IN_CODE_LATE == 0 && GZ_AX_IN_CODE_BACKED == 0 && GZ_AX_IN_CODE_PENALTY == 1);
    CHECK(GZ_AX_IN_CODE_DISTRIBUTION == 1 && GZ_AX_IN_CODE_HOST_HTLC == 1 && GZ_AX_IN_CODE_HELD_CLOSE == 1 &&
          GZ_AX_IN_CODE_RENEWAL == 0);
    return check_done();
}
