/* SPDX-License-Identifier: MIT */
/* The `gazpacho diag` command line (spec/diagnostics.md 3.3): one call of
 * local-api.md 20.5 on the running program's local socket, with the socket
 * token (storage 12.2). Nothing reads the trace files directly. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <openssl/crypto.h>
#include <openssl/sha.h>

#include "gazpacho/api_json.h"
#include "gzp.h"

static int usage(void)
{
    fprintf(stderr,
            "usage: gazpacho diag --data-dir DIR status\n"
            "       gazpacho diag --data-dir DIR on 1h|24h|restart\n"
            "       gazpacho diag --data-dir DIR off\n"
            "       gazpacho diag --data-dir DIR show [--level full] [FILTERS] [--limit N] [--follow]\n"
            "       gazpacho diag --data-dir DIR chain CORR [--run RUN] [--level full]\n"
            "       gazpacho diag --data-dir DIR export --level redacted|full [FILTERS] --out FILE\n"
            "       gazpacho diag --data-dir DIR erase\n"
            "FILTERS: --type T --component C --factory F --lobby L --channel N --from SECONDS --to SECONDS\n");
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

/* One request on the local socket. The answer's status goes to *status; its
 * body either to *body_out (NUL-terminated, the caller frees it) or, when
 * out_fd >= 0, written to out_fd as it arrives (12.4: an export streamed to
 * its file). 0, or -1 with a message printed. */
static int request(const char *real, const char *method, const char *path, const char *body, int *status,
                   char **body_out, int out_fd)
{
    char token[128], sock[PATH_MAX + 32];
    struct sockaddr_un a;
    *status = 0;
    if (body_out)
        *body_out = NULL;
    if (read_token(real, token, sizeof token) != 0) {
        fprintf(stderr, "gazpacho: no socket token for this folder: is the program running and unlocked?\n");
        return -1;
    }
    snprintf(sock, sizeof sock, "%s/interface.sock", real);
    if (strlen(sock) >= sizeof a.sun_path) {
        OPENSSL_cleanse(token, sizeof token);
        fprintf(stderr, "gazpacho: the data folder's path is too long for the local socket\n");
        return -1;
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
        return -1;
    }
    size_t blen = body ? strlen(body) : 0;
    char *req = malloc(1024 + blen);
    if (!req) {
        close(fd);
        OPENSSL_cleanse(token, sizeof token);
        return -1;
    }
    int rl = snprintf(req, 1024 + blen,
                      "%s /api/v1%s HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer %s\r\n"
                      "Connection: close\r\n%s%zu\r\n\r\n%s",
                      method, path, token, body ? "Content-Type: application/json\r\nContent-Length: "
                                                : "Content-Length: ",
                      blen, body ? body : "");
    OPENSSL_cleanse(token, sizeof token);
    int ok = rl > 0 && rl < (int)(1024 + blen);
    for (size_t off = 0; ok && off < (size_t)rl;) {
        ssize_t w = write(fd, req + off, (size_t)rl - off);
        if (w <= 0)
            ok = 0;
        else
            off += (size_t)w;
    }
    OPENSSL_cleanse(req, 1024 + blen);
    free(req);
    /* the head first (up to 16 KiB), then the body: into memory, or to out_fd */
    size_t cap = 1 << 16, len = 0, head = 0;
    char *resp = malloc(cap + 1);
    int failed = !ok || !resp;
    while (!failed) {
        if (len == cap) {
            if (head && out_fd >= 0) { /* streaming: the buffer holds the head only */
                len = head;
            } else {
                char *more = cap < (64u << 20) ? realloc(resp, cap * 2 + 1) : NULL;
                if (!more) {
                    failed = 1;
                    break;
                }
                resp = more;
                cap *= 2;
            }
        }
        ssize_t r = read(fd, resp + len, cap - len);
        if (r < 0)
            failed = 1;
        if (r <= 0)
            break;
        size_t from = len;
        len += (size_t)r;
        if (!head) {
            resp[len] = 0;
            char *e = strstr(resp, "\r\n\r\n");
            if (e) {
                head = (size_t)(e - resp) + 4;
                from = head;
                char *te = strstr(resp, "\r\nTransfer-Encoding:");
                if (te && te < e) /* this server sends a length; anything else is refused */
                    failed = 1;
            } else if (len > 16384) {
                failed = 1;
            }
        }
        if (!failed && head && out_fd >= 0 && from < len) {
            for (size_t off = from; off < len;) {
                ssize_t w = write(out_fd, resp + off, len - off);
                if (w <= 0) {
                    failed = 1;
                    break;
                }
                off += (size_t)w;
            }
            len = head;
        }
    }
    close(fd);
    if (failed || !head || head < 12) {
        free(resp);
        fprintf(stderr, "gazpacho: no answer from the program\n");
        return -1;
    }
    resp[len] = 0;
    *status = atoi(resp + 9);
    if (body_out) {
        size_t n = len - head;
        memmove(resp, resp + head, n + 1);
        *body_out = resp;
    } else {
        free(resp);
    }
    return 0;
}

/* One request; prints the answer's body; 0 for a 2xx answer. */
static int call(const char *real, const char *method, const char *path, const char *body)
{
    int status;
    char *b;
    if (request(real, method, path, body, &status, &b, -1) != 0)
        return GZP_EXIT_FAILED;
    printf("%s\n", b);
    fflush(stdout);
    free(b);
    return status >= 200 && status < 300 ? 0 : GZP_EXIT_FAILED;
}

/* A value passed on to the server, which checks it: plain characters only. */
static int plain(const char *v)
{
    if (!*v)
        return 0;
    for (const char *c = v; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_'))
            return 0;
    return 1;
}

static int digits(const char *v)
{
    if (!*v || strlen(v) > 19)
        return 0;
    for (const char *c = v; *c; c++)
        if (*c < '0' || *c > '9')
            return 0;
    return 1;
}

/* The filters of 3.3, read from argv at *i (one option and its value); 1 if it
 * was one, 0 if not, -1 if its value is refused. */
typedef struct {
    const char *v[7]; /* type, component, factory, lobby, channel, from, to */
} filters_t;
static const char *const FILTER_OPT[7] = {"--type", "--component", "--factory", "--lobby", "--channel", "--from", "--to"};
static const char *const FILTER_KEY[7] = {"type", "component", "factory", "lobby", "channel", "from", "to"};

static int filter_arg(filters_t *f, int argc, char **argv, int *i)
{
    for (int k = 0; k < 7; k++)
        if (!strcmp(argv[*i], FILTER_OPT[k])) {
            if (*i + 1 >= argc || f->v[k])
                return -1;
            const char *v = argv[*i + 1];
            if (k >= 5 ? !digits(v) : !plain(v))
                return -1;
            f->v[k] = v;
            *i += 2;
            return 1;
        }
    return 0;
}

/* `show --follow`: the newest entries every second, each printed once, oldest
 * first, as canonical JSON lines, until the program stops answering. */
static volatile sig_atomic_t follow_stop;
static void on_int(int sig)
{
    (void)sig;
    follow_stop = 1;
}

static int follow(const char *real, const char *q)
{
    char last_run[40] = "";
    int64_t last_seq = -1;
    signal(SIGINT, on_int);
    signal(SIGTERM, on_int);
    while (!follow_stop) {
        int status;
        char *b;
        if (request(real, "GET", q, NULL, &status, &b, -1) != 0)
            return GZP_EXIT_FAILED;
        if (status != 200) {
            printf("%s\n", b);
            free(b);
            return GZP_EXIT_FAILED;
        }
        gz_json_doc doc;
        memset(&doc, 0, sizeof doc);
        int pr = gz_json_parse((const uint8_t *)b, strlen(b), &doc);
        free(b);
        const gz_json *es = pr == 0 ? gz_json_get(doc.root, "entries") : NULL;
        if (!es || es->type != GZ_JSON_ARR) {
            gz_json_free(&doc);
            fprintf(stderr, "gazpacho: an answer that is not a list of entries\n");
            return GZP_EXIT_FAILED;
        }
        /* newest first: the new ones are those before the last one printed */
        const gz_json *fresh[200];
        size_t n = 0;
        int found = last_seq < 0;
        for (const gz_json *e = es->child; e && n < 200; e = e->next) {
            const gz_json *run = gz_json_get(e, "run"), *seq = gz_json_get(e, "seq");
            if (!run || run->type != GZ_JSON_STR || !seq || seq->type != GZ_JSON_INT)
                continue;
            if (last_seq >= 0 && seq->i == last_seq && !strcmp(run->s, last_run)) {
                found = 1;
                break;
            }
            fresh[n++] = e;
        }
        if (!found)
            fprintf(stderr, "gazpacho: more entries came than one read holds; some are not shown\n");
        for (size_t k = n; k-- > 0;) {
            gz_jw w;
            gz_jw_init(&w);
            gz_json_jcs(fresh[k], 0, &w);
            if (!w.err)
                printf("%.*s\n", (int)w.len, w.buf);
            gz_jw_free(&w);
        }
        if (n) {
            const gz_json *run = gz_json_get(fresh[0], "run");
            snprintf(last_run, sizeof last_run, "%s", run->s);
            last_seq = gz_json_get(fresh[0], "seq")->i;
        }
        fflush(stdout);
        gz_json_free(&doc);
        for (int t = 0; t < 10 && !follow_stop; t++)
            usleep(100000);
    }
    return 0;
}

/* `export`: the new file made first (never over an existing one, so that a
 * refused path keeps no export waiting), then the export made (POST) and its
 * file taken once into it; the file removed again if either fails. */
static int export_cmd(const char *real, const char *level, const filters_t *f, const char *out)
{
    char body[512], fl[384] = "";
    size_t at = 0;
    for (int k = 1; k < 5; k++)
        if (f->v[k])
            at += (size_t)snprintf(fl + at, sizeof fl - at, "%s\"%s\":\"%s\"", at ? "," : "", FILTER_KEY[k], f->v[k]);
    if (f->v[0]) {
        fprintf(stderr, "gazpacho: an export takes no --type\n");
        return GZP_EXIT_USAGE;
    }
    int full = !strcmp(level, "full");
    int n = snprintf(body, sizeof body, "{\"level\":\"%s\"%s%s%s%s%s%s%s%s%s}", full ? "full" : "redacted",
                     full ? ",\"confirm_level\":\"full\"" : "", f->v[5] ? ",\"from\":" : "", f->v[5] ? f->v[5] : "",
                     f->v[6] ? ",\"to\":" : "", f->v[6] ? f->v[6] : "", at ? ",\"filters\":{" : "", at ? fl : "",
                     at ? "}" : "", "");
    if (n <= 0 || (size_t)n >= sizeof body)
        return GZP_EXIT_USAGE;
    int fd = open(out, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        fprintf(stderr, "gazpacho: cannot create %s (it must not exist yet): %s\n", out, strerror(errno));
        return GZP_EXIT_FAILED;
    }
    int status;
    char *b;
    if (request(real, "POST", "/diagnostics/exports", body, &status, &b, -1) != 0) {
        close(fd);
        unlink(out);
        return GZP_EXIT_FAILED;
    }
    const char *idp = strstr(b, "\"export_id\":\"");
    char id[40] = "";
    if (status == 202 && idp) {
        idp += 13;
        size_t k = 0;
        while (k + 1 < sizeof id && ((idp[k] >= 'a' && idp[k] <= 'z') || (idp[k] >= '0' && idp[k] <= '9') || idp[k] == '_'))
            id[k] = idp[k], k++;
        id[k] = 0;
    }
    if (!id[0]) {
        printf("%s\n", b);
        free(b);
        close(fd);
        unlink(out);
        return GZP_EXIT_FAILED;
    }
    free(b);
    char path[96];
    snprintf(path, sizeof path, "/diagnostics/exports/%s/file", id);
    int rc = request(real, "GET", path, NULL, &status, NULL, fd);
    int bad = rc != 0 || status != 200;
    if (close(fd) != 0)
        bad = 1;
    if (bad) {
        unlink(out);
        fprintf(stderr, "gazpacho: the export could not be taken (%d)\n", status);
        return GZP_EXIT_FAILED;
    }
    printf("{\"export_id\":\"%s\",\"level\":\"%s\",\"out\":\"saved\"}\n", id, full ? "full" : "redacted");
    return 0;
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
        filters_t f;
        memset(&f, 0, sizeof f);
        const char *level = NULL, *limit = NULL;
        int follow_on = 0;
        while (i < argc) {
            int fr = filter_arg(&f, argc, argv, &i);
            if (fr < 0)
                return usage();
            if (fr)
                continue;
            if (!strcmp(argv[i], "--follow")) {
                follow_on = 1;
                i++;
            } else if (!strcmp(argv[i], "--level") && i + 1 < argc && !level && plain(argv[i + 1])) {
                level = argv[i + 1];
                i += 2;
            } else if (!strcmp(argv[i], "--limit") && i + 1 < argc && !limit && digits(argv[i + 1])) {
                limit = argv[i + 1];
                i += 2;
            } else {
                return usage();
            }
        }
        char q[512] = "/diagnostics/entries";
        size_t at = strlen(q);
        int first = 1;
#define QADD(k, v) at += (size_t)snprintf(q + at, sizeof q - at, "%s%s=%s", first ? "?" : "&", k, v), first = 0
        if (level) QADD("level", level);
        if (limit) QADD("limit", limit);
        else if (follow_on) QADD("limit", "200");
        for (int k = 0; k < 7; k++)
            if (f.v[k]) QADD(FILTER_KEY[k], f.v[k]);
#undef QADD
        if (at >= sizeof q)
            return usage();
        return follow_on ? follow(real, q) : call(real, "GET", q, NULL);
    }
    if (!strcmp(cmd, "chain") && i < argc && digits(argv[i])) {
        char q[256];
        size_t at = (size_t)snprintf(q, sizeof q, "/diagnostics/chains/%s", argv[i++]);
        int first = 1;
        const char *run = NULL, *level = NULL;
        while (i + 1 < argc) {
            if (!strcmp(argv[i], "--run") && !run && plain(argv[i + 1]))
                run = argv[i + 1];
            else if (!strcmp(argv[i], "--level") && !level && plain(argv[i + 1]))
                level = argv[i + 1];
            else
                return usage();
            i += 2;
        }
        if (i != argc)
            return usage();
        if (run) at += (size_t)snprintf(q + at, sizeof q - at, "%srun=%s", first ? "?" : "&", run), first = 0;
        if (level) at += (size_t)snprintf(q + at, sizeof q - at, "%slevel=%s", first ? "?" : "&", level), first = 0;
        if (at >= sizeof q)
            return usage();
        return call(real, "GET", q, NULL);
    }
    if (!strcmp(cmd, "export")) {
        filters_t f;
        memset(&f, 0, sizeof f);
        const char *level = NULL, *out = NULL;
        while (i < argc) {
            int fr = filter_arg(&f, argc, argv, &i);
            if (fr < 0)
                return usage();
            if (fr)
                continue;
            if (!strcmp(argv[i], "--level") && i + 1 < argc && !level &&
                (!strcmp(argv[i + 1], "redacted") || !strcmp(argv[i + 1], "full"))) {
                level = argv[i + 1];
                i += 2;
            } else if (!strcmp(argv[i], "--out") && i + 1 < argc && !out && argv[i + 1][0]) {
                out = argv[i + 1];
                i += 2;
            } else {
                return usage();
            }
        }
        if (!level || !out)
            return usage();
        return export_cmd(real, level, &f, out);
    }
    return usage();
}
