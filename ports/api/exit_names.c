/* SPDX-License-Identifier: MIT */
/* The exit engine's values by name (api_exit.h). tests/web/check_static.py
 * reads these three lists and fails if the interface has no words for one. */
#include "gazpacho/api_exit.h"

const char *const gz_api_exit_kind[GZ_API_XK_N] = {"tree", "tree", "leaf_kickoff", "leaf", "channel", "sweep"};
const char *const gz_api_exit_state[GZ_API_XS_N] = {"pending", "pending", "waiting", "due", "sent", "confirmed", "buried"};
const char *const gz_api_exit_ended[GZ_API_XE_N] = {"unknown", "tree_path_done", "host_timeout", "unexplained_spend",
                                                    "host_timeout_recovered", "funding_spent_elsewhere",
                                                    /* design 2: local-api.md 16.1's names */
                                                    "all_signed_close", "moved", "left_alone", "forced_by_host",
                                                    "paid_at_end_date", "distribution_paid", "host_commitment_after_end",
                                                    "penalty_taken", "void_funding", "mixed"};

const char *gz_api_exit_name(const char *const *t, int n, int v, const char *dflt)
{
    return v >= 0 && v < n ? t[v] : dflt;
}
