/* The production channel port's node-key ECDH and the secret scan's recorder
 * (program/chan_port.c; spec/diagnostics.md 8.3, DG-T2; rev211m-a/b M1).
 *
 * Over a host's port on a fixed seed:
 *   - an ECDH with a point gives 0 and the shared secret a second signer
 *     over the same seed gives for the same point (so the port passes the
 *     scope, c and point through and returns the signer's answer), and that
 *     secret is written once to the secrets pipe as onion_shared_secret;
 *   - an ECDH with a point that is not on the curve gives -1, a zeroed
 *     secret, and writes nothing to the pipe.
 * And read_invoice (payment.md PM-4, D-payonce-3): an invoice's fields as
 * signed; one changed character, or another network's invoice, refused.
 * The scan itself (tests/program/diag_secrets.py, the channel leg) checks
 * that every channel kind is reported in a real run and found when leaked.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include <fcntl.h>
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../tree/tree_test.h"

#include "chanport.h"
#include "gzp.h"
#include "fake_node_keys.h"   /* an invoice signed by a test key */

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

/* The checksum of an invoice string made again (BIP 173, bech32: BOLT 11), as whoever changes one does: without it
 * a changed string is refused for its checksum, and says nothing about its signature. */
static void checksum_again(char *s)
{
    static const char B32[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
    static const uint32_t G[5] = {0x3b6a57b2u, 0x26508e6du, 0x1ea119fau, 0x3d4233ddu, 0x2a1462b3u};
    size_t n = strlen(s), sep = (size_t)(strrchr(s, '1') - s), i, k;
    uint32_t c = 1;
    for (i = 0; i < 2 * sep + 1 + (n - sep - 1); i++) {   /* the prefix's high bits, 0, its low bits, the data */
        uint32_t v, top = c >> 25;
        if (i < sep) v = (uint32_t)(uint8_t)s[i] >> 5;
        else if (i == sep) v = 0;
        else if (i <= 2 * sep) v = (uint32_t)(uint8_t)s[i - sep - 1] & 31u;
        else if (i - sep < n - 6) v = (uint32_t)(strchr(B32, s[i - sep]) - B32);
        else v = 0;
        c = (c & 0x1ffffffu) << 5 ^ v;
        for (k = 0; k < 5; k++) c ^= (top >> k & 1u) ? G[k] : 0;
    }
    c ^= 1u;
    for (i = 0; i < 6; i++) s[n - 6 + i] = B32[c >> 5 * (5 - i) & 31u];
}

/* An invoice string read by the port, and its signature checked there. */
static void read_invoice(const gz_chan_port_t *port)
{
    static const char B32[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
    uint8_t sec[32], hash[32], pub[33], secret[32];
    gz_pay_invoice_t v;
    char s[GZ_PAY_INV_STR], t[GZ_PAY_INV_STR];
    size_t n, i, taken = 0, sep, other = 0;
    memset(sec, 0x21, sizeof sec);
    memset(hash, 0x31, sizeof hash);
    memset(secret, 0x5a, sizeof secret);
    CHECK(gzst_fn_pub(test_ctx(), sec, pub));
    CHECK(gzst_fn_invoice(test_ctx(), sec, "tbs", hash, 700000u, 94, 1800000000u, 7200u, NULL, s, sizeof s));
    CHECK(port->read_invoice(port->ctx, s, &v) == 0);
    CHECK(memcmp(v.hash, hash, 32) == 0 && memcmp(v.payee_id, pub, 33) == 0 && v.has_secret == 1 &&
          memcmp(v.secret, secret, 32) == 0 && v.amount_msat == 700000u && v.c == 94 && v.expires_at == 1800007200u);
    /* no route hint: no channel of the host's is named, so it is paid over none */
    CHECK(v.host_id[0] == 0 && v.scid == 0);
    /* every character changed in turn, its checksum not made again: never taken */
    n = strlen(s);
    for (i = 0; i < n; i++) {
        memcpy(t, s, n + 1u);
        t[i] = B32[(strchr(B32, s[i]) ? (size_t)(strchr(B32, s[i]) - B32) + 1u : 0u) % 32u];
        if (t[i] != s[i] && port->read_invoice(port->ctx, t, &v) == 0) taken++;
    }
    CHECK(taken == 0);
    /* the same, its checksum made again: only the signature stands between a changed invoice and a payment (PM-4,
     * HP-D5). Refused, or another payee's (the payee's field hidden: the key is then the one the signature gives);
     * the last character of the signature, which only helps to find a key not named, changes nothing */
    checksum_again(memcpy(t, s, n + 1u));
    CHECK(strcmp(t, s) == 0);
    sep = (size_t)(strrchr(s, '1') - s);
    for (i = 0; i < n - 6u; i++) {
        if (i == sep) continue;
        memcpy(t, s, n + 1u);
        for (size_t k = 1; k < 32; k += 5) {
            t[i] = B32[((strchr(B32, s[i]) ? (size_t)(strchr(B32, s[i]) - B32) : 0u) + k) % 32u];
            if (t[i] == s[i]) continue;
            checksum_again(t);
            if (port->read_invoice(port->ctx, t, &v) != 0) continue;
            if (memcmp(v.payee_id, pub, 33) != 0 && s[i] == 'n' && (!other || other == i)) other = i;   /* one place */
            else if (memcmp(v.payee_id, pub, 33) != 0 || i != n - 7u) taken++;
        }
    }
    CHECK(taken == 0);
    /* payment metadata, of one byte or as much as the encoder writes: signed and sound, and refused, in capitals too
     * (rev463a L3); the same invoice without it is read, above */
    for (i = 1; i <= 64; i += 63) {
        CHECK(gzst_fn_invoice_meta(test_ctx(), sec, "tbs", hash, 700000u, 94, 1800000000u, 7200u, i, s, sizeof s));
        CHECK(port->read_invoice(port->ctx, s, &v) == -1);
        for (n = 0; s[n]; n++) s[n] = (char)toupper((unsigned char)s[n]);
        CHECK(port->read_invoice(port->ctx, s, &v) == -1);
    }
    CHECK(port->read_invoice(port->ctx, "", &v) == -1 && port->read_invoice(port->ctx, "lntbs1", &v) == -1);
    /* another network's, signed */
    CHECK(gzst_fn_invoice(test_ctx(), sec, "tb", hash, 700000u, 94, 1800000000u, 7200u, NULL, s, sizeof s));
    CHECK(port->read_invoice(port->ctx, s, &v) == -2);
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
    gz_signer_t *peer;
    gz_sg_config_t pc;
    uint8_t scope[32], point[33], ss[32], want[32], bad[33], zero[32] = {0};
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
    /* a second signer over the same seed, as the port makes its own: the host's node key is long-term, c only
     * names the channel */
    CHECK((peer = malloc(gz_signer_size())) != NULL);
    memset(&pc, 0, sizeof pc);
    pc.secp = test_ctx();
    pc.role = GZ_SG_ROLE_HOST;
    pc.network = keys.wnet;
    pc.epoch = 0;
    pc.seed.seed = seed_fn;
    pc.random.fill = fill;
    pc.max_feerate = 100;
    CHECK(gz_signer_init(peer, gz_signer_size(), &pc) == GZ_SG_OK);
    test_pub("program_chan_port ecdh point", point);
    CHECK(gz_sg_ch_onion_ecdh(peer, scope, 1, point, want) == GZ_SG_OK && memcmp(want, zero, 32) != 0);
    drain(fds[0], buf, sizeof buf);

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

    read_invoice(port);

    gzp_secrets_open(-1);
    gz_signer_wipe(peer);
    free(peer);
    gzp_chan_wipe(ch);
    gzp_chan_free(ch);
    close(fds[0]);
    close(fds[1]);
    printf("program_chan_port: ");
    return check_done();
}
