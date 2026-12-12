/* The tower's answers (spec/watchtower.md 3.2, 3.4): one decoded request to
 * the engine, one answer message. See tower_wire.h. */
#include <string.h>

#include "gazpacho/tower_wire.h"

static void set(gz_tww_msg *m, unsigned t)
{
    gz_tww_set(m, t);
}

void gz_tw_reject(uint16_t request_kind, uint16_t reason, gz_tww_msg *ans)
{
    memset(ans, 0, sizeof *ans);
    ans->kind = GZ_TWW_K_REJECT;
    ans->reason = reason;
    ans->request_kind = request_kind;
    set(ans, GZ_TWW_R_REASON);
    set(ans, GZ_TWW_R_REQUEST_KIND);
}

static void stored(const gz_tw_ack *a, gz_tww_msg *ans)
{
    memset(ans, 0, sizeof *ans);
    ans->kind = GZ_TWW_K_STORED;
    memcpy(ans->locator, a->locator, 16);
    ans->retain_until = a->retain_until;
    ans->blob_kind = a->kind;
    ans->start_height = a->start_height;
    memcpy(ans->blob_hash, a->blob_hash, 32);
    memcpy(ans->tower_sig, a->sig, 64);
    set(ans, GZ_TWW_R_LOCATOR);
    set(ans, GZ_TWW_R_RETAIN_UNTIL);
    set(ans, GZ_TWW_R_BLOB_KIND);
    set(ans, GZ_TWW_R_START_HEIGHT);
    set(ans, GZ_TWW_R_BLOB_HASH);
    set(ans, GZ_TWW_R_TOWER_SIG);
}

typedef struct collect {
    uint8_t *buf;
    size_t cap, used;
    unsigned count;
} collect;

static void add_blob(void *ctx, const uint8_t *b, size_t n)
{
    collect *c = ctx;
    if (c->count >= GZ_TWW_BLOBS_MAX_COUNT || n > c->cap - c->used || c->cap - c->used - n < 4) return;
    c->buf[c->used] = (uint8_t)(n >> 24);
    c->buf[c->used + 1] = (uint8_t)(n >> 16);
    c->buf[c->used + 2] = (uint8_t)(n >> 8);
    c->buf[c->used + 3] = (uint8_t)n;
    memcpy(c->buf + c->used + 4, b, n);
    c->used += 4 + n;
    c->count++;
}

int gz_tw_serve(gz_tw_engine *e, const gz_tww_msg *q, const uint8_t addr[16], const uint8_t prefix[16],
                gz_tww_msg *ans, uint8_t *buf, size_t cap)
{
    const gz_tw_terms *t = gz_tw_engine_terms(e);
    gz_tw_ack ack;
    int r;
    switch (q->kind) {
    case GZ_TWW_K_TERMS_REQUEST:
        memset(ans, 0, sizeof *ans);
        ans->kind = GZ_TWW_K_TERMS;
        ans->network = t->network;
        ans->max_blob = t->max_blob;
        ans->max_blobs = t->max_blobs_per_session;
        ans->max_retention = t->max_retention;
        ans->max_sessions = t->max_sessions_per_connection;
        ans->price = 0;
        set(ans, GZ_TWW_R_NETWORK);
        set(ans, GZ_TWW_R_MAX_BLOB);
        set(ans, GZ_TWW_R_MAX_BLOBS);
        set(ans, GZ_TWW_R_MAX_RETENTION);
        set(ans, GZ_TWW_R_MAX_SESSIONS);
        set(ans, GZ_TWW_R_PRICE);
        return 0;
    case GZ_TWW_K_SESSION_OPEN:
        if (q->network != t->network) {
            gz_tw_reject(q->kind, GZ_TW_R_WRONG_NETWORK, ans);
            return 0;
        }
        r = gz_tw_session_open(e, q->session, q->state_blob_size, q->signature, addr, prefix);
        if (r) break;
        memset(ans, 0, sizeof *ans);
        ans->kind = GZ_TWW_K_SESSION_OPENED;
        memcpy(ans->session, q->session, 32);
        set(ans, GZ_TWW_R_SESSION);
        return 0;
    case GZ_TWW_K_STORE:
        if (q->blob_kind != GZ_TW_BLOB_STATE && q->blob_kind != GZ_TW_BLOB_BACKUP) {
            r = GZ_TW_R_BAD_REQUEST;
            break;
        }
        r = gz_tw_store(e, q->session, q->blob_kind, q->locator, q->retain_until, q->blob, q->blob_len, q->signature,
                        &ack);
        if (r) break;
        stored(&ack, ans);
        return 0;
    case GZ_TWW_K_EXTEND:
        r = gz_tw_extend(e, q->session, q->locator, q->retain_until, q->signature, &ack);
        if (r) break;
        stored(&ack, ans);
        return 0;
    case GZ_TWW_K_DELETE:
        r = gz_tw_delete(e, q->session, q->locator, q->signature);
        if (r) break;
        memset(ans, 0, sizeof *ans);
        ans->kind = GZ_TWW_K_DELETED;
        memcpy(ans->locator, q->locator, 16);
        set(ans, GZ_TWW_R_LOCATOR);
        return 0;
    case GZ_TWW_K_CHECK: {
        gz_tww_msg a;
        memset(&a, 0, sizeof a);
        r = gz_tw_check_blob(e, q->session, q->locator, q->challenge, q->signature, a.answer, a.tower_sig);
        if (r) break;
        a.kind = GZ_TWW_K_CHECKED;
        memcpy(a.locator, q->locator, 16);
        memcpy(a.challenge, q->challenge, 32);
        set(&a, GZ_TWW_R_LOCATOR);
        set(&a, GZ_TWW_R_CHALLENGE);
        set(&a, GZ_TWW_R_TOWER_SIG);
        set(&a, GZ_TWW_R_ANSWER);
        *ans = a;
        return 0;
    }
    case GZ_TWW_K_STATUS_REQUEST: {
        gz_tww_msg a;
        memset(&a, 0, sizeof a);
        r = gz_tw_status(e, q->session, q->challenge, q->signature, &a.tip_height, a.tip_hash, &a.blob_count,
                         a.tower_sig);
        if (r) break;
        a.kind = GZ_TWW_K_STATUS;
        memcpy(a.challenge, q->challenge, 32);
        set(&a, GZ_TWW_R_CHALLENGE);
        set(&a, GZ_TWW_R_TOWER_SIG);
        set(&a, GZ_TWW_R_TIP_HEIGHT);
        set(&a, GZ_TWW_R_TIP_HASH);
        set(&a, GZ_TWW_R_BLOB_COUNT);
        *ans = a;
        return 0;
    }
    case GZ_TWW_K_BACKUP_READ: {
        collect c;
        size_t lim = cap < GZ_TWW_BLOB_MAX ? cap : GZ_TWW_BLOB_MAX;   /* the blobs record's own maximum (rev2nd196 N1) */
        if (!buf || cap < 2) {
            r = GZ_TW_R_BAD_REQUEST;
            break;
        }
        c.buf = buf;
        c.cap = lim;
        c.used = 2;
        c.count = 0;
        gz_tw_backup_read(e, q->locator, add_blob, &c);
        buf[0] = (uint8_t)(c.count >> 8);
        buf[1] = (uint8_t)c.count;
        memset(ans, 0, sizeof *ans);
        ans->kind = GZ_TWW_K_BACKUP_BLOB;
        memcpy(ans->locator, q->locator, 16);
        ans->blobs = buf;
        ans->blobs_len = c.used;
        set(ans, GZ_TWW_R_LOCATOR);
        set(ans, GZ_TWW_R_BLOBS);
        return 0;
    }
    default:
        r = GZ_TW_R_BAD_REQUEST;   /* an answer kind, or one the tower does not take */
        break;
    }
    if (r == GZ_TW_R_STORAGE) r = GZ_TW_R_SHUTTING_DOWN;   /* nothing was acknowledged; 3.3 has no storage reason */
    gz_tw_reject(q->kind, (uint16_t)r, ans);
    if (q->has & gz_tww_bit(GZ_TWW_R_LOCATOR)) {
        memcpy(ans->locator, q->locator, 16);
        set(ans, GZ_TWW_R_LOCATOR);
    }
    return 0;
}
