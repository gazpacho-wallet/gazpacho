/* gz-tower-client: a small test tool that writes requests for the test
 * build's spool (gazpacho-tower-test) and checks its answers. It stands in
 * for the member's client (TB-M1) until the wire protocol (TB-S1, TB-P3)
 * exists. Secrets are read from files, never from arguments.
 *
 *   gz-tower-client keygen SECRET_FILE
 *   gz-tower-client open   SECRET_FILE TOWER_KEY_HEX STATE_BLOB_SIZE OUT.req
 *   gz-tower-client store  SECRET_FILE TXID_HEX PLAINTEXT_FILE RETAIN_UNTIL OUT.req
 *   gz-tower-client ack    SECRET_FILE TOWER_KEY_HEX ANSWER.rep
 *
 * TXID_HEX is the trigger's txid as a node shows it (display order). store
 * encrypts the plaintext under SHA256(T) at locator T[0..16] (watchtower.md
 * 2.1) and signs the store digest (3.2). ack prints "reason=N" and, for an
 * acknowledgement, whether the tower's signature verifies. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>
#include <secp256k1.h>
#include <sodium.h>

#include "gazpacho/tower.h"
#include "twrpc.h"

static int read_file(const char *p, uint8_t **b, size_t *n)
{
    FILE *f = fopen(p, "rb");
    long l;
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    l = ftell(f);
    fseek(f, 0, SEEK_SET);
    *b = malloc(l > 0 ? (size_t)l : 1);
    *n = fread(*b, 1, (size_t)l, f);
    fclose(f);
    return *n == (size_t)l ? 0 : -1;
}

static int write_file(const char *p, const uint8_t *b, size_t n)
{
    FILE *f = fopen(p, "wb");
    if (!f) return -1;
    if (fwrite(b, 1, n, f) != n) {
        fclose(f);
        return -1;
    }
    return fclose(f);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int load_secret(const char *p, uint8_t sk[32])
{
    uint8_t *b;
    size_t n;
    if (read_file(p, &b, &n) || n != 32) return -1;
    memcpy(sk, b, 32);
    free(b);
    return 0;
}

/* The session key signs through signer/ only (WT-8): the file's bytes go
 * into gz_sg_tw_key_import and the copy here is wiped by main. */
static int run(secp256k1_context *ctx, int argc, char **argv, uint8_t sk[32], gz_sg_tw_key **key)
{
    uint8_t pk[32], tk[33], d[32], sig[64], pre[GZ_SG_TW_PRE_MAX];
    if (argc == 3 && !strcmp(argv[1], "keygen")) {
        int fd;
        do {
            if (getrandom(sk, 32, 0) != 32) return 1;
        } while (!gz_sg_tw_secret_ok(sk));
        fd = open(argv[2], O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0 || write(fd, sk, 32) != 32) return 1;
        close(fd);
        return 0;
    }
    if (argc < 3 || load_secret(argv[2], sk) || !(*key = gz_sg_tw_key_import(GZ_SG_TW_ROLE_SESSION, sk)) ||
        gz_sg_tw_key_pubkeys(*key, pk, NULL)) {
        fprintf(stderr, "usage: see the head of program/tower/client.c\n");
        return 2;
    }
    if (argc == 6 && !strcmp(argv[1], "open")) {
        uint8_t q[1 + 32 + 4 + 64 + 16];
        uint32_t size = (uint32_t)strtoul(argv[4], NULL, 10);
        if (strlen(argv[3]) != 66 || gz_tw_unhex(argv[3], 66, tk)) return 2;
        if (gz_sg_tw_sign(*key, GZ_SG_TW_SESSION, pre, gz_tw_pre_session(tk, pk, size, pre), sig)) return 1;
        q[0] = 1;
        memcpy(q + 1, pk, 32);
        put32(q + 33, size);
        memcpy(q + 37, sig, 64);
        memset(q + 101, 0, 16);
        q[101 + 15] = 1;   /* the test's network address */
        return write_file(argv[5], q, sizeof q) ? 1 : 0;
    }
    if (argc == 7 && !strcmp(argv[1], "store")) {
        uint8_t T[32], loc[16], h[32], *pt, *q;
        size_t n;
        uint32_t retain = (uint32_t)strtoul(argv[5], NULL, 10);
        if (gz_tw_unhex_rev(argv[3], strlen(argv[3]), T) || read_file(argv[4], &pt, &n)) return 2;
        q = malloc(1 + 32 + 1 + 16 + 4 + 64 + 4 + n + 16);
        if (!q) {
            free(pt);
            return 1;
        }
        gz_tw_state_locator(T, loc);
        gz_tw_state_seal(T, pt, n, q + 122);
        gz_tw_sha256(q + 122, n + 16, h);
        if (gz_sg_tw_sign(*key, GZ_SG_TW_STORE, pre, gz_tw_pre_store(loc, GZ_TW_BLOB_STATE, retain, h, pre), sig)) {
            free(pt);
            free(q);
            return 1;
        }
        q[0] = 2;
        memcpy(q + 1, pk, 32);
        q[33] = GZ_TW_BLOB_STATE;
        memcpy(q + 34, loc, 16);
        put32(q + 50, retain);
        memcpy(q + 54, sig, 64);
        put32(q + 118, (uint32_t)(n + 16));
        {
            int r = write_file(argv[6], q, 122 + n + 16) ? 1 : 0;
            free(pt);
            free(q);
            return r;
        }
    }
    if (argc == 5 && !strcmp(argv[1], "ack")) {
        uint8_t *a;
        size_t n;
        unsigned reason;
        if (strlen(argv[3]) != 66 || gz_tw_unhex(argv[3], 66, tk) || read_file(argv[4], &a, &n)) return 2;
        if (n < 2) {
            free(a);
            return 2;
        }
        reason = (unsigned)(a[0] << 8 | a[1]);
        printf("reason=%u", reason);
        if (reason == 0 && n == 2 + 121) {
            const uint8_t *k = a + 2;
            gz_tw_digest_ack(pk, k, k[16], get32(k + 17), get32(k + 21), k + 25, d);
            printf(" retain_until=%u start_height=%u signature=%s", get32(k + 17), get32(k + 21),
                   gz_tw_verify_tower(ctx, tk, d, k + 57) == 0 ? "ok" : "bad");
        }
        printf("\n");
        free(a);
        return 0;
    }
    fprintf(stderr, "usage: see the head of program/tower/client.c\n");
    return 2;
}

int main(int argc, char **argv)
{
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    uint8_t sk[32];
    gz_sg_tw_key *key = NULL;
    int r = run(ctx, argc, argv, sk, &key);
    sodium_memzero(sk, sizeof sk);
    gz_sg_tw_key_free(key);
    secp256k1_context_destroy(ctx);
    return r;
}
