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

/* One credential file: every rule of chain_source.h, in that order. `cookie` chooses the format. */
static gz_chain_result check_file(const char *path, bool cookie, const char *const *roots, size_t n_roots, char *why,
                                  size_t cap) {
  const char *what = cookie ? "cookie file" : "password file";
  char real[PATH_MAX], buf[CRED_READ_MAX + 1];
  struct stat st;
  ssize_t got;
  size_t n;
  bool ok;
  int fd;
  if (!path || path[0] != '/') return refuse(why, cap, what, "it must be an absolute path");
  /* the last name may not be a link at all; the folders above it are followed, then checked below */
  fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
  if (fd < 0)
    return refuse(why, cap, what,
                  errno == ELOOP ? "it is a link: name the file itself" : "it cannot be opened (check the path)");
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    return refuse(why, cap, what, "it is not a regular file");
  }
  if (st.st_uid != geteuid()) {
    close(fd);
    return refuse(why, cap, what, "it does not belong to the user the program runs as");
  }
  if (st.st_mode & 077) {
    close(fd);
    return refuse(why, cap, what, "others can read it: it must be closed to them (chmod 600)");
  }
  if (st.st_size <= 0 || st.st_size > CRED_READ_MAX) {
    close(fd);
    return refuse(why, cap, what, cookie ? "it is not the size of a Bitcoin Core cookie" : "it is not one line");
  }
  if (!realpath(path, real) || !under_a_root(real, roots, n_roots)) {
    close(fd);
    return refuse(why, cap, what,
                  "it is not in an allowed folder (the Bitcoin Core data folder, --bitcoind-datadir or ~/.bitcoin, "
                  "or the wallet's chain-credentials folder)");
  }
  got = read(fd, buf, CRED_READ_MAX);
  close(fd);
  if (got <= 0) {
    wipe(buf, sizeof buf);
    return refuse(why, cap, what, "it cannot be read");
  }
  n = (size_t)got;
  if (n > 0 && buf[n - 1] == '\n') n--; /* one line end, no more */
  if (n > 0 && buf[n - 1] == '\r') n--;
  ok = cookie ? is_cookie(buf, n) : is_one_line(buf, n);
  wipe(buf, sizeof buf);
  if (!ok)
    return refuse(why, cap, what,
                  cookie ? "it is not a Bitcoin Core cookie (__cookie__: and 64 hex digits)"
                         : "it is not one line of printable characters");
  return GZ_CHAIN_OK;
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
