/* SPDX-License-Identifier: MIT */
#include "switches2.h"

#ifdef GZP_TEST_BUILD /* none of this is in the release build */
static void one(const char *name, int given, int value)
{
    if (!given) return;
    gzp_log("test-switch name=%s value=%d acts=%s why=%s", name, value, GZP_PAYMENT_ENGINE ? "yes" : "no",
            GZP_PAYMENT_ENGINE ? "-" : "no-payment-engine");
}

void gzp_switches2_announce(const gzp_options_t *o)
{
    one("--test-final-cltv-short", o->test_final_cltv_short != 0, o->test_final_cltv_short);
    one("--test-host-accept-short-delta", o->test_host_accept_short_delta != 0, o->test_host_accept_short_delta);
    one("--test-host-no-remove", o->test_host_no_remove, 1);
    one("--test-host-publish-revoked", o->test_host_publish_revoked != 0, o->test_host_publish_revoked - 1);
    one("--test-payee-hold", o->test_payee_hold, 1);
    one("--test-payer-claim-timeout", o->test_payer_claim_timeout, 1);
    if (o->test_kill_after_send_n)
        gzp_log("test-kill-after-send armed kind=%d n=%d", o->test_kill_after_send_kind, o->test_kill_after_send_n);
}
#else
typedef int gzp_no_switches2_in_release_t;
#endif
