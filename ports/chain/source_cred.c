/* The own node's credential files and where they may be sent (chain_source.h, gz_source_check_credentials): fix
 * round 1 of the chain sources wiring, H2. Nothing read here is ever written anywhere: not in a reason, not in a
 * log line. */
#define _XOPEN_SOURCE 700 /* realpath (XSI), with POSIX.1-2008 */
#include "gazpacho/chain_source.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* Read at most this much: a cookie is "__cookie__:" and 64 hex digits; a password file one line. */
#define CRED_READ_MAX (GZ_SOURCE_PASSWORD_MAX + 2)

static gz_chain_result refuse(char *why, size_t cap, const char *what, const char *rule) {
  if (why && cap) snprintf(why, cap, "the %s is refused: %s", what, rule);
  return GZ_CHAIN_INVALID_ARG;
}

static void wipe(volatile char *p, size_t n) {
  while (n--) *p++ = 0;
}

/* `real` lies in one of the folders, each with every link followed: the folder itself is not enough. */
static bool under_a_root(const char *real, const char *const *roots, size_t n_roots) {
  for (size_t i = 0; i < n_roots; i++) {
    char r[PATH_MAX];
    size_t n;
    if (!roots[i] || roots[i][0] != '/' || !realpath(roots[i], r)) continue;
    n = strlen(r);
    if (n == 1) continue; /* "/" is never a folder for credentials */
    if (strncmp(real, r, n) == 0 && real[n] == '/' && real[n + 1] != 0) return true;
  }
  return false;
}

static bool is_cookie(const char *b, size_t n) {
  static const char head[] = "__cookie__:";
  if (n != sizeof head - 1 + 64 || memcmp(b, head, sizeof head - 1) != 0) return false;
  for (size_t i = sizeof head - 1; i < n; i++)
    if (!((b[i] >= '0' && b[i] <= '9') || (b[i] >= 'a' && b[i] <= 'f'))) return false;
  return true;
}

static bool is_one_line(const char *b, size_t n) {
  if (n == 0 || n > GZ_SOURCE_PASSWORD_MAX) return false;
  for (size_t i = 0; i < n; i++)
    if (b[i] < ' ' || b[i] > '~') return false;
  return true;
}

static const char FOLDER_RULE[] =
    "it is not in an allowed folder, or cannot be opened (the Bitcoin Core data folder, --bitcoind-datadir or "
    "~/.bitcoin, or the wallet's chain-credentials folder; check the path)";

/* Where the opened descriptor really is: /proc/self/fd/N names the file opened, whatever was swapped at its path
 * since. False where /proc is not there (the path's own check, made before the open, then stands alone). */
static bool fd_real_path(int fd, char out[PATH_MAX]) {
  char link[64];
  ssize_t n;
  snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
  n = readlink(link, out, PATH_MAX - 1);
  if (n <= 0 || n >= PATH_MAX - 1) return false;
  out[n] = 0;
  return out[0] == '/';
}

gz_chain_result gz_source_read_credential(const char *path, bool cookie, const char *const *roots, size_t n_roots,
                                          char *out, size_t cap, size_t *len, char *why, size_t why_cap) {
  const char *what = cookie ? "cookie file" : "password file";
  char real[PATH_MAX], buf[CRED_READ_MAX + 1];
  struct stat st;
  ssize_t got;
  size_t n;
  bool ok;
  int fd;
  if (why && why_cap) why[0] = 0;
  if (len) *len = 0;
  if (!out || cap == 0 || !len) return GZ_CHAIN_INVALID_ARG;
  out[0] = 0;
  if (!path || path[0] != '/') return refuse(why, why_cap, what, "it must be an absolute path");
  /* the folder rule first, on the path with every link followed: nothing outside the folders is ever opened, and
   * every path outside them gets the same answer (no oracle on other files) */
  if (!realpath(path, real) || !under_a_root(real, roots, n_roots)) return refuse(why, why_cap, what, FOLDER_RULE);
  /* the last name may not be a link at all; never a terminal, never inherited by a child */
  fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
  if (fd < 0)
    return refuse(why, why_cap, what,
                  errno == ELOOP ? "it is a link: name the file itself" : "it cannot be opened (check the path)");
  /* every other rule on the descriptor itself: what is read is what was checked */
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    return refuse(why, why_cap, what, "it is not a regular file");
  }
  if (st.st_uid != geteuid()) {
    close(fd);
    return refuse(why, why_cap, what, "it does not belong to the user the program runs as");
  }
  if (st.st_mode & 077) {
    close(fd);
    return refuse(why, why_cap, what, "others can read it: it must be closed to them (chmod 600)");
  }
  if (st.st_size <= 0 || st.st_size > CRED_READ_MAX) {
    close(fd);
    return refuse(why, why_cap, what, cookie ? "it is not the size of a Bitcoin Core cookie" : "it is not one line");
  }
  /* the folder rule again, on the file opened (a folder on the path swapped between the check and the open) */
  if (fd_real_path(fd, real) && !under_a_root(real, roots, n_roots)) {
    close(fd);
    return refuse(why, why_cap, what, FOLDER_RULE);
  }
  got = read(fd, buf, CRED_READ_MAX);
  close(fd);
  if (got <= 0) {
    wipe(buf, sizeof buf);
    return refuse(why, why_cap, what, "it cannot be read");
  }
  n = (size_t)got;
  if (n > 0 && buf[n - 1] == '\n') n--; /* one line end, no more */
  if (n > 0 && buf[n - 1] == '\r') n--;
  ok = cookie ? is_cookie(buf, n) : is_one_line(buf, n);
  if (!ok) {
    wipe(buf, sizeof buf);
    return refuse(why, why_cap, what,
                  cookie ? "it is not a Bitcoin Core cookie (__cookie__: and 64 hex digits)"
                         : "it is not one line of printable characters");
  }
  if (n + 1 > cap) {
    wipe(buf, sizeof buf);
    return refuse(why, why_cap, what, "it is longer than the program can hold");
  }
  memcpy(out, buf, n);
  out[n] = 0;
  *len = n;
  wipe(buf, sizeof buf);
  return GZ_CHAIN_OK;
}

/* One credential file checked by reading it under every rule; nothing read is kept. */
static gz_chain_result check_file(const char *path, bool cookie, const char *const *roots, size_t n_roots, char *why,
                                  size_t cap) {
  char tmp[CRED_READ_MAX + 1];
  size_t n = 0;
  gz_chain_result r = gz_source_read_credential(path, cookie, roots, n_roots, tmp, sizeof tmp, &n, why, cap);
  wipe(tmp, sizeof tmp);
  return r;
}

gz_chain_result gz_source_check_credentials(const gz_source_spec *s, const char *const *roots, size_t n_roots,
                                            char *why, size_t cap) {
  if (why && cap) why[0] = 0;
  if (!s) return GZ_CHAIN_INVALID_ARG;
  if (s->kind != GZ_SOURCE_OWN_NODE) return GZ_CHAIN_OK;
  /* where the credentials go: this machine, or another one only over TLS and only when allowed */
  if (!s->unix_path[0] && !gz_host_is_loopback(s->host)) {
    if (!s->allow_remote) return refuse(why, cap, "node on another machine", "it needs remote=yes");
    if (!s->tls)
      return refuse(why, cap, "node on another machine",
                    "its credentials would go over plain HTTP: tls=on is needed for a node on another machine");
  }
  if (s->cookie_path[0]) return check_file(s->cookie_path, true, roots, n_roots, why, cap);
  return check_file(s->password_file, false, roots, n_roots, why, cap);
}
