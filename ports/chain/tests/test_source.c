/* A chain source's settings in text (chain_source.h, D-chainwire-5): each kind parses, prints back to the same
 * settings, and refuses what it must: a password given in the text, a pin without TLS, an own node without its
 * credential's file, an Esplora address that is not https. Where it is (gz_source_address) never names a file. */
#include "test.h"

#include "gazpacho/chain_source.h"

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
  TEST_MAIN_END("chain_source");
}
