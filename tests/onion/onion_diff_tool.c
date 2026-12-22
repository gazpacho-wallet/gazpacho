/* The C side of the onion differential (tests/onion/onion_diff.py; Slice 2
 * gate B0-9, row 247). Built on tentative owner decisions (2026-12-07); to
 * be compared with the owner's final answers.
 *
 * A line protocol on stdin and stdout, all byte strings in hex, "-" for an
 * empty one. One answer line per request line:
 *
 *   B session ad n pub0 pay0 ... pub(n-1) pay(n-1)   gz_onion_build
 *       -> OK onion | ERR code
 *   P node_key ad onion                              gz_onion_peel
 *       -> OK final payload next | ERR code          (next "-" when final)
 *   R final payload                                  gz_onion_payload_read
 *       -> OK amt cltv has_scid scid has_pd secret total | ERR code
 *   W amt cltv has_scid scid has_pd secret total     gz_onion_payload_write
 *       -> OK payload | ERR code
 *
 * Numbers are decimal. The peel's ECDH port answers with node_key, as the
 * signer would with a slot's key. A malformed request line ends the program
 * with status 2, so a driver bug never reads as agreement. */
#define _POSIX_C_SOURCE 200809L   /* strtok_r */
#include "gazpacho/onion.h"

#include "onion_test_ecdh.h"

#include <secp256k1.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_MAX_LEN (64u * 1024u)

static secp256k1_context *ctx;

static void die(const char *why)
{
    fprintf(stderr, "onion_diff_tool: %s\n", why);
    exit(2);
}

static int nib(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* The token in hex into out[0..cap); its length. "-" is empty. */
static size_t unhex(const char *h, uint8_t *out, size_t cap)
{
    size_t n, i;
    if (!h) die("missing field");
    if (strcmp(h, "-") == 0) return 0;
    n = strlen(h);
    if (n % 2 || n / 2 > cap) die("bad hex length");
    for (i = 0; i < n / 2; i++) {
        int a = nib(h[2 * i]), b = nib(h[2 * i + 1]);
        if (a < 0 || b < 0) die("bad hex digit");
        out[i] = (uint8_t)(a << 4 | b);
    }
    return n / 2;
}

static void put_hex(const uint8_t *b, size_t n)
{
    size_t i;
    if (n == 0) {
        fputs("-", stdout);
        return;
    }
    for (i = 0; i < n; i++) printf("%02x", b[i]);
}

static unsigned long long num(const char *t)
{
    char *end;
    unsigned long long v;
    if (!t || !*t) die("missing number");
    v = strtoull(t, &end, 10);
    if (*end) die("bad number");
    return v;
}

static int port_ecdh(void *c, uint32_t ch, const uint8_t point[33], uint8_t ss[32])
{
    (void)ch;
    return gzst_onion_ecdh(ctx, (const uint8_t *)c, point, ss);
}

static uint8_t g_pay[GZ_ONION_MAX_HOPS + 1][GZ_ONION_HOPS_LEN];
static uint8_t g_ad[4096];
/* A TLV stream to read: as long as a request line can carry. The reader takes
 * any length; the differential's generator makes streams past the 1,300
 * bytes of a hop's room, and a cap here ended the run on them ("bad hex
 * length", deep checks 2026-12-20, seed 7565116139036892643). */
static uint8_t g_stream[LINE_MAX_LEN / 2];

static void do_build(char **save)
{
    uint8_t session[32], out[GZ_ONION_LEN];
    gz_onion_hop_t hops[GZ_ONION_MAX_HOPS + 1];
    size_t ad_len, n, i;
    gz_onion_err_t r;
    if (unhex(strtok_r(NULL, " ", save), session, 32) != 32) die("session key");
    ad_len = unhex(strtok_r(NULL, " ", save), g_ad, sizeof g_ad);
    n = (size_t)num(strtok_r(NULL, " ", save));
    if (n > GZ_ONION_MAX_HOPS + 1) die("hop count");   /* one past the limit: the build must refuse it */
    for (i = 0; i < n; i++) {
        if (unhex(strtok_r(NULL, " ", save), hops[i].pubkey, 33) != 33) die("hop key");
        hops[i].len = unhex(strtok_r(NULL, " ", save), g_pay[i], GZ_ONION_HOPS_LEN);
        hops[i].payload = g_pay[i];
    }
    r = gz_onion_build(ctx, session, hops, n, ad_len ? g_ad : NULL, ad_len, out);
    if (r != GZ_ONION_OK) {
        printf("ERR %d\n", (int)r);
        return;
    }
    fputs("OK ", stdout);
    put_hex(out, GZ_ONION_LEN);
    putchar('\n');
}

static void do_peel(char **save)
{
    static gz_onion_peeled_t out;
    uint8_t key[32], in[GZ_ONION_LEN];
    size_t ad_len;
    gz_onion_ecdh_t port;
    gz_onion_err_t r;
    if (unhex(strtok_r(NULL, " ", save), key, 32) != 32) die("node key");
    ad_len = unhex(strtok_r(NULL, " ", save), g_ad, sizeof g_ad);
    if (unhex(strtok_r(NULL, " ", save), in, GZ_ONION_LEN) != GZ_ONION_LEN) die("onion length");
    port.ctx = key;
    port.ecdh = port_ecdh;
    r = gz_onion_peel(ctx, &port, 0, in, ad_len ? g_ad : NULL, ad_len, &out);
    if (r != GZ_ONION_OK) {
        printf("ERR %d\n", (int)r);
        return;
    }
    printf("OK %d ", out.final ? 1 : 0);
    put_hex(out.payload, out.len);
    putchar(' ');
    put_hex(out.next, out.final ? 0 : GZ_ONION_LEN);
    putchar('\n');
}

static void do_read(char **save)
{
    gz_onion_payload_t p;
    int final = (int)num(strtok_r(NULL, " ", save));
    size_t len = unhex(strtok_r(NULL, " ", save), g_stream, sizeof g_stream);
    gz_onion_err_t r = gz_onion_payload_read(len ? g_stream : (const uint8_t *)"", len, final, &p);
    if (r != GZ_ONION_OK) {
        printf("ERR %d\n", (int)r);
        return;
    }
    printf("OK %llu %u %d %llu %d ", (unsigned long long)p.amt_msat, (unsigned)p.cltv, p.has_scid ? 1 : 0,
           (unsigned long long)p.scid, p.has_payment_data ? 1 : 0);
    put_hex(p.secret, 32);
    printf(" %llu\n", (unsigned long long)p.total_msat);
}

static void do_write(char **save)
{
    gz_onion_payload_t p;
    uint8_t out[GZ_ONION_PAYLOAD_MAX];
    size_t len = 0;
    gz_onion_err_t r;
    unsigned long long cltv;
    memset(&p, 0, sizeof p);
    p.amt_msat = num(strtok_r(NULL, " ", save));
    cltv = num(strtok_r(NULL, " ", save));
    if (cltv > 0xffffffffull) die("cltv");
    p.cltv = (uint32_t)cltv;
    p.has_scid = (uint8_t)(num(strtok_r(NULL, " ", save)) != 0);
    p.scid = num(strtok_r(NULL, " ", save));
    p.has_payment_data = (uint8_t)(num(strtok_r(NULL, " ", save)) != 0);
    if (unhex(strtok_r(NULL, " ", save), p.secret, 32) != 32) die("secret");
    p.total_msat = num(strtok_r(NULL, " ", save));
    r = gz_onion_payload_write(&p, out, &len);
    if (r != GZ_ONION_OK) {
        printf("ERR %d\n", (int)r);
        return;
    }
    fputs("OK ", stdout);
    put_hex(out, len);
    putchar('\n');
}

int main(void)
{
    static char line[LINE_MAX_LEN];
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!ctx) die("secp256k1 context");
    while (fgets(line, sizeof line, stdin)) {
        char *save = NULL, *cmd;
        size_t n = strlen(line);
        if (n == 0 || line[n - 1] != '\n') die("line too long or unterminated");
        line[n - 1] = 0;
        cmd = strtok_r(line, " ", &save);
        if (!cmd) die("empty line");
        if (strcmp(cmd, "B") == 0) do_build(&save);
        else if (strcmp(cmd, "P") == 0) do_peel(&save);
        else if (strcmp(cmd, "R") == 0) do_read(&save);
        else if (strcmp(cmd, "W") == 0) do_write(&save);
        else die("unknown request");
        if (strtok_r(NULL, " ", &save)) die("trailing field");
        fflush(stdout);
    }
    secp256k1_context_destroy(ctx);
    return 0;
}
