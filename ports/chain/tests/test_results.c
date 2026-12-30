/* The chain port's result codes, table-driven (D-chainwire-1): GZ_CHAIN_RESULT_LIST is exactly the enum, each code
 * has a name of its own, and GZ_CHAIN_NEEDS_OTHER_SOURCE is 16, in the enum, among the codes that are no answer.
 * With tools/check-chain-results.py (every caller's switch names every code), a code added to the enum and not to
 * the list, or to the list and not to a caller, fails. */
#include "test.h"

#define COUNT_ONE(code) +1
static const size_t N_LISTED = 0 GZ_CHAIN_RESULT_LIST(COUNT_ONE);
#define AS_VALUE(code) code,
static const gz_chain_result LISTED[] = {GZ_CHAIN_RESULT_LIST(AS_VALUE)};
#define AS_TEXT(code) #code,
static const char *const LISTED_TEXT[] = {GZ_CHAIN_RESULT_LIST(AS_TEXT)};

static void test_list_is_the_enum(test_state *T) {
  /* every value from 0 to 63 has a name exactly when it is listed: the list holds every named code, and the
   * names function (whose switch the compiler and the check hold to the enum) names every listed one */
  for (int v = 0; v < 64; v++) {
    bool listed = false;
    for (size_t i = 0; i < N_LISTED; i++) listed = listed || (int)LISTED[i] == v;
    CHECK(listed == (strcmp(gz_chain_result_name((gz_chain_result)v), "unknown") != 0));
  }
  /* each listed once, in rising order, each name its own */
  for (size_t i = 0; i < N_LISTED; i++) {
    CHECK(i == 0 || LISTED[i] > LISTED[i - 1]);
    for (size_t j = 0; j < i; j++)
      CHECK(strcmp(gz_chain_result_name(LISTED[i]), gz_chain_result_name(LISTED[j])) != 0);
  }
  CHECK(N_LISTED == sizeof LISTED_TEXT / sizeof LISTED_TEXT[0]);
}

static void test_needs_other_source_is_sixteen(test_state *T) {
  bool found = false;
  CHECK((int)GZ_CHAIN_NEEDS_OTHER_SOURCE == 16); /* the number #395 took (D-ownnode1-2) */
  CHECK(strcmp(gz_chain_result_name(GZ_CHAIN_NEEDS_OTHER_SOURCE), "needs-other-source") == 0); /* Kills cw-name-16. */
  for (size_t i = 0; i < N_LISTED; i++)
    if (LISTED[i] == GZ_CHAIN_NEEDS_OTHER_SOURCE) found = strcmp(LISTED_TEXT[i], "GZ_CHAIN_NEEDS_OTHER_SOURCE") == 0;
  CHECK(found);
  /* never one of the two answers a caller may act on as "it is not there" or "here it is" */
  CHECK(GZ_CHAIN_NEEDS_OTHER_SOURCE != GZ_CHAIN_NOT_FOUND && GZ_CHAIN_NEEDS_OTHER_SOURCE != GZ_CHAIN_OK);
  /* a switch over the enum with no default compiles only with a case for it: this one has one (-Wswitch,
   * -Werror in the chain port's build) */
  switch (GZ_CHAIN_NEEDS_OTHER_SOURCE) {
    case GZ_CHAIN_NEEDS_OTHER_SOURCE: CHECK(true); break;
    case GZ_CHAIN_OK:
    case GZ_CHAIN_NOT_FOUND:
    case GZ_CHAIN_REJECTED:
    case GZ_CHAIN_UNREACHABLE:
    case GZ_CHAIN_MALFORMED:
    case GZ_CHAIN_TOO_LARGE:
    case GZ_CHAIN_BAD_PROOF:
    case GZ_CHAIN_WRONG_NETWORK:
    case GZ_CHAIN_UNSUPPORTED:
    case GZ_CHAIN_DISAGREE:
    case GZ_CHAIN_NO_QUORUM:
    case GZ_CHAIN_LAG:
    case GZ_CHAIN_INVALID_ARG:
    case GZ_CHAIN_NO_MEMORY: CHECK(false); break;
  }
}

int main(void) {
  test_state st = {0, 0, 0}, *T = &st;
  RUN(test_list_is_the_enum);
  RUN(test_needs_other_source_is_sixteen);
  TEST_MAIN_END("chain_results");
}
