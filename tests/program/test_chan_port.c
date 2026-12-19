/* The production channel port's node-key ECDH and the secret scan's recorder
 * (program/chan_port.c; spec/diagnostics.md 8.3, DG-T2; rev211m-a/b M1).
 *
 * Over a host's port on a fixed seed:
 *   - an ECDH with a point the test made from its own scalar gives the shared
 *     secret the test computes from the node key, 0, and that secret is
 *     written once to the secrets pipe as onion_shared_secret;
 *   - an ECDH with a point that is not on the curve gives -1, a zeroed
 *     secret, and writes nothing to the pipe.
 * The scan itself (tests/program/diag_secrets.py, the channel leg) checks
 * that every channel kind is reported in a real run and found when leaked.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <secp256k1_ecdh.h>

#include "../tree/tree_test.h"

#include "chanport.h"
#include "gzp.h"

static uint8_t SEED[64];
static int seed_fn(void *ctx, uint8_t out[64])
{
    (void)ctx;
    memcpy(out, SEED, 64);
    return 1;
}
static void fill(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx;
    (void)purpose;
    for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(i * 5 + 3);
}

/* Everything on the pipe now (non-blocking), as text. */
static size_t drain(int fd, char *buf, size_t cap)
{
    size_t n = 0;
    ssize_t r;
    while (n + 1 < cap && (r = read(fd, buf + n, cap - 1 - n)) > 0) n += (size_t)r;
    buf[n] = 0;
    return n;
}

int main(void)
{
    static gzp_keys_t keys;
    gzp_chan_cfg_t cfg;
    gzp_chan_t *ch;
    const gz_chan_port_t *port;
    uint8_t scope[32], id[33], k[32], point[33], ss[32], want[32], bad[33];
    secp256k1_pubkey pk, node;
    size_t len = 33;
    char buf[4096], line[200];
    int fds[2];

    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 0; i < 64; i++) SEED[i] = (uint8_t)(0x41 + i);
    memset(scope, 0x77, 32);
    memset(&keys, 0, sizeof keys);
    keys.secp = test_ctx();
    keys.wnet = GZW_NET_SIGNET;
    keys.src.seed = seed_fn;
    memset(&cfg, 0, sizeof cfg);
    cfg.secp = test_ctx();
    cfg.host = 1;
    cfg.keys = &keys;
    cfg.random.fill = fill;
    cfg.incarnation = 1;

    CHECK(pipe(fds) == 0 && fds[1] > 2);
    CHECK(fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);
    gzp_secrets_open(fds[1]);

    CHECK((ch = gzp_chan_new()) != NULL);
    CHECK((port = gzp_chan_start(ch, &cfg)) != NULL);
    /* the host's node key: long-term, c only names the channel */
    CHECK(port->node_id(port->ctx, scope, 1, id) == 0);
    CHECK(secp256k1_ec_pubkey_parse(test_ctx(), &node, id, 33));
    drain(fds[0], buf, sizeof buf);

    /* a point the test made: the shared secret is the test's own ECDH with the node key */
    for (int i = 0; i < 32; i++) k[i] = (uint8_t)(0x11 + i);
    CHECK(secp256k1_ec_pubkey_create(test_ctx(), &pk, k));
    secp256k1_ec_pubkey_serialize(test_ctx(), point, &len, &pk, SECP256K1_EC_COMPRESSED);
    CHECK(secp256k1_ecdh(test_ctx(), want, &node, k, NULL, NULL));
    memset(ss, 0xEE, 32);
    CHECK(port->onion_ecdh(port->ctx, scope, 1, point, ss) == 0);
    CHECK(memcmp(ss, want, 32) == 0);
    drain(fds[0], buf, sizeof buf);
    snprintf(line, sizeof line, "secret onion_shared_secret ");
    for (int i = 0; i < 32; i++) snprintf(line + strlen(line), 3, "%02x", ss[i]);
    /* reported once, the bytes the port gave, and nothing else */
    CHECK(strncmp(buf, line, strlen(line)) == 0 && strlen(buf) == strlen(line) + 1 && buf[strlen(line)] == '\n');

    /* not a point: refused, the secret zeroed, nothing reported */
    memset(bad, 0xFF, 33);
    bad[0] = 0x02;
    memset(ss, 0xEE, 32);
    CHECK(port->onion_ecdh(port->ctx, scope, 1, bad, ss) == -1);
    for (int i = 0; i < 32; i++) CHECK(ss[i] == 0);
    CHECK(drain(fds[0], buf, sizeof buf) == 0);

    gzp_secrets_open(-1);
    gzp_chan_wipe(ch);
    gzp_chan_free(ch);
    close(fds[0]);
    close(fds[1]);
    printf("program_chan_port: ");
    return check_done();
}
