/* SPDX-License-Identifier: MIT */
/* The `gazpacho diag` command line (spec/diagnostics.md 3.3): one call of
 * local-api.md 20.5 on the running program's local socket, with the socket
 * token (storage 12.2). Nothing reads the trace files directly.
 *
 * `full` and `erase` ask for the passphrase (3.3): from --passphrase-fd N,
 * or typed on the terminal with echo off; never from the command line or
 * the environment. On the socket the server takes it as kind A (local-api
 * 4.8): a full export and erase carry it; `show` and `chain` at level full
 * are a full export taken into memory and filtered here (a read on the
 * socket carries no passphrase). */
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
#include <termios.h>
#include <unistd.h>

#include <openssl/crypto.h>
#include <openssl/sha.h>

#include "gazpacho/api_json.h"
#include "gzp.h"

static int usage(void)
{
    fprintf(stderr,
            "usage: gazpacho diag --data-dir DIR [--passphrase-fd N] COMMAND\n"
            "       gazpacho diag --data-dir DIR status\n"
            "       gazpacho diag --data-dir DIR on 1h|24h|restart\n"
            "       gazpacho diag --data-dir DIR off\n"
            "       gazpacho diag --data-dir DIR show [--level full] [FILTERS] [--limit N] [--follow (not full)]\n"
            "       gazpacho diag --data-dir DIR chain CORR [--run RUN] [--level full]\n"
            "       gazpacho diag --data-dir DIR export --level redacted|full [FILTERS] --out FILE\n"
            "       gazpacho diag --data-dir DIR erase\n"
            "FILTERS: --type T --component C --factory F --lobby L --channel N --from SECONDS --to SECONDS\n"
            "full and erase ask for the passphrase: on the terminal, or read from descriptor N\n");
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
static int request_n(const char *real, const char *method, const char *path, const char *body, int *status,
                     char **body_out, size_t *body_len, int out_fd)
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
        if (body_len)
            *body_len = n;
    } else {
        free(resp);
    }
    return 0;
}

static int request(const char *real, const char *method, const char *path, const char *body, int *status,
                   char **body_out, int out_fd)
{
    return request_n(real, method, path, body, status, body_out, NULL, out_fd);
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

/* ---- the passphrase (3.3) ------------------------------------------------------ */
#define PASS_MAX 1024
static int pass_fd = -1; /* --passphrase-fd */

/* The passphrase, from pass_fd (everything up to its end, one final newline
 * dropped) or typed on the controlling terminal with echo off. 0, or -1 with
 * a message. *n excludes the NUL. */
static int read_passphrase(char out[PASS_MAX + 1], size_t *n)
{
    size_t len = 0;
    *n = 0;
    if (pass_fd >= 0) {
        for (;;) {
            if (len == PASS_MAX) {
                char extra;
                if (read(pass_fd, &extra, 1) > 0) {
                    OPENSSL_cleanse(out, PASS_MAX + 1);
                    fprintf(stderr, "gazpacho: the passphrase is longer than %d bytes\n", PASS_MAX);
                    return -1;
                }
                break;
            }
            ssize_t r = read(pass_fd, out + len, PASS_MAX - len);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0)
                break;
            len += (size_t)r;
        }
        close(pass_fd);
        pass_fd = -1;
    } else {
        int tty = open("/dev/tty", O_RDWR | O_CLOEXEC | O_NOCTTY);
        struct termios old, quiet;
        if (tty < 0 || tcgetattr(tty, &old) != 0) {
            if (tty >= 0)
                close(tty);
            fprintf(stderr, "gazpacho: this needs the passphrase: run it on a terminal, or give --passphrase-fd N\n");
            return -1;
        }
        quiet = old;
        quiet.c_lflag &= ~(tcflag_t)(ECHO | ECHONL);
        quiet.c_lflag |= ICANON;
        if (write(tty, "Passphrase: ", 12) != 12 || tcsetattr(tty, TCSAFLUSH, &quiet) != 0) {
            close(tty);
            return -1;
        }
        for (;;) {
            char ch;
            ssize_t r = read(tty, &ch, 1);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0 || ch == '\n')
                break;
            if (len < PASS_MAX)
                out[len++] = ch;
        }
        tcsetattr(tty, TCSAFLUSH, &old);
        if (write(tty, "\n", 1) != 1) {
            /* only the line end after the hidden input */
        }
        close(tty);
    }
    if (len && out[len - 1] == '\n')
        len--;
    if (len && out[len - 1] == '\r')
        len--;
    out[len] = 0;
    if (!len) {
        OPENSSL_cleanse(out, PASS_MAX + 1);
        fprintf(stderr, "gazpacho: no passphrase given\n");
        return -1;
    }
    *n = len;
    return 0;
}

/* `,"passphrase":"..."` with JSON escapes, the passphrase read now, into out
 * (wiped by the caller). 0, or -1 with a message. */
static int passphrase_member(char *out, size_t cap)
{
    char pw[PASS_MAX + 1];
    size_t n, at;
    if (read_passphrase(pw, &n) != 0)
        return -1;
    at = (size_t)snprintf(out, cap, ",\"passphrase\":\"");
    for (size_t k = 0; k < n && at + 8 < cap; k++) {
        unsigned char ch = (unsigned char)pw[k];
        if (ch == '"' || ch == '\\') {
            out[at++] = '\\';
            out[at++] = (char)ch;
        } else if (ch < 0x20) {
            at += (size_t)snprintf(out + at, cap - at, "\\u%04x", ch);
        } else {
            out[at++] = (char)ch;
        }
    }
    OPENSSL_cleanse(pw, sizeof pw);
    if (at + 3 >= cap) {
        OPENSSL_cleanse(out, cap);
        return -1;
    }
    out[at++] = '"';
    out[at] = 0;
    return 0;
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

/* POST an export (12): the filters but the type, the passphrase for full.
 * The id into id[40]: 0; EXPORT_EMPTY, nothing printed, when no entry
 * matches (if quiet_empty); or GZP_EXIT_* with the answer printed. */
#define EXPORT_EMPTY (-2)
static int make_export(const char *real, int full, const filters_t *f, char id[40], int quiet_empty)
{
    char fl[384] = "", *body;
    size_t at = 0, cap = 1024 + 6 * PASS_MAX;
    int status, rc = GZP_EXIT_FAILED;
    char *b;
    id[0] = 0;
    for (int k = 1; k < 5; k++)
        if (f->v[k])
            at += (size_t)snprintf(fl + at, sizeof fl - at, "%s\"%s\":\"%s\"", at ? "," : "", FILTER_KEY[k], f->v[k]);
    body = malloc(cap);
    if (!body)
        return GZP_EXIT_FAILED;
    int n = snprintf(body, cap, "{\"level\":\"%s\"%s%s%s%s%s%s%s%s", full ? "full" : "redacted",
                     full ? ",\"confirm_level\":\"full\"" : "", f->v[5] ? ",\"from\":" : "", f->v[5] ? f->v[5] : "",
                     f->v[6] ? ",\"to\":" : "", f->v[6] ? f->v[6] : "", at ? ",\"filters\":{" : "", at ? fl : "",
                     at ? "}" : "");
    if (n <= 0 || (size_t)n >= cap / 2 || (full && passphrase_member(body + n, cap - (size_t)n - 2) != 0)) {
        OPENSSL_cleanse(body, cap);
        free(body);
        return n <= 0 || (size_t)n >= cap / 2 ? GZP_EXIT_USAGE : GZP_EXIT_FAILED;
    }
    strcat(body, "}");
    int rq = request(real, "POST", "/diagnostics/exports", body, &status, &b, -1);
    OPENSSL_cleanse(body, cap);
    free(body);
    if (rq != 0)
        return GZP_EXIT_FAILED;
    const char *idp = strstr(b, "\"export_id\":\"");
    if (status == 202 && idp) {
        idp += 13;
        size_t k = 0;
        while (k + 1 < 40 && ((idp[k] >= 'a' && idp[k] <= 'z') || (idp[k] >= '0' && idp[k] <= '9') || idp[k] == '_'))
            id[k] = idp[k], k++;
        id[k] = 0;
    }
    if (id[0])
        rc = 0;
    else if (quiet_empty && status == 409 && strstr(b, "\"diagnostics_empty\""))
        rc = EXPORT_EMPTY;
    else
        printf("%s\n", b);
    free(b);
    return rc;
}

/* `export`: the new file made first (never over an existing one, so that a
 * refused path keeps no export waiting), then the export made (POST) and its
 * file taken once into it; the file removed again if either fails. */
static int export_cmd(const char *real, const char *level, const filters_t *f, const char *out)
{
    if (f->v[0]) {
        fprintf(stderr, "gazpacho: an export takes no --type\n");
        return GZP_EXIT_USAGE;
    }
    int full = !strcmp(level, "full");
    int fd = open(out, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        fprintf(stderr, "gazpacho: cannot create %s (it must not exist yet): %s\n", out, strerror(errno));
        return GZP_EXIT_FAILED;
    }
    int status;
    char id[40];
    int mk = make_export(real, full, f, id, 0);
    if (mk != 0) {
        close(fd);
        unlink(out);
        return mk;
    }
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

/* The export file's text: gzip of stored deflate blocks only, as the program
 * writes them (diag_export.c), its CRC and size checked. NULL if not. */
static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static char *gunzip_stored(const uint8_t *in, size_t n, size_t *out_n)
{
    if (n < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8 || in[3] != 0)
        return NULL;
    char *out = malloc(n + 1);
    size_t at = 10, o = 0;
    int last = 0;
    while (out && !last) {
        if (at + 5 > n - 8 || (in[at] & 0x06) != 0) /* stored blocks only */
            goto bad;
        last = in[at] & 1;
        size_t len = (size_t)in[at + 1] | (size_t)in[at + 2] << 8;
        size_t nlen = (size_t)in[at + 3] | (size_t)in[at + 4] << 8;
        if ((len ^ 0xffffu) != nlen || at + 5 + len > n - 8)
            goto bad;
        memcpy(out + o, in + at + 5, len);
        o += len;
        at += 5 + len;
    }
    if (!out || at != n - 8)
        goto bad;
    uint32_t crc = (uint32_t)in[at] | (uint32_t)in[at + 1] << 8 | (uint32_t)in[at + 2] << 16 | (uint32_t)in[at + 3] << 24;
    uint32_t isz = (uint32_t)in[at + 4] | (uint32_t)in[at + 5] << 8 | (uint32_t)in[at + 6] << 16 |
                   (uint32_t)in[at + 7] << 24;
    if (crc != crc32_of((const uint8_t *)out, o) || isz != (uint32_t)o)
        goto bad;
    out[o] = 0;
    *out_n = o;
    return out;
bad:
    if (out)
        OPENSSL_cleanse(out, n + 1);
    free(out);
    return NULL;
}

/* `show --level full` and `chain --level full` on the socket: a full export
 * (the passphrase asked), taken into memory only, then the entries chosen
 * here as the server would: by type and limit, newest first (show); or by
 * corr, in seq order, the newest run with it unless --run names one
 * (chain). Printed in the reading's answer shape. */
static int full_read(const char *real, const filters_t *f, size_t limit, const char *corr, const char *run)
{
    char id[40], path[96];
    int status, mk = make_export(real, 1, f, id, 1);
    if (mk == EXPORT_EMPTY && !corr) { /* nothing matches: an empty list, as a redacted show answers */
        printf("{\"level\":\"full\",\"entries\":[]}\n");
        return 0;
    }
    if (mk == EXPORT_EMPTY) {
        printf("{\"code\":\"not_found\"}\n");
        return GZP_EXIT_FAILED;
    }
    if (mk != 0)
        return mk;
    snprintf(path, sizeof path, "/diagnostics/exports/%s/file", id);
    char *raw = NULL;
    size_t rawn = 0, tn = 0;
    if (request_n(real, "GET", path, NULL, &status, &raw, &rawn, -1) != 0)
        return GZP_EXIT_FAILED;
    char *text = status == 200 ? gunzip_stored((const uint8_t *)raw, rawn, &tn) : NULL;
    OPENSSL_cleanse(raw, rawn);
    free(raw);
    if (!text) {
        fprintf(stderr, "gazpacho: the full export could not be read (%d)\n", status);
        return GZP_EXIT_FAILED;
    }
    /* the lines: the manifest, then the entries oldest first */
    size_t cap = 64, k = 0;
    char **pick = malloc(cap * sizeof *pick);
    char want_run[40] = "";
    int ok = pick != NULL, first = 1;
    for (char *line = text, *nl; ok && line && *line; line = nl ? nl + 1 : NULL) {
        nl = strchr(line, '\n');
        if (nl)
            *nl = 0;
        if (first) { /* the manifest */
            first = 0;
            continue;
        }
        gz_json_doc doc;
        memset(&doc, 0, sizeof doc);
        if (gz_json_parse((const uint8_t *)line, strlen(line), &doc) != 0) {
            ok = 0;
            break;
        }
        const gz_json *ty = gz_json_get(doc.root, "type"), *co = gz_json_get(doc.root, "corr"),
                      *ru = gz_json_get(doc.root, "run");
        int keep = 1;
        if (f->v[0])
            keep = ty && ty->type == GZ_JSON_STR && !strcmp(ty->s, f->v[0]);
        if (corr) {
            keep = co && co->type == GZ_JSON_INT && co->i >= 0 && (unsigned long long)co->i == strtoull(corr, NULL, 10) &&
                   ru && ru->type == GZ_JSON_STR;
            if (keep && run)
                keep = !strcmp(ru->s, run);
            else if (keep && strcmp(ru->s, want_run)) { /* a newer run with the same corr replaces the older one */
                snprintf(want_run, sizeof want_run, "%s", ru->s);
                k = 0;
            }
        }
        gz_json_free(&doc);
        if (!keep)
            continue;
        if (k == cap) {
            char **more = realloc(pick, cap * 2 * sizeof *pick);
            if (!more) {
                ok = 0;
                break;
            }
            pick = more;
            cap *= 2;
        }
        pick[k++] = line;
    }
    if (ok) {
        if (corr) {
            printf("{\"run\":\"%s\",\"corr\":%llu,\"level\":\"full\",\"entries\":[", run ? run : want_run,
                   strtoull(corr, NULL, 10));
            for (size_t j = 0; j < k; j++)
                printf("%s%s", j ? "," : "", pick[j]);
        } else {
            printf("{\"level\":\"full\",\"entries\":[");
            for (size_t j = 0; j < k && j < limit; j++)
                printf("%s%s", j ? "," : "", pick[k - 1 - j]);
        }
        printf("]}\n");
        fflush(stdout);
    } else {
        fprintf(stderr, "gazpacho: the full export holds a line that is not an entry\n");
    }
    int rc = ok && (!corr || k) ? 0 : GZP_EXIT_FAILED;
    OPENSSL_cleanse(text, tn);
    free(text);
    free(pick);
    return rc;
}

int gzp_diag_cli(int argc, char **argv)
{
    const char *dir = NULL;
    int i = 2;
    if (i + 1 < argc && !strcmp(argv[i], "--data-dir")) {
        dir = argv[i + 1];
        i += 2;
    }
    if (i + 1 < argc && !strcmp(argv[i], "--passphrase-fd")) {
        if (!digits(argv[i + 1]) || strlen(argv[i + 1]) > 6 || atoi(argv[i + 1]) < 3)
            return usage();
        pass_fd = atoi(argv[i + 1]);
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
    if (!strcmp(cmd, "erase") && i == argc) {
        size_t cap = 128 + 6 * PASS_MAX;
        char *body = malloc(cap);
        int n = body ? snprintf(body, cap, "{\"confirm\":\"erase_diagnostics\"") : -1;
        if (n <= 0 || passphrase_member(body + n, cap - (size_t)n - 2) != 0) {
            free(body);
            return GZP_EXIT_FAILED;
        }
        strcat(body, "}");
        int rc = call(real, "POST", "/diagnostics/erase", body);
        OPENSSL_cleanse(body, cap);
        free(body);
        return rc;
    }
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
        if (level && !strcmp(level, "full")) {
            if (follow_on) {
                fprintf(stderr, "gazpacho: --follow reads redacted entries only (full needs the passphrase each time)\n");
                return GZP_EXIT_USAGE;
            }
            return full_read(real, &f, limit ? (size_t)strtoull(limit, NULL, 10) : 50, NULL, NULL);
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
        const char *corr = argv[i];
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
        if (level && !strcmp(level, "full")) {
            filters_t none;
            memset(&none, 0, sizeof none);
            return full_read(real, &none, 0, corr, run);
        }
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
