/* A chain source's settings in text (chain_source.h, D-chainwire-5): each kind parses, prints back to the same
 * settings, and refuses what it must: a password given in the text, a pin without TLS, an own node without its
 * credential's file, an Esplora address that is not https. Where it is (gz_source_address) never names a file. */
#define _POSIX_C_SOURCE 200809L /* mkdtemp, symlink */
#include "test.h"

#include "gazpacho/chain_source.h"

#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static bool parse(gz_source_kind k, const char *text, gz_source_spec *s, char *why) {
  return gz_source_parse(k, text, s, why, 160);
}

/* text -> spec -> text -> spec: the same both times */
static void round_trip(test_state *T, gz_source_kind k, const char *text, const char *want) {
  gz_source_spec a, b;
  char why[160], out[GZ_SOURCE_TEXT_MAX];
  CHECK(parse(k, text, &a, why));
  CHECK(a.kind == k);
  CHECK(gz_source_format(&a, out, sizeof out));
  CHECK(strcmp(out, want) == 0);
  CHECK(parse(k, out, &b, why));
  CHECK(memcmp(&a, &b, sizeof a) == 0);
}

static void test_kinds(test_state *T) {
  gz_source_kind k;
  CHECK(strcmp(gz_source_kind_name(GZ_SOURCE_ESPLORA), "esplora") == 0);
  CHECK(strcmp(gz_source_kind_name(GZ_SOURCE_ELECTRUM), "electrum") == 0);
  CHECK(strcmp(gz_source_kind_name(GZ_SOURCE_OWN_NODE), "own-node") == 0);
  CHECK(strcmp(gz_source_kind_name(GZ_SOURCE_NONE), "none") == 0);
  CHECK(gz_source_kind_from_name("own-node", &k) && k == GZ_SOURCE_OWN_NODE);
  CHECK(gz_source_kind_from_name("electrum", &k) && k == GZ_SOURCE_ELECTRUM);
  CHECK(gz_source_kind_from_name("esplora", &k) && k == GZ_SOURCE_ESPLORA);
  CHECK(!gz_source_kind_from_name("ownnode", &k));
  CHECK(!gz_source_kind_from_name("none", &k));
  CHECK(!gz_source_kind_from_name("", &k));
}

static void test_round_trips(test_state *T) {
  round_trip(T, GZ_SOURCE_ESPLORA, "https://mempool.example/signet/api", "https://mempool.example/signet/api");
  round_trip(T, GZ_SOURCE_ESPLORA, "https://e.example/api,operator=ex", "https://e.example/api,operator=ex");
  round_trip(T, GZ_SOURCE_ELECTRUM, "electrum.example:50002", "electrum.example:50002,tls=on");
  round_trip(T, GZ_SOURCE_ELECTRUM, "localhost:50001,tls=off", "localhost:50001,tls=off");
  round_trip(T, GZ_SOURCE_ELECTRUM,
             "electrum.example:50002,tls=on,pin=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
             "electrum.example:50002,tls=on,pin=00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
  round_trip(T, GZ_SOURCE_OWN_NODE, "localhost:38332,cookie=/n/signet/.cookie",
             "localhost:38332,cookie=/n/signet/.cookie");
  round_trip(T, GZ_SOURCE_OWN_NODE, "unix:/run/node.sock,user=gz,password-file=/etc/gz/rpc",
             "unix:/run/node.sock,user=gz,password-file=/etc/gz/rpc");
  round_trip(T, GZ_SOURCE_OWN_NODE, "node.example:38332,cookie=/c,remote=yes,tls=on,operator=me",
             "node.example:38332,cookie=/c,remote=yes,tls=on,operator=me");
}

static void test_refusals(test_state *T) {
  gz_source_spec s;
  char why[160];
  /* a password never goes in the text: refused, and the refusal does not repeat it */
  CHECK(!parse(GZ_SOURCE_OWN_NODE, "localhost:38332,user=gz,password=hunter2", &s, why));
  CHECK(strstr(why, "password") != NULL); /* Kills cw-s-password. */
  CHECK(strstr(why, "hunter2") == NULL);
  CHECK(!parse(GZ_SOURCE_OWN_NODE, "localhost:38332", &s, why)); /* no credential. Kills cw-s-cookie-or-user. */
  CHECK(!parse(GZ_SOURCE_OWN_NODE, "localhost:38332,cookie=/c,user=a,password-file=/p", &s, why)); /* both */
  CHECK(!parse(GZ_SOURCE_OWN_NODE, "localhost:38332,user=gz", &s, why)); /* user, no file. Kills cw-s-user-needs-file. */
  CHECK(!parse(GZ_SOURCE_OWN_NODE, "localhost:38332,cookie=relative/.cookie", &s, why));
  CHECK(!parse(GZ_SOURCE_OWN_NODE, "localhost:38332,cookie=/c,remote=no", &s, why)); /* Kills cw-s-remote-yes. */
  CHECK(!parse(GZ_SOURCE_ELECTRUM, "electrum.example:50001,tls=off,pin=00112233445566778899aabbccddeeff0011223344"
                                   "5566778899aabbccddeeff", &s, why));                 /* a pin needs TLS */
  CHECK(strstr(why, "tls") != NULL); /* Kills cw-s-pin-tls. */
  CHECK(!parse(GZ_SOURCE_ELECTRUM, "electrum.example:50002,pin=0011", &s, why));         /* short pin */
  CHECK(!parse(GZ_SOURCE_ELECTRUM, "electrum.example:50002,pin=00112233445566778899AABBCCDDEEFF0011223344556677"
                                   "8899aabbccddeeff", &s, why));                       /* upper case */
  CHECK(!parse(GZ_SOURCE_ELECTRUM, "electrum.example", &s, why));                        /* no port */
  CHECK(!parse(GZ_SOURCE_ELECTRUM, "electrum.example:50002,cookie=/c", &s, why));        /* not this kind's */
  /* not http(s) (plain http: the backend allows it to this machine only). Kills cw-s-esplora-scheme. */
  CHECK(!parse(GZ_SOURCE_ESPLORA, "ftp://e.example/api", &s, why));
  /* a space, a quote or a control character in the address: refused, whatever the kind. Kills cw-s-plain. */
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://e.example/a pi", &s, why));
  CHECK(strstr(why, "space") != NULL);
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://e.example/\"api", &s, why));
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://e.example/\tapi", &s, why));
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://e.example/api,operator=Big Co", &s, why));
  CHECK(!parse(GZ_SOURCE_ESPLORA, "", &s, why));
  CHECK(!parse(GZ_SOURCE_NONE, "https://e.example/api", &s, why));
  CHECK(!parse(GZ_SOURCE_ELECTRUM, "electrum.example:50002,tls=maybe", &s, why));
}

/* L4 of rev415a: an Esplora address with a name and password, or a key in its query, is refused before it is
 * stored or shown, and the refusal does not repeat it. */
static void test_esplora_no_credentials(test_state *T) {
  gz_source_spec s;
  char why[160];
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://someone:hunter2@e.example/api", &s, why)); /* Kills cw-s-esplora-at. */
  CHECK(strstr(why, "password") != NULL && strstr(why, "hunter2") == NULL);
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://token@e.example/api", &s, why));
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://e.example/api?key=hunter2", &s, why)); /* Kills cw-s-esplora-query. */
  CHECK(strstr(why, "hunter2") == NULL);
  CHECK(!parse(GZ_SOURCE_ESPLORA, "https://e.example/api#hunter2", &s, why));
  CHECK(parse(GZ_SOURCE_ESPLORA, "https://e.example/api/a@b", &s, why)); /* an @ in the path is no name */
}

/* ---- the own node's credential files (fix round 1, H2) ---- */

static char cred_dir[256], outside_dir[256];
static const char COOKIE_OK[] = "__cookie__:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static void put(const char *dir, const char *name, const char *content, mode_t mode, char *path, size_t cap) {
  int fd;
  snprintf(path, cap, "%s/%s", dir, name);
  unlink(path);
  fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (fd < 0 || write(fd, content, strlen(content)) != (ssize_t)strlen(content)) exit(2);
  close(fd);
  if (chmod(path, mode) != 0) exit(2);
}

/* the own node at `where` with the credential `opt` (cookie=PATH or user=gz,password-file=PATH) */
static gz_chain_result cred(const char *where, const char *opt, const char *path, char *why) {
  gz_source_spec s;
  char text[600];
  const char *roots[1] = {cred_dir};
  snprintf(text, sizeof text, "%s,%s%s", where, opt, path);
  if (!gz_source_parse(GZ_SOURCE_OWN_NODE, text, &s, why, 300)) return GZ_CHAIN_MALFORMED;
  return gz_source_check_credentials(&s, roots, 1, why, 300);
}

static void test_credentials(test_state *T) {
  char p[512], q[512], why[300];
  const char *tmp = getenv("TMPDIR");
  snprintf(cred_dir, sizeof cred_dir, "%s/gzcredXXXXXX", tmp && tmp[0] == '/' ? tmp : "/tmp");
  snprintf(outside_dir, sizeof outside_dir, "%s/gzoutXXXXXX", tmp && tmp[0] == '/' ? tmp : "/tmp");
  if (!mkdtemp(cred_dir) || !mkdtemp(outside_dir)) exit(2);

  /* a cookie of Bitcoin Core's form, closed to others, in the allowed folder: taken */
  put(cred_dir, ".cookie", COOKIE_OK, 0600, p, sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_OK);
  put(cred_dir, ".cookie", "__cookie__:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n", 0400, p,
      sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_OK);
  put(cred_dir, "rpc-password", "a password line\n", 0600, q, sizeof q);
  CHECK_RESULT(cred("localhost:38332", "user=gz,password-file=", q, why), GZ_CHAIN_OK);

  /* the cookie's form exactly: the head and 64 hex digits, no more, no less, nothing else at the head.
   * Kills cw-c-format. */
  put(cred_dir, "c63", "__cookie__:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde\n", 0600, p,
      sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  put(cred_dir, "c65", "__cookie__:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0\n", 0600, p,
      sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  put(cred_dir, "chead", "password00:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n", 0600, p,
      sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  /* a passwd-like file (printable, with ':') as a cookie: refused, nothing of it in the reason */
  put(cred_dir, "passwd", "root:x:0:0:root:/nonexistent:/bin/sh\nuser:x:1000:1000::/nonexistent:/bin/sh\n", 0600,
      p, sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "cookie") != NULL && strstr(why, "root") == NULL && strstr(why, "/bin") == NULL);
  /* the same as a password file: more than one line. Kills cw-c-one-line. */
  CHECK_RESULT(cred("localhost:38332", "user=gz,password-file=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "root") == NULL);
  /* a credentials line of another program (https://name:token@host) as a cookie */
  put(cred_dir, "git-credentials", "https://someone:ghp_NOTREALTOKEN@example.invalid\n", 0600, p, sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "NOTREAL") == NULL && strstr(why, "someone") == NULL);
  /* a wallet-like file (binary, large) */
  {
    char big[2048];
    memset(big, 'A', sizeof big - 1);
    big[sizeof big - 1] = 0;
    put(cred_dir, "wallet.dat", big, 0600, p, sizeof p);
    CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
    CHECK(strstr(why, "size") != NULL); /* refused for its size, before a byte is read. Kills cw-c-size. */
    CHECK_RESULT(cred("localhost:38332", "user=gz,password-file=", p, why), GZ_CHAIN_INVALID_ARG);
  }
  /* readable by others: refused. Kills cw-c-mode. */
  put(cred_dir, ".cookie", COOKIE_OK, 0644, p, sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "others") != NULL);
  put(cred_dir, ".cookie", COOKIE_OK, 0640, p, sizeof p);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  /* a good cookie outside the allowed folders. Kills cw-c-root. */
  put(outside_dir, ".cookie", COOKIE_OK, 0600, q, sizeof q);
  CHECK_RESULT(cred("localhost:38332", "cookie=", q, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "allowed folder") != NULL);
  /* a link in the allowed folder to it: refused by the folder rule, checked before anything is opened (fix round
   * 2, review c M2: a path outside the folders is never opened, and gets the same answer as a missing file) */
  snprintf(p, sizeof p, "%s/link.cookie", cred_dir);
  unlink(p);
  CHECK(symlink(q, p) == 0);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "allowed folder") != NULL);
  {
    char missing[600], why2[300];
    snprintf(missing, sizeof missing, "%s/no-such-file", outside_dir);
    CHECK_RESULT(cred("localhost:38332", "cookie=", missing, why2), GZ_CHAIN_INVALID_ARG);
    CHECK(strcmp(why, why2) == 0); /* outside, there or not: one answer (no oracle) */
    /* a FIFO outside the folders: never opened, the same answer (opened, it would be "not a regular file").
     * Kills cw-c-root-first. */
    snprintf(missing, sizeof missing, "%s/fifo", outside_dir);
    CHECK(mkfifo(missing, 0600) == 0);
    CHECK_RESULT(cred("localhost:38332", "cookie=", missing, why2), GZ_CHAIN_INVALID_ARG);
    CHECK(strcmp(why, why2) == 0);
  }
  /* a link that stays inside the folder: refused, the last name a link. Kills cw-c-nofollow. */
  {
    char inside[600];
    put(cred_dir, "real.cookie", COOKIE_OK, 0600, inside, sizeof inside);
    unlink(p);
    CHECK(symlink(inside, p) == 0);
    CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
    CHECK(strstr(why, "link") != NULL);
  }
  /* the checked read gives the line, and only through every rule (gz_source_read_credential) */
  {
    char line[200];
    size_t n = 0;
    const char *roots[1] = {cred_dir};
    char good[600];
    put(cred_dir, "good.cookie", COOKIE_OK, 0600, good, sizeof good);
    CHECK_RESULT(gz_source_read_credential(good, true, roots, 1, line, sizeof line, &n, why, 300), GZ_CHAIN_OK);
    CHECK(n == strlen(COOKIE_OK) && memcmp(line, COOKIE_OK, n) == 0 && line[n] == 0);
    CHECK_RESULT(gz_source_read_credential(p, true, roots, 1, line, sizeof line, &n, why, 300),
                 GZ_CHAIN_INVALID_ARG);
    CHECK(n == 0 && line[0] == 0);
    CHECK_RESULT(gz_source_read_credential(good, true, roots, 1, line, 10, &n, why, 300), GZ_CHAIN_INVALID_ARG);
    CHECK(line[0] == 0); /* too small a buffer: nothing written */
  }
  /* a folder link out of the allowed folder: refused (followed, then found outside) */
  snprintf(p, sizeof p, "%s/out", cred_dir);
  unlink(p);
  CHECK(symlink(outside_dir, p) == 0);
  snprintf(p, sizeof p, "%s/out/.cookie", cred_dir);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  /* a folder, a missing file, no folder allowed at all */
  CHECK_RESULT(cred("localhost:38332", "cookie=", cred_dir, why), GZ_CHAIN_INVALID_ARG);
  snprintf(p, sizeof p, "%s/none", cred_dir);
  CHECK_RESULT(cred("localhost:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  {
    gz_source_spec s;
    put(cred_dir, ".cookie", COOKIE_OK, 0600, p, sizeof p);
    char text[600];
    snprintf(text, sizeof text, "localhost:38332,cookie=%s", p);
    CHECK(gz_source_parse(GZ_SOURCE_OWN_NODE, text, &s, why, 300));
    CHECK_RESULT(gz_source_check_credentials(&s, NULL, 0, why, 300), GZ_CHAIN_INVALID_ARG);
    const char *slash[1] = {"/"};
    CHECK_RESULT(gz_source_check_credentials(&s, slash, 1, why, 300), GZ_CHAIN_INVALID_ARG); /* "/" never counts */
  }
  /* a remote host: never over plain HTTP (Kills cw-c-remote-tls), and only with remote=yes */
  put(cred_dir, ".cookie", COOKIE_OK, 0600, p, sizeof p);
  CHECK_RESULT(cred("node.example:38332,remote=yes", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK(strstr(why, "plain HTTP") != NULL);
  CHECK_RESULT(cred("node.example:38332", "cookie=", p, why), GZ_CHAIN_INVALID_ARG);
  CHECK_RESULT(cred("node.example:38332,remote=yes,tls=on", "cookie=", p, why), GZ_CHAIN_OK);
  CHECK_RESULT(cred("127.0.0.1:38332", "cookie=", p, why), GZ_CHAIN_OK);
  /* another kind has no credential file */
  {
    gz_source_spec s;
    CHECK(gz_source_parse(GZ_SOURCE_ELECTRUM, "electrum.example:50002", &s, why, 300));
    CHECK_RESULT(gz_source_check_credentials(&s, NULL, 0, why, 300), GZ_CHAIN_OK);
  }
  /* tidy */
  {
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s' '%s'", cred_dir, outside_dir);
    if (system(cmd) != 0) exit(2);
  }
}

static void test_address_names_no_file(test_state *T) {
  gz_source_spec s, t;
  char why[160], addr[GZ_SOURCE_URL_MAX + 16];
  CHECK(parse(GZ_SOURCE_OWN_NODE, "localhost:38332,user=gz,password-file=/etc/gz/rpc-secret", &s, why));
  gz_source_address(&s, addr, sizeof addr);
  CHECK(strcmp(addr, "localhost:38332") == 0);
  CHECK(strstr(addr, "rpc-secret") == NULL && strstr(addr, "gz") == NULL);
  CHECK(parse(GZ_SOURCE_OWN_NODE, "localhost:38332,cookie=/c", &t, why));
  CHECK(gz_source_same_server(&s, &t));
  CHECK(parse(GZ_SOURCE_OWN_NODE, "localhost:38333,cookie=/c", &t, why));
  CHECK(!gz_source_same_server(&s, &t));
  CHECK(parse(GZ_SOURCE_ELECTRUM, "localhost:38332,tls=off", &t, why));
  CHECK(!gz_source_same_server(&s, &t)); /* another kind */
}

int main(void) {
  test_state st = {0, 0, 0}, *T = &st;
  RUN(test_kinds);
  RUN(test_round_trips);
  RUN(test_refusals);
  RUN(test_address_names_no_file);
  RUN(test_esplora_no_credentials);
  RUN(test_credentials);
  TEST_MAIN_END("chain_source");
}
