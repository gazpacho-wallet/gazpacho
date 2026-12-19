/* gz-tower-client: a small test tool, the member's side of the tower for
 * the regtest scenarios. Secrets and the backup root are read from files,
 * never from arguments.
 *
 * MEMBER_FILE is a test member: a 64-byte test seed, then the session
 * number t (u32 big-endian). The session key is the wallet signer's session
 * key t over that seed (m/254315617'/net'/9'/0'/t'; docs/notes/signer-process.md
 * 5.9): the tool makes a signer over the seed and every request is signed
 * there (gz_sg_tw_session_sign); no session secret is ever in this process
 * outside the signer, or in any file. keygen writes a fresh random seed and
 * t = 0.
 *
 * The test build's spool (gazpacho-tower-test), kept for the older regtest
 * (regtest network):
 *   gz-tower-client keygen MEMBER_FILE
 *   gz-tower-client open   MEMBER_FILE TOWER_KEY_HEX STATE_BLOB_SIZE OUT.req
 *   gz-tower-client store  MEMBER_FILE TXID_HEX PLAINTEXT_FILE RETAIN_UNTIL OUT.req
 *   gz-tower-client ack    MEMBER_FILE TOWER_KEY_HEX ANSWER.rep
 *
 * The wire (watchtower.md 3.4) over BOLT 8, the member library (TB-M1):
 *   gz-tower-client w MEMBER_FILE HOST:PORT TOWER_KEY_HEX NETWORK STATE_BLOB_SIZE ACTION ...
 * which checks the terms, opens the session (MEMBER_FILE's session t; opening
 * again is answered as opened) and then does ACTION:
 *   store   TXID_HEX PLAINTEXT_FILE RETAIN_UNTIL      a state blob (2.1)
 *   check   TXID_HEX PLAINTEXT_FILE                   our bytes still held?
 *   factory ROOT_FILE J FACTORY_ID_HEX HELD_FILE RETAIN_UNTIL
 *                                                     a live factory blob (2.4.1)
 *   ended   ROOT_FILE J RETAIN_UNTIL                  its tombstone
 *   scan    ROOT_FILE OUT_DIR                         the seed-only read: j from 0
 *                                                     until 8 in a row are missing;
 *                                                     "scan=incomplete" (exit 5) when
 *                                                     the tower stops answering
 *   status                                            the tower's tip and count
 * NETWORK is 1 signet, 2 testnet4, 3 regtest. ROOT_FILE holds the 32-byte
 * backup_root (keys.md 13). store, factory and ended print "reason=N" and,
 * when acknowledged, "signature=ok start_height=H"; scan prints one line
 * "j=J status=S factory=HEX held_len=L" for each blob found, writes the
 * JR-1 record to OUT_DIR/held.J and ends with "found=N next=J". */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>
#include <secp256k1.h>
#include <sodium.h>

#include "gazpacho/signer.h"
#include "gazpacho/signer_tower.h"
#include "gazpacho/tower.h"
#include "gazpacho/tower_member.h"
#include "twlink.h"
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

/* The test member: its seed (read through the signer's seed source only)
 * and its session number. */
typedef struct {
    uint8_t seed[64];
    uint32_t t;
} member_t;

static int member_seed(void *ctx, uint8_t out[64])
{
    memcpy(out, ((const member_t *)ctx)->seed, 64);
    return 1;
}

static void member_rand(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx;
    (void)purpose;
    randombytes_buf(out, len);
}

static int load_member(const char *p, member_t *m)
{
    uint8_t *b;
    size_t n;
    if (read_file(p, &b, &n)) return -1;
    if (n != 68) {
        sodium_memzero(b, n);
        free(b);
        return -1;
    }
    memcpy(m->seed, b, 64);
    m->t = get32(b + 64);
    sodium_memzero(b, n);
    free(b);
    return 0;
}

/* A member signer over m's seed on `net` (epoch 0). NULL on failure. */
static gz_signer_t *member_signer(const secp256k1_context *ctx, member_t *m, gzw_network net)
{
    gz_sg_config_t c;
    gz_signer_t *sg = sodium_malloc(gz_signer_size());
    if (!sg) return NULL;
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = GZ_SG_ROLE_MEMBER;
    c.network = net;
    c.max_feerate = 1000;
    c.seed.seed = member_seed;
    c.seed.ctx = m;
    c.random.fill = member_rand;
    if (gz_signer_init(sg, gz_signer_size(), &c) != GZ_SG_OK) {
        sodium_free(sg);
        return NULL;
    }
    return sg;
}

static void signer_free(gz_signer_t *sg)
{
    if (!sg) return;
    gz_signer_wipe(sg);
    sodium_free(sg);
}

/* The tool's journal: MEMBER_FILE already holds t; nothing more to keep. */
static int member_journal(void *ctx, const gz_twm_session_rec *r)
{
    return ((const member_t *)ctx)->t == r->t ? 0 : -1;
}

/* ------------------------------------------------------------- the wire */

typedef struct wctx {
    secp256k1_context *ctx;
    gz_twl l;
    gz_twm_session s;
    uint8_t network;
    uint8_t root[32];
    const char *out_dir;
} wctx;

static void hexout(const uint8_t *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) printf("%02x", b[i]);
}

static int load32(const char *path, uint8_t out[32])
{
    uint8_t *b;
    size_t n;
    if (read_file(path, &b, &n)) return -1;
    if (n != 32) {
        sodium_memzero(b, n);
        free(b);
        return -1;
    }
    memcpy(out, b, 32);
    sodium_memzero(b, 32);
    free(b);
    return 0;
}

/* Store one blob and print the outcome; 0 when acknowledged with a good signature. */
static int w_store(wctx *w, uint8_t kind, const uint8_t loc[16], uint32_t retain, const uint8_t *blob, size_t len)
{
    gz_tww_msg q, a;
    gz_twm_ack ack;
    uint16_t reason = 0;
    int rc;
    gz_twm_req_store(w->ctx, &w->s, kind, loc, retain, blob, len, &q);
    if (gz_twl_ask(&w->l, &q, &a)) {
        printf("reason=closed\n");
        return 1;
    }
    rc = gz_twm_check_stored(w->ctx, &w->s, kind, loc, retain, blob, len, &a, &ack, &reason);
    if (rc == GZ_TWM_OK)
        printf("reason=0 signature=ok start_height=%u\n", ack.start_height);
    else if (rc == GZ_TWM_REFUSED)
        printf("reason=%u\n", reason);
    else
        printf("reason=bad\n");
    return rc == GZ_TWM_OK ? 0 : 1;
}

typedef struct scan_state {
    wctx *w;
    unsigned printed;
} scan_state;

/* One j of the read after a restore: 1 when a blob there decrypts. */
static int scan_one(void *c, uint64_t j)
{
    scan_state *st = c;
    wctx *w = st->w;
    gz_tww_msg q, a;
    size_t off = 2;
    unsigned n, i;
    int ok = 0;
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_BACKUP_READ;
    gz_tw_fb_locator(w->root, w->s.tower_key, j, q.locator);
    gz_tww_set(&q, GZ_TWW_R_LOCATOR);
    if (gz_twl_ask(&w->l, &q, &a) || a.kind != GZ_TWW_K_BACKUP_BLOB ||
        gz_tww_blobs_each(a.blobs, a.blobs_len, NULL, NULL) < 0)
        return -1;   /* not answered: refused, dropped, or malformed; never "missing" */
    n = (unsigned)(a.blobs[0] << 8 | a.blobs[1]);
    for (i = 0; i < n; i++) {
        size_t len = (size_t)get32(a.blobs + off);
        gz_twm_fb fb;
        uint8_t *pt;
        if (gz_twm_fb_open(w->root, w->s.tower_key, j, a.blobs + off + 4, len, &fb, &pt) == 0) {
            char path[4096];
            if (ok == 0) ok = 1;
            printf("j=%llu status=%u factory=", (unsigned long long)j, fb.status);
            hexout(fb.factory_id, 32);
            printf(" held_len=%zu\n", fb.held_len);
            snprintf(path, sizeof path, "%s/held.%llu", w->out_dir, (unsigned long long)j);
            if (fb.status == GZ_TWM_FB_LIVE && write_file(path, fb.held, fb.held_len)) ok = -1;
            st->printed++;
            sodium_memzero(pt, len - GZ_TW_XNONCE_LEN - GZ_TW_TAG_LEN);
            free(pt);
        }
        off += 4 + len;
    }
    return ok;
}

static int link_open(const wctx *w)
{
    uint8_t k[33];
    return gz_conn_remote_static(&w->l.c, k) == GZ_CONN_OK;
}

static int w_action(wctx *w, int argc, char **argv)
{
    if ((argc == 4 && !strcmp(argv[0], "store")) || (argc == 3 && !strcmp(argv[0], "check"))) {
        uint8_t T[32], loc[16], *pt, *blob;
        size_t n;
        int r;
        if (gz_tw_unhex_rev(argv[1], strlen(argv[1]), T) || read_file(argv[2], &pt, &n)) return 2;
        if (!(blob = malloc(n + GZ_TW_TAG_LEN))) {
            free(pt);
            return 1;
        }
        gz_tw_state_locator(T, loc);
        gz_tw_state_seal(T, pt, n, blob);
        if (!strcmp(argv[0], "store")) {
            r = w_store(w, GZ_TW_BLOB_STATE, loc, (uint32_t)strtoul(argv[3], NULL, 10), blob, n + GZ_TW_TAG_LEN);
        } else {
            gz_tww_msg q, a;
            uint8_t ch[32];
            uint16_t reason = 0;
            int rc;
            randombytes_buf(ch, 32);
            gz_twm_req_check(w->ctx, &w->s, loc, ch, &q);
            rc = gz_twl_ask(&w->l, &q, &a) ? GZ_TWM_BAD
                                           : gz_twm_check_checked(w->ctx, &w->s, loc, ch, blob, n + GZ_TW_TAG_LEN, &a,
                                                                  &reason);
            printf("check=%s\n", rc == GZ_TWM_OK ? "ok" : rc == GZ_TWM_NONE ? "none" : rc == GZ_TWM_LOST ? "lost" : "bad");
            r = rc == GZ_TWM_OK ? 0 : 1;
        }
        free(pt);
        free(blob);
        return r;
    }
    if ((argc == 6 && !strcmp(argv[0], "factory")) || (argc == 4 && !strcmp(argv[0], "ended"))) {
        gz_twm_fb fb;
        uint8_t nonce[24], loc[16], *blob, *held = NULL;
        size_t len, hl = 0;
        int r;
        if (load32(argv[1], w->root)) return 2;
        memset(&fb, 0, sizeof fb);
        fb.j = strtoull(argv[2], NULL, 10);
        fb.status = GZ_TWM_FB_ENDED;
        if (argc == 6) {
            fb.status = GZ_TWM_FB_LIVE;
            if (strlen(argv[3]) != 64 || gz_tw_unhex(argv[3], 64, fb.factory_id) || read_file(argv[4], &held, &hl))
                return 2;
            fb.held = held;
            fb.held_len = hl;
        }
        randombytes_buf(nonce, 24);
        if (gz_twm_fb_seal(w->root, w->s.tower_key, nonce, &fb, &blob, &len, loc)) {
            free(held);
            return 1;
        }
        r = w_store(w, GZ_TW_BLOB_BACKUP, loc, (uint32_t)strtoul(argv[argc - 1], NULL, 10), blob, len);
        free(blob);
        free(held);
        return r;
    }
    if (argc == 3 && !strcmp(argv[0], "scan")) {
        uint64_t found[64];
        gz_twm_scan_state ss;
        scan_state st;
        int rc, tries = 0;
        if (load32(argv[1], w->root)) return 2;
        w->out_dir = argv[2];
        st.w = w;
        st.printed = 0;
        memset(&ss, 0, sizeof ss);
        /* a refusal (rate_limited) is waited out and the scan resumed at the same j; an
           incomplete scan is reported as such, never as a short complete one (2.4.1) */
        while ((rc = gz_twm_scan(&ss, scan_one, &st, found, 64)) == GZ_TWM_SCAN_RETRY && ++tries <= 12 &&
               link_open(w))
            sleep(5);
        if (rc != GZ_TWM_SCAN_DONE) {
            printf("scan=incomplete at=%llu found=%zu\n", (unsigned long long)ss.i, ss.n);
            return 5;
        }
        printf("found=%zu next=%llu\n", ss.n, (unsigned long long)ss.next);
        return 0;
    }
    if (argc == 1 && !strcmp(argv[0], "status")) {
        gz_tww_msg q, a;
        uint8_t ch[32], th[32];
        uint32_t h = 0, cnt = 0;
        uint16_t reason = 0;
        randombytes_buf(ch, 32);
        gz_twm_req_status(w->ctx, &w->s, ch, &q);
        if (gz_twl_ask(&w->l, &q, &a) || gz_twm_check_status(w->ctx, &w->s, ch, &a, &h, th, &cnt, &reason)) {
            printf("status=bad reason=%u\n", reason);
            return 1;
        }
        printf("tip=%u blobs=%u\n", h, cnt);
        return 0;
    }
    return 2;
}

static int run_wire(secp256k1_context *ctx, int argc, char **argv, member_t *mem, gz_signer_t **sg)
{
    static const gzw_network nets[4] = {GZW_NET_REGTEST, GZW_NET_SIGNET, GZW_NET_TESTNET4, GZW_NET_REGTEST};
    wctx w;
    gz_tww_msg q, a;
    uint8_t tk[33];
    char host[256], *colon;
    unsigned long port;
    uint32_t size;
    int r;
    /* w SECRET HOST:PORT KEY NETWORK SIZE ACTION ... */
    if (argc < 8 || strlen(argv[4]) != 66 || gz_tw_unhex(argv[4], 66, tk) || strlen(argv[3]) >= sizeof host) return 2;
    snprintf(host, sizeof host, "%s", argv[3]);
    if (!(colon = strrchr(host, ':'))) return 2;
    *colon = 0;
    port = strtoul(colon + 1, NULL, 10);
    size = (uint32_t)strtoul(argv[6], NULL, 10);
    memset(&w, 0, sizeof w);
    w.ctx = ctx;
    w.network = (uint8_t)strtoul(argv[5], NULL, 10);
    if (port == 0 || port > 65535 || w.network < 1 || w.network > 3 || load_member(argv[2], mem) ||
        !(*sg = member_signer(ctx, mem, nets[w.network])) ||
        gz_twm_session_open(&w.s, *sg, mem->t, tk, size, member_journal, mem))
        return 2;
    if (gz_twl_init(&w.l)) return 1;
    if (gz_twl_connect(&w.l, ctx, host, (uint16_t)port, tk, w.network, 10000)) {
        printf("connect=failed\n");
        gz_twl_close(&w.l);
        gz_twm_session_wipe(&w.s);
        return 3;
    }
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    if (gz_twl_ask(&w.l, &q, &a) || (r = gz_twm_terms_ok(&a, w.network, size)) != 0) {
        printf("terms=refused\n");
        r = 4;
        goto out;
    }
    gz_twm_req_open(ctx, &w.s, w.network, &q);
    memset(&a, 0, sizeof a);
    if (gz_twl_ask(&w.l, &q, &a) || a.kind != GZ_TWW_K_SESSION_OPENED) {
        printf("open=refused reason=%u\n", a.kind == GZ_TWW_K_REJECT ? a.reason : 0);
        r = 4;
        goto out;
    }
    r = w_action(&w, argc - 7, argv + 7);
out:
    gz_twl_close(&w.l);
    sodium_memzero(w.root, sizeof w.root);
    gz_twm_session_wipe(&w.s);
    return r;
}

/* The session key signs in the wallet's signer only (WT-8; signer-process.md
 * 5.9): this process gives the signer the test seed and asks for t's public
 * key and signatures. */
static int run(secp256k1_context *ctx, int argc, char **argv, member_t *mem, gz_signer_t **sg)
{
    uint8_t pk[32], tk[33], d[32], sig[64], pre[GZ_SG_TW_PRE_MAX];
    if (argc >= 2 && !strcmp(argv[1], "w")) return run_wire(ctx, argc, argv, mem, sg);
    if (argc == 3 && !strcmp(argv[1], "keygen")) {
        uint8_t b[68];
        int fd;
        if (getrandom(b, 64, 0) != 64) return 1;
        memset(b + 64, 0, 4);   /* t = 0 */
        fd = open(argv[2], O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0 || write(fd, b, sizeof b) != (ssize_t)sizeof b) {
            sodium_memzero(b, sizeof b);
            return 1;
        }
        sodium_memzero(b, sizeof b);
        close(fd);
        return 0;
    }
    if (argc < 3 || load_member(argv[2], mem) || !(*sg = member_signer(ctx, mem, GZW_NET_REGTEST)) ||
        gz_sg_tw_session_pub(*sg, mem->t, pk, NULL) != GZ_SG_OK) {
        fprintf(stderr, "usage: see the head of program/tower/client.c\n");
        return 2;
    }
    if (argc == 6 && !strcmp(argv[1], "open")) {
        uint8_t q[1 + 32 + 4 + 64 + 16];
        uint32_t size = (uint32_t)strtoul(argv[4], NULL, 10);
        if (strlen(argv[3]) != 66 || gz_tw_unhex(argv[3], 66, tk)) return 2;
        if (gz_sg_tw_session_sign(*sg, mem->t, GZ_SG_TW_SESSION, pre, gz_tw_pre_session(tk, pk, size, pre), sig))
            return 1;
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
        if (gz_sg_tw_session_sign(*sg, mem->t, GZ_SG_TW_STORE, pre, gz_tw_pre_store(loc, GZ_TW_BLOB_STATE, retain, h, pre),
                                  sig)) {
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
    member_t *mem;
    gz_signer_t *sg = NULL;
    int r;
    if (!ctx || sodium_init() < 0 || !(mem = sodium_malloc(sizeof *mem))) return 1;
    memset(mem, 0, sizeof *mem);
    r = run(ctx, argc, argv, mem, &sg);
    signer_free(sg);
    sodium_memzero(mem, sizeof *mem);
    sodium_free(mem);
    secp256k1_context_destroy(ctx);
    return r;
}
