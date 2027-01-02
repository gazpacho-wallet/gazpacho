/* What the transport and the node, as built together in one program, each do with every message kind: printed for
 * tests/net/message_kinds.py, which holds the two against the code that sends and against spec/messages.md. Built
 * twice, over the libraries of the test program (GZ_TEST_KINDS) and over the release's.
 *
 * Checked here, where both sides can be called: the host's notice (force_notice, messages.md 15.1), as the node's own
 * encoder makes it, passes the transport of a build that takes it, and that of a release ignores it. */
#include <stdio.h>
#include <string.h>
#include "../check.h"
#include "envelope.h"       /* ports/net */
#include "gazpacho/exit_force.h"
#include "internal.h"       /* core/node: gz_route_family */

static const char *family(uint16_t kind)
{
    switch (gz_route_family(kind, GZ_NODE_N_TEST > 0)) {
    case FAM_NONE: return "none";
    case FAM_LOBBY: return "lobby";
    case FAM_ROUND: return "round";
    case FAM_FUNDED: return "funded";
    case FAM_TEST: return "test";
    case FAM_DISCOVERY: return "discovery";
    case FAM_CHANNEL: return "channel";
    case FAM_CLOSE: return "close";
    case FAM_NOTICE: return "notice";
    }
    return "?";
}

/* 1: a message of this kind is looked into at `at`; 0: it is not known there; -1: known, and not to come this way. */
static int takes(uint16_t kind, gz_env_side_t at)
{
    uint8_t scope[32];
    const char *why = NULL;
    gz_env_verdict_t v;
    memset(scope, 0x33, sizeof scope);
    v = gz_env_check(kind, scope, NULL, 0, at, &why);
    if (v == GZ_ENV_IGNORE || (v == GZ_ENV_REFUSE && why && !strcmp(why, "unknown even kind"))) return 0;
    if (v == GZ_ENV_REFUSE && why && !strcmp(why, "kind in the wrong direction")) return -1;
    return 1;
}

static void test_notice(void)
{
    uint8_t b[GZ_XF_NOTICE_MSG_LEN], scope[32];
    size_t n;
    memset(scope, 0x33, sizeof scope);
    n = gz_xf_notice_msg_encode(330000, 330144, GZ_XF_WHY_END_OF_LIFE, b, sizeof b);
    CHECK(n == sizeof b);
#ifdef GZ_TEST_KINDS
    CHECK(gz_env_check(GZ_XF_NOTICE_KIND, scope, b, n, GZ_ENV_AT_MEMBER, NULL) == GZ_ENV_DELIVER);
    CHECK(gz_env_check(GZ_XF_NOTICE_KIND, scope, b, n, GZ_ENV_AT_HOST, NULL) == GZ_ENV_REFUSE);
#else
    CHECK(gz_env_check(GZ_XF_NOTICE_KIND, scope, b, n, GZ_ENV_AT_MEMBER, NULL) == GZ_ENV_IGNORE);
    CHECK(gz_env_check(GZ_XF_NOTICE_KIND, scope, b, n, GZ_ENV_AT_HOST, NULL) == GZ_ENV_IGNORE);
#endif
}

int main(void)
{
    test_notice();
    for (uint32_t k = 0; k <= 0xffff; k++) {
        const int h = takes((uint16_t)k, GZ_ENV_AT_HOST), m = takes((uint16_t)k, GZ_ENV_AT_MEMBER);
        const char *f = family((uint16_t)k);
        if (h || m || strcmp(f, "none") != 0) printf("kind %u at_host=%d at_member=%d node=%s\n", (unsigned)k, h, m, f);
    }
    return check_done();
}
