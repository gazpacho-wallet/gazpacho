/* The tower's full-node port (TB-P1). See twrpc.h. */
#define _GNU_SOURCE
#include "twrpc.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sodium.h>

#include "json.h"

void gz_tw_hex(const uint8_t *b, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 15];
    }
    out[2 * n] = 0;
}

void gz_tw_hex_rev(const uint8_t b[32], char out[65])
{
    uint8_t r[32];
    size_t i;
    for (i = 0; i < 32; i++) r[i] = b[31 - i];
    gz_tw_hex(r, 32, out);
}

static int nib(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int gz_tw_unhex(const char *h, size_t hlen, uint8_t *out)
{
    size_t i;
    if (hlen % 2) return -1;
    for (i = 0; i < hlen / 2; i++) {
        int a = nib(h[2 * i]), b = nib(h[2 * i + 1]);
        if (a < 0 || b < 0) return -1;
        out[i] = (uint8_t)(a << 4 | b);
    }
    return 0;
}

int gz_tw_unhex_rev(const char *h, size_t hlen, uint8_t out[32])
{
    uint8_t t[32];
    size_t i;
    if (hlen != 64 || gz_tw_unhex(h, 64, t)) return -1;
    for (i = 0; i < 32; i++) out[i] = t[31 - i];
    return 0;
}

static void err(gz_twrpc *r, const char *fmt, const char *a)
{
    snprintf(r->last_error, sizeof r->last_error, fmt, a ? a : "");
}

/* The cookie, read at every call: the node writes a new one at each start. */
static int read_cookie(gz_twrpc *r, char *out, size_t cap)
{
    int fd = open(r->cookie_path, O_RDONLY | O_CLOEXEC);
    ssize_t n;
    if (fd < 0) {
        err(r, "cannot read the node's cookie file%s", "");
        return -1;
    }
    n = read(fd, out, cap - 1);
    close(fd);
    if (n <= 0) return -1;
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) n--;
    out[n] = 0;
    return strchr(out, ':') ? 0 : -1;
}

static int connect_to(gz_twrpc *r)
{
    struct addrinfo hints, *res, *ai;
    char port[16];
    int fd = -1;
    memset(&hints, 0, sizeof hints);
    hints.ai_socktype = SOCK_STREAM;
    snprintf(port, sizeof port, "%u", r->port);
    if (getaddrinfo(r->host, port, &hints, &res)) {
        err(r, "cannot resolve the node's host%s", "");
        return -1;
    }
    for (ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype | SOCK_CLOEXEC, ai->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) err(r, "cannot connect to the node%s", "");
    return fd;
}

static int send_all(int fd, const char *b, size_t n)
{
    while (n) {
        ssize_t w = send(fd, b, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return -1;
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

/* Reads the whole answer (the request says Connection: close). */
static char *recv_all(gz_twrpc *r, int fd, size_t *len)
{
    size_t cap = 65536, n = 0;
    char *b = malloc(cap + 1);
    if (!b) return NULL;
    for (;;) {
        struct pollfd p = {fd, POLLIN, 0};
        ssize_t got;
        int pr = poll(&p, 1, (int)(r->timeout_s ? r->timeout_s : 30) * 1000);
        if (pr <= 0) {
            free(b);
            err(r, "the node did not answer in time%s", "");
            return NULL;
        }
        if (n == cap) {
            char *nb;
            if (cap > (size_t)256 * 1024 * 1024) {
                free(b);
                return NULL;
            }
            cap *= 2;
            nb = realloc(b, cap + 1);
            if (!nb) {
                free(b);
                return NULL;
            }
            b = nb;
        }
        got = recv(fd, b + n, cap - n, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) {
            free(b);
            return NULL;
        }
        if (got == 0) break;
        n += (size_t)got;
    }
    b[n] = 0;
    *len = n;
    return b;
}

int gz_twrpc_call(gz_twrpc *r, const char *method, const char *params, char **result)
{
    char cookie[512], auth[1024], *req, *resp, *body;
    size_t rlen = 0, blen, reqcap, ntok = 0, i;
    int fd, code = 0;
    gz_json_tok *toks;
    *result = NULL;
    if (read_cookie(r, cookie, sizeof cookie)) {
        if (!r->last_error[0]) err(r, "bad cookie file%s", "");
        return -1;
    }
    sodium_bin2base64(auth, sizeof auth, (const unsigned char *)cookie, strlen(cookie),
                      sodium_base64_VARIANT_ORIGINAL);
    sodium_memzero(cookie, sizeof cookie);
    blen = strlen(method) + strlen(params) + 64;
    reqcap = blen + 512;
    req = malloc(reqcap);
    body = malloc(blen);
    if (!req || !body) {
        free(req);
        free(body);
        return -1;
    }
    snprintf(body, blen, "{\"jsonrpc\":\"1.0\",\"id\":1,\"method\":\"%s\",\"params\":%s}", method, params);
    snprintf(req, reqcap,
             "POST / HTTP/1.1\r\nHost: %s\r\nAuthorization: Basic %s\r\nContent-Type: application/json\r\n"
             "Connection: close\r\nContent-Length: %zu\r\n\r\n%s",
             r->host, auth, strlen(body), body);
    sodium_memzero(auth, sizeof auth);
    free(body);
    fd = connect_to(r);
    if (fd < 0) {
        sodium_memzero(req, strlen(req));
        free(req);
        return -1;
    }
    if (send_all(fd, req, strlen(req))) {
        sodium_memzero(req, strlen(req));
        free(req);
        close(fd);
        err(r, "cannot send to the node%s", "");
        return -1;
    }
    sodium_memzero(req, strlen(req));
    free(req);
    resp = recv_all(r, fd, &rlen);
    close(fd);
    if (!resp) return -1;
    if (sscanf(resp, "HTTP/1.%*d %d", &code) != 1) {
        free(resp);
        err(r, "not an HTTP answer%s", "");
        return -1;
    }
    body = strstr(resp, "\r\n\r\n");
    if (!body) {
        free(resp);
        return -1;
    }
    body += 4;
    blen = rlen - (size_t)(body - resp);
    if (code == 401) {
        free(resp);
        err(r, "the node refused the cookie%s", "");
        return -1;
    }
    /* every byte of a block's hex is one string; arrays of txids need a
     * token each */
    {
        size_t cap = blen / 8 + 64;
        toks = malloc(cap * sizeof *toks);
        if (!toks || !gz_chain_json_parse(body, blen, toks, cap, &ntok) || toks[0].type != GZ_JSON_OBJECT) {
            free(toks);
            free(resp);
            err(r, "the node's answer is not the expected JSON%s", "");
            return -1;
        }
    }
    {
        size_t res_i = 0, err_i = 0;
        for (i = 1; i < ntok; i = toks[i + 1].next) {
            if (gz_json_str_eq(body, &toks[i], "result")) res_i = i + 1;
            if (gz_json_str_eq(body, &toks[i], "error")) err_i = i + 1;
            if (toks[i + 1].next >= ntok) break;
        }
        if (err_i && toks[err_i].type == GZ_JSON_OBJECT) {
            size_t j;
            r->last_error[0] = 0;
            for (j = err_i + 1; j < toks[err_i].next; j = toks[j + 1].next) {
                if (gz_json_str_eq(body, &toks[j], "message") && toks[j + 1].type == GZ_JSON_STRING) {
                    size_t l = toks[j + 1].end - toks[j + 1].start;
                    if (l >= sizeof r->last_error) l = sizeof r->last_error - 1;
                    memcpy(r->last_error, body + toks[j + 1].start, l);
                    r->last_error[l] = 0;
                }
                if (toks[j + 1].next >= toks[err_i].next) break;
            }
            free(toks);
            free(resp);
            return -1;
        }
        if (!res_i) {
            free(toks);
            free(resp);
            err(r, "no result in the node's answer%s", "");
            return -1;
        }
        {
            size_t s = toks[res_i].start, e = toks[res_i].end;
            if (toks[res_i].type == GZ_JSON_STRING) {
                s--;
                e++;   /* keep the quotes */
            }
            *result = malloc(e - s + 1);
            if (!*result) {
                free(toks);
                free(resp);
                return -1;
            }
            memcpy(*result, body + s, e - s);
            (*result)[e - s] = 0;
        }
    }
    free(toks);
    free(resp);
    r->last_error[0] = 0;
    return 0;
}

/* A JSON string result without its quotes, in place. */
static char *unquote(char *s)
{
    size_t n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        memmove(s, s + 1, n - 2);
        s[n - 2] = 0;
    }
    return s;
}

int gz_twrpc_network_id(const char *chain)
{
    if (!strcmp(chain, "signet")) return 1;
    if (!strcmp(chain, "test") || !strcmp(chain, "testnet4")) return 2;
    if (!strcmp(chain, "regtest")) return 3;
    return 0;   /* main, or anything unknown */
}

int gz_twrpc_chain(gz_twrpc *r, char chain[32], uint32_t *height, uint8_t best[32])
{
    char *res;
    gz_json_tok toks[512];
    size_t n, i, len;
    int have = 0;
    if (gz_twrpc_call(r, "getblockchaininfo", "[]", &res)) return -1;
    len = strlen(res);
    if (!gz_chain_json_parse(res, len, toks, 512, &n) || toks[0].type != GZ_JSON_OBJECT) {
        free(res);
        return -1;
    }
    for (i = 1; i < n; i = toks[i + 1].next) {
        const gz_json_tok *k = &toks[i], *v = &toks[i + 1];
        size_t l = v->end - v->start;
        if (gz_json_str_eq(res, k, "chain") && v->type == GZ_JSON_STRING && l < 32) {
            memcpy(chain, res + v->start, l);
            chain[l] = 0;
            have |= 1;
        } else if (gz_json_str_eq(res, k, "blocks")) {
            uint64_t h;
            if (gz_json_u64(res, v, &h) && h < 0xfffffff0u) {
                *height = (uint32_t)h;
                have |= 2;
            }
        } else if (gz_json_str_eq(res, k, "bestblockhash") && v->type == GZ_JSON_STRING) {
            if (gz_tw_unhex_rev(res + v->start, l, best) == 0) have |= 4;
        }
        if (v->next >= n) break;
    }
    free(res);
    return have == 7 ? 0 : -1;
}

int gz_twrpc_block_hash(gz_twrpc *r, uint32_t height, uint8_t hash[32])
{
    char p[32], *res;
    int rc;
    snprintf(p, sizeof p, "[%u]", height);
    if (gz_twrpc_call(r, "getblockhash", p, &res)) return -1;
    unquote(res);
    rc = gz_tw_unhex_rev(res, strlen(res), hash);
    free(res);
    return rc;
}

static int hex_result(char *res, uint8_t **raw, size_t *len)
{
    size_t n;
    unquote(res);
    n = strlen(res);
    if (n % 2 || n == 0) return -1;
    *raw = malloc(n / 2);
    if (!*raw) return -1;
    if (gz_tw_unhex(res, n, *raw)) {
        free(*raw);
        *raw = NULL;
        return -1;
    }
    *len = n / 2;
    return 0;
}

int gz_twrpc_block(gz_twrpc *r, const uint8_t hash[32], uint8_t **raw, size_t *len)
{
    char p[80], h[65], *res;
    int rc;
    gz_tw_hex_rev(hash, h);
    snprintf(p, sizeof p, "[\"%s\",0]", h);
    if (gz_twrpc_call(r, "getblock", p, &res)) return -1;
    rc = hex_result(res, raw, len);
    free(res);
    return rc;
}

int gz_twrpc_rawtx(gz_twrpc *r, const uint8_t txid[32], uint8_t **raw, size_t *len)
{
    char p[80], h[65], *res;
    int rc;
    gz_tw_hex_rev(txid, h);
    snprintf(p, sizeof p, "[\"%s\",false]", h);
    if (gz_twrpc_call(r, "getrawtransaction", p, &res)) return -1;
    rc = hex_result(res, raw, len);
    free(res);
    return rc;
}

int gz_twrpc_rawtx_in(gz_twrpc *r, const uint8_t txid[32], const uint8_t block[32], uint8_t **raw, size_t *len)
{
    char p[160], h[65], b[65], *res;
    int rc;
    gz_tw_hex_rev(txid, h);
    gz_tw_hex_rev(block, b);
    snprintf(p, sizeof p, "[\"%s\",false,\"%s\"]", h, b);
    if (gz_twrpc_call(r, "getrawtransaction", p, &res)) return -1;
    rc = hex_result(res, raw, len);
    free(res);
    return rc;
}

int gz_twrpc_block_txids(gz_twrpc *r, const uint8_t hash[32], uint8_t (**txids)[32], size_t *n)
{
    char p[80], h[65], *res;
    size_t len, cap, ntok, i, k = 0;
    gz_json_tok *toks;
    *txids = NULL;
    *n = 0;
    gz_tw_hex_rev(hash, h);
    snprintf(p, sizeof p, "[\"%s\",1]", h);
    if (gz_twrpc_call(r, "getblock", p, &res)) return -1;
    len = strlen(res);
    cap = len / 8 + 64;
    toks = malloc(cap * sizeof *toks);
    if (!toks || !gz_chain_json_parse(res, len, toks, cap, &ntok) || toks[0].type != GZ_JSON_OBJECT) {
        free(toks);
        free(res);
        return -1;
    }
    /* the object's members: key, value; the value of "tx" is an array of txids */
    for (i = 1; i + 1 < ntok; i = toks[i + 1].next) {
        const gz_json_tok *key = &toks[i], *val = &toks[i + 1];
        size_t j;
        if (key->end - key->start != 2 || memcmp(res + key->start, "tx", 2) != 0) continue;
        if (val->type != GZ_JSON_ARRAY) break;
        *txids = malloc((val->size + 1) * sizeof **txids);
        if (!*txids) break;
        for (j = i + 2; j < val->next; j++)
            if (toks[j].type == GZ_JSON_STRING &&
                gz_tw_unhex_rev(res + toks[j].start, toks[j].end - toks[j].start, (*txids)[k]) == 0)
                k++;
        {
            int ok = k == val->size;
            *n = k;
            free(toks);
            free(res);
            return ok ? 0 : -1;
        }
    }
    free(*txids);
    *txids = NULL;
    free(toks);
    free(res);
    return -1;
}

int gz_twrpc_mempool(gz_twrpc *r, uint8_t (**txids)[32], size_t *n)
{
    char *res;
    size_t len, cap, ntok, i, k = 0;
    gz_json_tok *toks;
    *txids = NULL;
    *n = 0;
    if (gz_twrpc_call(r, "getrawmempool", "[false]", &res)) return -1;
    len = strlen(res);
    cap = len / 60 + 16;
    toks = malloc(cap * sizeof *toks);
    if (!toks || !gz_chain_json_parse(res, len, toks, cap, &ntok) || toks[0].type != GZ_JSON_ARRAY) {
        free(toks);
        free(res);
        return -1;
    }
    *txids = malloc((toks[0].size + 1) * sizeof **txids);
    if (!*txids) {
        free(toks);
        free(res);
        return -1;
    }
    for (i = 1; i < ntok; i++)
        if (toks[i].type == GZ_JSON_STRING &&
            gz_tw_unhex_rev(res + toks[i].start, toks[i].end - toks[i].start, (*txids)[k]) == 0)
            k++;
    *n = k;
    free(toks);
    free(res);
    return 0;
}

int gz_twrpc_send(gz_twrpc *r, const uint8_t *raw, size_t len)
{
    char *p = malloc(2 * len + 16), *res;
    if (!p) return -1;
    p[0] = '[';
    p[1] = '"';
    gz_tw_hex(raw, len, p + 2);
    strcat(p, "\"]");
    if (gz_twrpc_call(r, "sendrawtransaction", p, &res)) {
        free(p);
        /* already in the mempool or the chain: the rung is out */
        if (strstr(r->last_error, "already") || strstr(r->last_error, "txn-already-known")) return 0;
        return -1;
    }
    free(p);
    free(res);
    return 0;
}

int gz_twrpc_incremental_fee(gz_twrpc *r, uint64_t *sat_per_kvb)
{
    char *res;
    gz_json_tok toks[512];
    size_t n, i;
    int ok = -1;
    if (gz_twrpc_call(r, "getnetworkinfo", "[]", &res)) return -1;
    if (gz_chain_json_parse(res, strlen(res), toks, 512, &n) && toks[0].type == GZ_JSON_OBJECT) {
        for (i = 1; i < n; i = toks[i + 1].next) {
            if (gz_json_str_eq(res, &toks[i], "incrementalfee") &&
                gz_json_decimal_scaled(res, &toks[i + 1], 8, sat_per_kvb))
                ok = 0;
            if (toks[i + 1].next >= n) break;
        }
    }
    free(res);
    return ok;
}
