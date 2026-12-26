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

#include <pthread.h>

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

/* Fix round 2, High A: the acceptance names ONE source and ONE absent partner (pchain.c gzp_chain_accept_check,
 * csrc.c gzp_csrc_acc_over). A goes away, B alone is accepted; then every transition. */
static void acc_set(gzp_chain_t *c, const gz_source_spec *src, const uint8_t key[32])
{
    int kk[2] = {0, 1};
    uint8_t keys[2][32];
    memset(keys, 0, sizeof keys);
    memcpy(keys[1], key, 32);
    gzp_chain_accept_record(c, src, 2, 2u, 1u, kk, (const uint8_t (*)[32])keys);
}

static void test_acceptance_case(void)
{
    gzp_chain_t c;
    gz_source_spec src[2], other[2];
    gzp_src_status_t st[2];
    uint8_t key[32];
    gzp_csrc_view_t v;
    memset(key, 0x5a, sizeof key);
    memset(src, 0, sizeof src);
    src[0].kind = GZ_SOURCE_ESPLORA;
    snprintf(src[0].url, sizeof src[0].url, "https://a.example.org/api");
    src[1].kind = GZ_SOURCE_ELECTRUM;
    snprintf(src[1].host, sizeof src[1].host, "b.example.net");
    src[1].port = 50002;
    src[1].tls = true;
    src[1].pinned = true;
    memcpy(src[1].pin, key, 32);
    gzp_chain_none(&c, GZ_NET_SIGNET);
    CHECK(gzp_chain_accept_init(&c) == 0);
    CHECK(gzp_chain_operators(src, 2) == 2);
    /* nothing accepted: nobody alone. Kills p-acc-none. */
    CHECK(!gzp_chain_accept_check(&c, src, 2, 2u, 1u));
    /* A (bit 0) down, B (bit 1) accepted alone: exactly that case stands. Kills p-acc-case. */
    acc_set(&c, src, key);
    CHECK(gzp_chain_accept_check(&c, src, 2, 2u, 1u));
    CHECK(c.accept_now == 1);
    /* B down and A back: A alone is NOT believed, and the acceptance ends (a new one needs the passphrase).
     * Kills p-acc-flip, p-acc-flip-ends. */
    CHECK(!gzp_chain_accept_check(&c, src, 2, 1u, 2u));
    CHECK(c.accept_now == 0 && strcmp(c.acc.ended, "another_source_alone") == 0);
    CHECK(!gzp_chain_accept_check(&c, src, 2, 2u, 1u)); /* and B alone is waiting again too */
    /* both up: the full quorum names A: ended (back). Kills p-acc-back. */
    acc_set(&c, src, key);
    gzp_chain_accept_answered(&c, src, 2, 2u);          /* B alone answering a full-quorum call: no end */
    CHECK(c.accept_now == 1);
    gzp_chain_accept_answered(&c, src, 2, 3u);
    CHECK(c.accept_now == 0 && strcmp(c.acc.ended, "back") == 0);
    /* another set (a pending set's client, B with another pin): refused, the acceptance left as it is.
     * Kills p-acc-set. */
    acc_set(&c, src, key);
    memcpy(other, src, sizeof other);
    other[1].pin[0] ^= 1;
    CHECK(!gzp_chain_accept_check(&c, other, 2, 2u, 1u));
    CHECK(c.accept_now == 1);
    /* the monitor: B shows another key: ended (identity_changed). Kills p-acc-key. */
    memset(st, 0, sizeof st);
    st[0].state = GZP_SRC_UNREACHABLE;
    st[1].state = GZP_SRC_OK;
    st[1].key_known = 1;
    memcpy(st[1].key, key, 32);
    CHECK(gzp_csrc_acc_over(&c, src, st, 2, 1) == 0 && c.accept_now == 1); /* the same case: kept */
    st[1].key[3] ^= 1;
    CHECK(gzp_csrc_acc_over(&c, src, st, 2, 1) == 1 && c.accept_now == 0 &&
          strcmp(c.acc.ended, "identity_changed") == 0);
    acc_set(&c, src, key);
    st[1].key[3] ^= 1;
    st[1].state = GZP_SRC_KEY_CHANGED;
    CHECK(gzp_csrc_acc_over(&c, src, st, 2, 1) == 1 && strcmp(c.acc.ended, "identity_changed") == 0);
    /* the accepted source unreachable. Kills p-acc-gone. */
    acc_set(&c, src, key);
    st[1].state = GZP_SRC_UNREACHABLE;
    CHECK(gzp_csrc_acc_over(&c, src, st, 2, 1) == 1 && strcmp(c.acc.ended, "accepted_source_unreachable") == 0);
    /* the partner back (the monitor's read). Kills p-acc-mon-back. */
    acc_set(&c, src, key);
    st[1].state = GZP_SRC_OK;
    st[0].state = GZP_SRC_LAGGING;
    CHECK(gzp_csrc_acc_over(&c, src, st, 2, 1) == 1 && strcmp(c.acc.ended, "back") == 0);
    /* a swapped set */
    acc_set(&c, src, key);
    st[0].state = GZP_SRC_UNREACHABLE;
    CHECK(gzp_csrc_acc_over(&c, other, st, 2, 1) == 1 && strcmp(c.acc.ended, "swap") == 0);
    /* without a monitor the view is zeroed */
    gzp_csrc_view(&c, &v);
    CHECK(v.accept_now == 0);
    pthread_mutex_destroy(&c.accept_mu);
}

int main(void)
{
    char p[256];
    if (!mkdtemp(dir)) return 2;
    test_round_trip();
    test_refusals();
    test_limit_words();
    test_acceptance_case();
    snprintf(p, sizeof p, "%s/chain-sources", dir);
    unlink(p);
    rmdir(dir);
    printf("program_csrc: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
