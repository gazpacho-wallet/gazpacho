/* T_dl from the counted tip and the clock (exit_tdl.h; spec/exit.md 4.6). Built on tentative owner decisions
 * (2026-12-07). */
#include "gazpacho/exit_tdl.h"
#include "gazpacho/envelope.h"
#include <string.h>

void gz_tdl_rules(gz_tdl_rules_t *r)
{
    if (!r) return;
    r->block_fast_s = 300u;
    r->grace_s = 1800u;
    r->wake_s = 900u;
    r->stale_s = 7200u;
    r->stand_s = 86400u;
    r->leap_s = 300u;
    r->leap_blocks = 12u;
}

void gz_tdl_init(gz_tdl_t *t, uint64_t now)
{
    if (!t) return;
    memset(t, 0, sizeof *t);
    t->run = t->last = now;
    t->ahead = UINT32_MAX;
}

/* Every call: a sleep, or a clock that jumped, begins a new run. */
static void tick(gz_tdl_t *t, const gz_tdl_rules_t *r, uint64_t now)
{
    if (now < t->last || now - t->last > r->wake_s) {
        t->run = now;
        t->reached = 0;
        t->doubt = GZ_TDL_SURE;
        if (t->seen > now) { t->seen = now; t->dirty = 1; }   /* a clock set back: no time has passed */
    }
    t->last = now;
}

static uint64_t age_of(uint32_t header_time, uint64_t now)
{
    return header_time == 0 ? UINT64_MAX : now > header_time ? now - header_time : 0;
}

/* `room`: the blocks it could have gone up; what it leaves is the next one's. */
static void believe(gz_tdl_t *t, uint32_t tip, uint32_t header_time, uint64_t now, uint32_t room)
{
    uint64_t age = age_of(header_time, now), since;
    since = age == UINT64_MAX || age <= t->skew ? 0 : age - t->skew;       /* t_a: seen, or its header if earlier */
    if (tip != t->tip) {
        t->ahead = tip > t->tip && room > tip - t->tip ? room - (tip - t->tip) : 0;
        t->tip = tip;
        t->seen = now - since;
        t->at = now;
        t->dirty = 1;
    }
    if (age < t->skew) { t->skew = age; t->dirty = 1; }                    /* the clock was put right */
    t->reached = 1;
    t->doubt = GZ_TDL_SURE;
}

/* A doubted tip, said again after it has stood long enough with nothing else between: silence proves nothing. */
static void settle(gz_tdl_t *t, const gz_tdl_rules_t *r, uint64_t now)
{
    gz_tdl_doubt_t d = (gz_tdl_doubt_t)t->doubt;
    uint64_t age;
    if (d == GZ_TDL_SURE || now - t->d_since < (d == GZ_TDL_AHEAD ? r->grace_s : r->stand_s)) return;
    age = age_of(t->d_time, now);
    if (d == GZ_TDL_OLD && age != UINT64_MAX) { t->skew = age; t->dirty = 1; }   /* a day of blocks, all this old */
    believe(t, t->d_tip, t->d_time, now, 0);
}

void gz_tdl_tip(gz_tdl_t *t, const gz_tdl_rules_t *r, uint32_t tip, uint32_t header_time, uint64_t now)
{
    uint64_t age = age_of(header_time, now), gone;
    uint32_t room = 0;
    gz_tdl_doubt_t d = GZ_TDL_SURE;
    if (!t || !r || tip == 0) return;
    tick(t, r, now);
    gone = now > t->at ? now - t->at : 0;
    if (r->leap_s) {   /* at the clock's own pace and leap_blocks more, over all steps: small leaps do not add up */
        uint64_t w = (t->ahead < r->leap_blocks ? t->ahead : r->leap_blocks) + gone / r->leap_s;
        room = w > UINT32_MAX ? UINT32_MAX : (uint32_t)w;
    }
    if (t->tip && tip < t->tip) d = GZ_TDL_BELOW;
    else if (t->tip && r->leap_s && tip - t->tip > room) d = GZ_TDL_AHEAD;
    else if (age == UINT64_MAX || (age > t->skew && age - t->skew > r->stale_s)) d = GZ_TDL_OLD;
    if (d == GZ_TDL_OLD && tip == t->tip) {                                /* the saved tip, and old: a source that lags, or no
                                                                            * block for long. The clock goes on from it */
        t->doubt = GZ_TDL_SURE;
        return;
    }
    if (d == GZ_TDL_SURE) {
        believe(t, tip, header_time, now, room);
        return;
    }
    if (t->doubt != d) t->d_since = now;                                   /* each doubt stands for itself */
    t->doubt = (uint8_t)d;
    t->d_tip = tip;
    t->d_time = header_time;
    settle(t, r, now);
}

uint32_t gz_tdl_now(gz_tdl_t *t, const gz_tdl_rules_t *r, uint64_t now)
{
    uint64_t h;
    if (!t || !r || r->block_fast_s == 0) return 0;
    tick(t, r, now);
    if (t->tip == 0) return 0;
    if (now - t->run < r->grace_s && !t->reached) return 0;                /* a start or a wake: not known until the view is there */
    h = t->tip + (now > t->seen ? (now - t->seen) / r->block_fast_s : 0);
    return h > UINT32_MAX ? UINT32_MAX : (uint32_t)h;
}

uint32_t gz_tdl_view(const gz_tdl_t *t) { return t ? t->tip : 0; }

uint32_t gz_tdl_cap(const gz_tdl_t *t, uint32_t t_dl, uint32_t last)
{
    return t && last && t_dl > last && t->tip <= last ? last : t_dl;
}

void gz_tdl_encode(const gz_tdl_t *t, uint8_t out[GZ_TDL_LEN])
{
    gz_put_u32(out, t->tip);
    gz_put_u64(out + 4, t->seen);
    gz_put_u64(out + 12, t->skew);
}

int gz_tdl_decode(gz_tdl_t *t, const uint8_t *b, size_t len, uint64_t now)
{
    if (!t) return 0;
    gz_tdl_init(t, now);
    if (!b || len != GZ_TDL_LEN || gz_get_u32(b) == 0) return 0;
    t->tip = gz_get_u32(b);
    t->seen = gz_get_u64(b + 4);
    t->skew = gz_get_u64(b + 12);
    if (t->seen > now) t->seen = now;
    t->at = t->seen;
    return 1;
}
