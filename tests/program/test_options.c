/* SPDX-License-Identifier: MIT */
/* The program's command line: mainnet refused before anything else, the
 * member's host address in the messages.md section 2 form, the roles and
 * the interface options. */
#include <stdio.h>
#include <string.h>

#include "gzp.h"
#ifdef GZP_TEST_BUILD
#include "runclock.h"
#endif

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define KEY "02" "79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798"

static int parse(gzp_options_t *o, const char *const *args)
{
    char *argv[32];
    int argc = 0;
    argv[argc++] = (char *)"gazpacho";
    while (*args && argc < 31) argv[argc++] = (char *)*args++;
    argv[argc] = NULL;
    return gzp_options_parse(o, argc, argv);
}

int main(void)
{
    gzp_options_t o;
    {
        const char *a[] = {"--network", "mainnet", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE); /* refused even without a data folder */
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--network", "mainnet", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--network", "regtest", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", NULL};
        CHECK(parse(&o, a) == 0 && o.role == GZP_ROLE_HOST && !strcmp(o.network, "signet") &&
              o.listen_port == 9736 && !strcmp(o.name, "host"));
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", NULL}; /* no chain choice */
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", NULL}; /* no host */
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect",
                           KEY "@127.0.0.1:9736", "--interface-port", "40000", NULL};
        CHECK(parse(&o, a) == 0 && o.role == GZP_ROLE_MEMBER && o.have_connect && o.connect_key[0] == 2 &&
              o.connect_key[32] == 0x98 && !strcmp(o.connect_host, "127.0.0.1") && o.connect_port == 9736 &&
              o.interface_port == 40000);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect",
                           KEY "@[::1]:9736", NULL};
        CHECK(parse(&o, a) == 0 && !strcmp(o.connect_host, "::1"));
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect", "02ab@127.0.0.1:1", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE); /* short key */
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--no-interface",
                           "--interface-port", "1", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--listen", "127.0.0.1:0",
                           "--no-interface", "--name", "h1", NULL};
        CHECK(parse(&o, a) == 0 && o.listen_port == 0 && o.no_interface && !strcmp(o.name, "h1"));
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "watcher", "--no-chain", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
#ifdef GZP_TEST_BUILD
    /* Slice 1.5 P6e (review B of #123, N2): each S9 switch only in the role it acts in. */
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-unfinished-ms", "20000", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);   /* a member's deadline: refused on a host */
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect", KEY "@127.0.0.1:9735",
                           "--test-unfinished-ms", "20000", NULL};
        CHECK(parse(&o, a) == 0 && o.test_unfinished_ms == 20000);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect", KEY "@127.0.0.1:9735",
                           "--test-abort-after-partials", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);   /* the host's hook: refused on a member */
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-abort-after-partials", NULL};
        CHECK(parse(&o, a) == 0 && o.test_abort_after_partials == 1);
    }
    /* SL2-E4: the payer's short final expiry, a member's only; 0 is exactly L8 (stored as N + 1) */
    {
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-final-cltv-short", "1", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect", KEY "@127.0.0.1:9735",
                           "--test-final-cltv-short", "0", NULL};
        CHECK(parse(&o, a) == 0 && o.test_final_cltv_short == 1);
    }
    {
        const char *a[] = {"--data-dir", "d", "--role", "member", "--no-chain", "--connect", KEY "@127.0.0.1:9735",
                           "--test-final-cltv-short", "65", NULL};
        CHECK(parse(&o, a) == GZP_EXIT_USAGE);   /* above its range */
    }
    /* SL2-E4: --test-kill-after-send KIND:M, KIND by name or by an even channel kind */
    {
        static const struct { const char *v; int kind, m; } ok[] = {
            {"fulfill:1", 1036, 1}, {"add:2", 1034, 2}, {"fail:3", 1038, 3}, {"commit:4", 1044, 4},
            {"revoke:5", 1046, 5}, {"1024:1", 1024, 1}, {"1052:7", 1052, 7}};
        static const char *const bad[] = {"fulfill", "fulfill:0", "fulfill:", ":1", "settle:1", "1040:1", "1035:1",
                                          "1022:1", "1054:1", "1036:x", "1036:1:2", "fulfillfulfill:1"};
        for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) {
            const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-kill-after-send", ok[i].v, NULL};
            CHECK(parse(&o, a) == 0 && o.test_kill_after_send_kind == ok[i].kind && o.test_kill_after_send_m == ok[i].m);
        }
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-kill-after-send", bad[i], NULL};
            CHECK(parse(&o, a) == GZP_EXIT_USAGE);
        }
    }
    /* The run's clock (runclock.h): regtest only, and never back */
    {
        static const char *const nets[] = {"signet", "testnet4", "mainnet"};
        const char *bare[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-clock-ahead", "600", NULL};
        const char *a[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-regtest", "--test-clock-ahead", "7200", NULL};
        uint64_t before = gzp_wall_ms(), now;
        CHECK(!gzp_run_clock_set(600));
        CHECK(parse(&o, bare) == GZP_EXIT_USAGE);
        for (size_t i = 0; i < 3; i++) {
            const char *b[] = {"--data-dir", "d", "--role", "host", "--no-chain", "--test-regtest", "--network", nets[i],
                               "--test-clock-ahead", "600", NULL};
            CHECK(parse(&o, b) == GZP_EXIT_USAGE);
        }
        CHECK(!gzp_run_clock_set(600) && gzp_wall_ms() - before < 600000u);         /* a refused start moved nothing */
        CHECK(parse(&o, a) == 0);
        now = gzp_wall_ms();
        CHECK(now - before >= 7200000u && now - before < 7800000u);
        CHECK(!gzp_run_clock_set(7199) && gzp_wall_ms() >= now);
        CHECK(gzp_run_clock_set(7200) && gzp_run_clock_set(7500));
        CHECK(gzp_wall_ms() - now >= 300000u);
        CHECK(!gzp_run_clock_set((uint64_t)GZP_RUN_CLOCK_MAX_S + 1u));
        CHECK(gzp_mono_ms() < before);                                              /* the monotonic clock is the computer's */
    }
#endif
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("options: all checks passed\n");
    return 0;
}
