/* SPDX-License-Identifier: MIT */
/* The `gazpacho diag` command line (spec/diagnostics.md 3.3): one call of
 * local-api.md 20.5 on the running program's local socket, with the socket
 * token (storage 12.2). Nothing reads the trace files directly. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <openssl/crypto.h>
#include <openssl/sha.h>

#include "gzp.h"

static int usage(void)
{
    fprintf(stderr,
            "usage: gazpacho diag --data-dir DIR status\n"
            "       gazpacho diag --data-dir DIR on 1h|24h|restart\n"
            "       gazpacho diag --data-dir DIR off\n"
            "       gazpacho diag --data-dir DIR show [--level full] [--type T] [--component C] [--limit N]\n"
            "       gazpacho diag --data-dir DIR erase\n");
    return GZP_EXIT_USAGE;
}

/* The token the running program wrote for this folder (storage 12.2): owned by
 * this account and closed to others, or refused. */
static int read_token(const char *real, char *out, size_t cap)
{
    uint8_t h[32];
    char hex[17], dir[PATH_MAX], path[PATH_MAX + 16];
    const char *rt = getenv("XDG_RUNTIME_DIR");
    struct stat st;
    SHA256((const unsigned char *)real, strlen(real), h);
    for (int i = 0; i < 8; i++)
        snprintf(hex + 2 * i, 3, "%02x", h[i]);
    if (rt && rt[0] == '/')
        snprintf(dir, sizeof dir, "%s/gazpacho-%s", rt, hex);
    else
        snprintf(dir, sizeof dir, "/tmp/gazpacho-%lu-%s", (unsigned long)geteuid(), hex);
    snprintf(path, sizeof path, "%s/socket.token", dir);
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return -1;
    if (fstat(fd, &st) != 0 || st.st_uid != geteuid() || (st.st_mode & 077) != 0) {
        close(fd);
        return -1;
    }
    ssize_t n = read(fd, out, cap - 1);
    close(fd);
    if (n <= 0)
        return -1;
    out[n] = 0;
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r'))
        out[--n] = 0;
    return 0;
}

/* One request; prints the answer's body; 0 for a 2xx answer. */
static int call(const char *real, const char *method, const char *path, const char *body)
{
    char token[128], sock[PATH_MAX + 32];
    struct sockaddr_un a;
    if (read_token(real, token, sizeof token) != 0) {
        fprintf(stderr, "gazpacho: no socket token for this folder: is the program running and unlocked?\n");
        return GZP_EXIT_FAILED;
    }
    snprintf(sock, sizeof sock, "%s/interface.sock", real);
    if (strlen(sock) >= sizeof a.sun_path) {
        OPENSSL_cleanse(token, sizeof token);
        fprintf(stderr, "gazpacho: the data folder's path is too long for the local socket\n");
        return GZP_EXIT_FAILED;
    }
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, sock, strlen(sock));
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        if (fd >= 0)
            close(fd);
        OPENSSL_cleanse(token, sizeof token);
        fprintf(stderr, "gazpacho: the program is not answering on its local socket\n");
        return GZP_EXIT_FAILED;
    }
    size_t blen = body ? strlen(body) : 0;
    char *req = malloc(1024 + blen);
    if (!req) {
        close(fd);
        OPENSSL_cleanse(token, sizeof token);
        return GZP_EXIT_FAILED;
    }
    int rl = snprintf(req, 1024 + blen,
                      "%s /api/v1%s HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer %s\r\n"
                      "Connection: close\r\n%s%zu\r\n\r\n%s",
                      method, path, token, body ? "Content-Type: application/json\r\nContent-Length: "
                                                : "Content-Length: ",
                      blen, body ? body : "");
    OPENSSL_cleanse(token, sizeof token);
    int ok = rl > 0;
    for (size_t off = 0; ok && off < (size_t)rl;) {
        ssize_t w = write(fd, req + off, (size_t)rl - off);
        if (w <= 0)
            ok = 0;
        else
            off += (size_t)w;
    }
    OPENSSL_cleanse(req, 1024 + blen);
    free(req);
    size_t cap = 1 << 16, len = 0;
    char *resp = malloc(cap + 1);
    while (ok && resp) {
        if (len == cap) {
            char *more = cap < (64u << 20) ? realloc(resp, cap * 2 + 1) : NULL;
            if (!more)
                break;
            resp = more;
            cap *= 2;
        }
        ssize_t r = read(fd, resp + len, cap - len);
        if (r <= 0)
            break;
        len += (size_t)r;
    }
    close(fd);
    if (!ok || !resp || len < 12) {
        free(resp);
        fprintf(stderr, "gazpacho: no answer from the program\n");
        return GZP_EXIT_FAILED;
    }
    resp[len] = 0;
    int status = atoi(resp + 9);
    char *b = strstr(resp, "\r\n\r\n");
    printf("%s\n", b ? b + 4 : "");
    fflush(stdout);
    free(resp);
    return status >= 200 && status < 300 ? 0 : GZP_EXIT_FAILED;
}

int gzp_diag_cli(int argc, char **argv)
{
    const char *dir = NULL;
    int i = 2;
    if (i + 1 < argc && !strcmp(argv[i], "--data-dir")) {
        dir = argv[i + 1];
        i += 2;
    }
    if (!dir || i >= argc)
        return usage();
    char real[PATH_MAX];
    if (!realpath(dir, real)) {
        fprintf(stderr, "gazpacho: the data folder does not exist\n");
        return GZP_EXIT_USAGE;
    }
    const char *cmd = argv[i++];
    if (!strcmp(cmd, "status") && i == argc)
        return call(real, "GET", "/settings/diagnostics", NULL);
    if (!strcmp(cmd, "off") && i == argc)
        return call(real, "PATCH", "/settings/diagnostics", "{\"mode\":\"off\"}");
    if (!strcmp(cmd, "on") && i + 1 == argc) {
        const char *m = !strcmp(argv[i], "1h") ? "1h" : !strcmp(argv[i], "24h") ? "24h"
                      : !strcmp(argv[i], "restart") ? "until_restart" : NULL;
        char b[64];
        if (!m)
            return usage();
        snprintf(b, sizeof b, "{\"mode\":\"%s\"}", m);
        return call(real, "PATCH", "/settings/diagnostics", b);
    }
    if (!strcmp(cmd, "erase") && i == argc)
        return call(real, "POST", "/diagnostics/erase", "{\"confirm\":\"erase_diagnostics\"}");
    if (!strcmp(cmd, "show")) {
        char q[512] = "/diagnostics/entries?";
        size_t at = strlen(q);
        for (; i + 1 < argc; i += 2) {
            const char *k = argv[i], *v = argv[i + 1], *name = NULL;
            if (!strcmp(k, "--level")) name = "level";
            else if (!strcmp(k, "--type")) name = "type";
            else if (!strcmp(k, "--component")) name = "component";
            else if (!strcmp(k, "--limit")) name = "limit";
            /* the server checks every value; only plain characters are passed */
            for (const char *c = v; name && *c; c++)
                if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_'))
                    name = NULL;
            if (!name)
                return usage();
            at += (size_t)snprintf(q + at, sizeof q - at, "%s%s=%s", at > 21 ? "&" : "", name, v);
            if (at >= sizeof q)
                return usage();
        }
        if (i != argc)
            return usage();
        return call(real, "GET", q, NULL);
    }
    return usage();
}
