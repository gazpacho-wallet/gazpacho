/* SPDX-License-Identifier: MIT */
/* The program's half of leaving alone as kind A (local-api.md 4.8, 16.3; the
 * second review of #198, M3): in the check phase the program's call checks
 * the factory and the confirm word and sends the node nothing; only the act
 * phase, after the server has checked the passphrase, sends GZ_CMD_LEAVE_ALONE.
 * And send() refuses any call in its check phase (500), so a missing phase
 * check fails closed. The real program code (api_calls.c) on a view that
 * holds one factory, with a command sink in place of the node. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "gazpacho/view.h"
#include "gazpacho/api_json.h"
#include "api.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static gzp_api_t A;
static int sent;
static uint16_t sent_code;
static int sent_insist;            /* record 18 (GZ_CMD_REC_ARGS + 8): -1 absent, else its one byte */

/* The node's command sink: counts the commands and keeps the last one's code. */
static int sink(void *ctx, const uint8_t *tlv, size_t len)
{
    gz_bytes_t s = {tlv, len}, v;
    (void)ctx;
    sent++;
    sent_code = gz_rec_find(s, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2 ? gz_get_u16(v.data) : 0;
    sent_insist = gz_rec_find(s, GZ_CMD_REC_ARGS + 8, &v) == 1 ? (v.len == 1 ? v.data[0] : 256) : -1;
    return 0;
}

static void factory(const char *id)
{
    uint8_t b[128], fp[32], ready = GZ_VFA_EXIT_READY;
    size_t at = 0;
    char out[GZP_VIEW_ID_MAX + 1];
    memset(fp, 0x5a, sizeof fp);
    gz_rec_put(b, sizeof b, &at, GZ_VIEW_REC_ID, (const uint8_t *)id, strlen(id));
    gz_rec_put(b, sizeof b, &at, GZ_VFA_FINGERPRINT, fp, 32);
    gz_rec_put(b, sizeof b, &at, GZ_VFA_EXIT, &ready, 1);
    CHECK(gzp_view_apply(&A.view, GZ_VIEW_FACTORY, b, at, out) == 1);
}

static int run(int id, int phase, const char *path_id, const char *body, gz_api_error *err)
{
    gz_json_doc d;
    gz_api_call c;
    gz_jw w;
    int st;
    memset(&c, 0, sizeof c);
    memset(err, 0, sizeof *err);
    if (gz_json_parse((const uint8_t *)body, strlen(body), &d) != 0) return -1000;
    c.id = id;
    c.phase = phase;
    c.path_id = path_id;
    c.body = d.root;
    c.request_id = "req_leave_00000001";
    c.handle = 7;
    c.method = "POST";
    c.path = "/api/v1/factories/fac_a1/leave-alone";
    gz_jw_init(&w);
    st = gzp_api_lobby_call(&A, &c, &w, err);
    gz_jw_free(&w);
    gz_json_free(&d);
    return st;
}

int main(void)
{
    static const char *body = "{\"request_id\":\"req_leave_00000001\",\"preview_id\":\"00112233445566778899aabbccddeeff\","
                              "\"confirm\":\"leave_alone\",\"confirm_amount_sat_estimate\":0}";
    gz_api_error err;
    int st;
    A.node_running = 1;
    A.command = sink;
    factory("fac_a1");
    /* the check phase: the factory and the confirm word checked, nothing sent */
    st = run(GZ_API_C_LEAVE_ALONE, GZ_API_PHASE_CHECK, "fac_a1", body, &err);
    CHECK(st == 0);
    CHECK(sent == 0);
    /* ... and its refusals come before the passphrase, still sending nothing */
    st = run(GZ_API_C_LEAVE_ALONE, GZ_API_PHASE_CHECK, "fac_none", body, &err);
    CHECK(st == 404 && sent == 0);
    st = run(GZ_API_C_LEAVE_ALONE, GZ_API_PHASE_CHECK, "fac_a1",
             "{\"request_id\":\"req_leave_00000001\",\"confirm\":\"no\",\"preview_id\":\"00\",\"confirm_amount_sat_estimate\":0}", &err);
    CHECK(st == 422 && err.code && strcmp(err.code, "confirm_mismatch") == 0 && sent == 0);
    /* send() itself refuses a call in its check phase: the preview, which never has one, as the probe */
    st = run(GZ_API_C_LEAVE_PREVIEW, GZ_API_PHASE_CHECK, "fac_a1", "{}", &err);
    CHECK(st == 500 && err.code && strcmp(err.code, "internal") == 0 && sent == 0);
    /* the act phase, after the passphrase: one command, the leave itself, held for the node's answer */
    st = run(GZ_API_C_LEAVE_ALONE, GZ_API_PHASE_ACT, "fac_a1", body, &err);
    CHECK(st == GZ_API_HELD && sent == 1 && sent_code == GZ_CMD_LEAVE_ALONE);
    CHECK(sent_insist == -1);                             /* no insist: the node refuses while a close is held */
    /* insisting (close.md 8, A-L5): the leave goes with record 18 set to 1; false sends none. run() sends one
     * request id, so the held call is let go first (the node's answer would) */
    memset(A.held, 0, sizeof A.held);
    st = run(GZ_API_C_LEAVE_ALONE, GZ_API_PHASE_ACT, "fac_a1",
             "{\"request_id\":\"req_leave_00000002\",\"preview_id\":\"00112233445566778899aabbccddeeff\","
             "\"confirm\":\"leave_alone\",\"confirm_amount_sat_estimate\":0,\"insist\":true}", &err);
    CHECK(st == GZ_API_HELD && sent == 2 && sent_code == GZ_CMD_LEAVE_ALONE && sent_insist == 1);
    memset(A.held, 0, sizeof A.held);
    st = run(GZ_API_C_LEAVE_ALONE, GZ_API_PHASE_ACT, "fac_a1",
             "{\"request_id\":\"req_leave_00000003\",\"preview_id\":\"00112233445566778899aabbccddeeff\","
             "\"confirm\":\"leave_alone\",\"confirm_amount_sat_estimate\":0,\"insist\":false}", &err);
    CHECK(st == GZ_API_HELD && sent == 3 && sent_insist == -1);
    gzp_view_clear(&A.view);
    if (failures) {
        printf("RESULT: FAIL (%d)\n", failures);
        return 1;
    }
    printf("RESULT: PASS\n");
    return 0;
}
