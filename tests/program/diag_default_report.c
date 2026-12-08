/* DG-T11: prints the diagnostic trace's build default in every CI run
 * (spec/diagnostics.md 3.2), and checks that mainnet is never on by default
 * (DG-T20) in the release library as built. */
#include "diag.h"

#include <stdio.h>

int main(void)
{
    printf("GZ_DIAG_DEFAULT_ON=%d\n", gzp_diag_build_default());
    printf("signet=%d testnet4=%d regtest=%d mainnet=%d\n", gzp_diag_default_on("signet"),
           gzp_diag_default_on("testnet4"), gzp_diag_default_on("regtest"), gzp_diag_default_on("mainnet"));
    if (gzp_diag_default_on("mainnet") || gzp_diag_default_on("bitcoin") || gzp_diag_default_on(NULL)) {
        printf("FAIL: the diagnostic trace is on by default on mainnet\n");
        return 1;
    }
    if (gzp_diag_default_on("signet") != gzp_diag_build_default()) {
        printf("FAIL: signet does not follow the build default\n");
        return 1;
    }
    return 0;
}
