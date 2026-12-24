/* The chain sources' settings store (csrc.h, D-chainwire-5): written whole and read back the same; closed to others;
 * refused when it is for another network, damaged, or one source without its limit accepted would be read as
 * accepted. And the one-source limit's words are the plan's (docs/SLICES.md, "Chain sources"). */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "csrc.h"

static int failed, checks;
#define CHECK(c)                                                                   \
    do {                                                                           \
        checks++;                                                                  \
        if (!(c)) {                                                                \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            failed++;                                                              \
        }                                                                          \
    } while (0)

static char dir[] = "/tmp/gz-csrc-XXXXXX";

static void put(const char *text)
{
    char p[256];
    FILE *f;
    snprintf(p, sizeof p, "%s/chain-sources", dir);
    f = fopen(p, "w");
    fputs(text, f);
    fclose(f);
}

static int load(gz_source_spec *s, size_t *n, int *acc, uint32_t *ver, char *why)
{
    return gzp_csrc_load(dir, "signet", s, n, acc, ver, why, 300);
}

static void test_round_trip(void)
{
    gz_source_spec in[3], out[GZP_CHAIN_SERVERS];
    size_t n = 0;
    int acc = -1;
    uint32_t ver = 0;
    char why[300], p[256];
    struct stat sb;
    memset(in, 0, sizeof in);
    CHECK(gz_source_parse(GZ_SOURCE_ESPLORA, "https://e.example/api,operator=ex", &in[0], why, sizeof why));
    CHECK(gz_source_parse(GZ_SOURCE_ELECTRUM,
                          "el.example:50002,tls=on,pin=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
                          &in[1], why, sizeof why));
    CHECK(gz_source_parse(GZ_SOURCE_OWN_NODE, "localhost:38332,user=gz,password-file=/etc/gz/rpc", &in[2], why,
                          sizeof why));
    CHECK(gzp_csrc_save(dir, "signet", in, 3, 0, 7) == 0);
    CHECK(load(out, &n, &acc, &ver, why) == 0);
    CHECK(n == 3 && acc == 0 && ver == 7);
    CHECK(memcmp(in, out, sizeof in) == 0);
    snprintf(p, sizeof p, "%s/chain-sources", dir);
    CHECK(stat(p, &sb) == 0 && (sb.st_mode & 077) == 0);   /* closed to others */
    snprintf(p, sizeof p, "%s/chain-sources.new", dir);
    CHECK(stat(p, &sb) != 0);                               /* no half-written file left */
    /* one source, accepted */
    CHECK(gzp_csrc_save(dir, "signet", in, 1, 1, 8) == 0);
    CHECK(load(out, &n, &acc, &ver, why) == 0 && n == 1 && acc == 1 && ver == 8);
    /* another network's file is refused, by name */
    CHECK(gzp_csrc_load(dir, "testnet4", out, &n, &acc, &ver, why, sizeof why) == -1);
    CHECK(strstr(why, "signet") && strstr(why, "testnet4"));
    CHECK(gzp_csrc_save(dir, "signet", in, 0, 0, 1) == -1);  /* no source: nothing written */
    CHECK(gzp_csrc_save(dir, "signet", in, GZP_CHAIN_SERVERS + 1, 0, 1) == -1);
}

static void test_refusals(void)
{
    gz_source_spec out[GZP_CHAIN_SERVERS];
    size_t n;
    int acc;
    uint32_t ver;
    char why[300], p[256];
    snprintf(p, sizeof p, "%s/chain-sources", dir);
    unlink(p);
    CHECK(load(out, &n, &acc, &ver, why) == 1);   /* none */
    put("gazpacho-chain-sources 2\nnetwork signet\nsource esplora https://e.example/api\n");
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nsource esplora https://e.example/api\n");   /* no network */
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nnetwork signet\n");                          /* no source */
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nnetwork signet\nsource own-node localhost:1,user=a,password=x\n");
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    CHECK(strstr(why, "password") && !strstr(why, "=x"));   /* never repeated */
    put("gazpacho-chain-sources 1\nnetwork signet\nsource gopher x\n");
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nnetwork signet\nsource esplora https://e.example/api\nextra\n");
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nnetwork signet\nsource esplora https://e.example/api");   /* unfinished line */
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nnetwork signet\nversion 12x\nsource esplora https://e.example/api\n");
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    put("gazpacho-chain-sources 1\nnetwork signet\nsource esplora https://a.example/api\nsource esplora "
        "https://b.example/api\nsource esplora https://c.example/api\nsource esplora https://d.example/api\n"
        "source esplora https://e.example/api\n");   /* five */
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    /* a link in its place is never followed */
    unlink(p);
    CHECK(symlink("/etc/hostname", p) == 0);
    CHECK(load(out, &n, &acc, &ver, why) == -1);
    unlink(p);
    put("gazpacho-chain-sources 1\nnetwork signet\nversion 3\nsource esplora https://e.example/api\n");
    CHECK(load(out, &n, &acc, &ver, why) == 0 && n == 1 && acc == 0 && ver == 3);   /* read; main.c refuses it */
}

static void test_limit_words(void)
{
    /* the plan's words: one source can hide or delay something, and the app cannot compare */
    CHECK(strstr(GZP_ONE_SOURCE_LIMIT, "one source") || strstr(GZP_ONE_SOURCE_LIMIT, "One source"));
    CHECK(strstr(GZP_ONE_SOURCE_LIMIT, "hide a transaction from you"));
    CHECK(strstr(GZP_ONE_SOURCE_LIMIT, "delay"));
    CHECK(strcmp(gzp_src_state_name(GZP_SRC_KEY_CHANGED), "key_changed") == 0);
    CHECK(strcmp(gzp_src_state_name(GZP_SRC_STATES), "unknown") == 0);
}

int main(void)
{
    char p[256];
    if (!mkdtemp(dir)) return 2;
    test_round_trip();
    test_refusals();
    test_limit_words();
    snprintf(p, sizeof p, "%s/chain-sources", dir);
    unlink(p);
    rmdir(dir);
    printf("program_csrc: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
