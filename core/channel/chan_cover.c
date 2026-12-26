/* CE-2, the rung message (docs/MILESTONE-PLAN.md 4, G2; COVER-1.0.md 0W.6,
 * D-cover10-41; the release-gates spec pass, channel.md RG-11 step 2 and
 * messages.md 14.12, kind 1062 `claim_rung_sigs`, host -> member): the
 * message's records, and the member's check of the host's signatures
 * against the rungs it builds itself (gz_ch_claim_rung, CE-4).
 *
 * The records (14.1's rules: ascending, each once; an unknown even record is
 * refused, an unknown odd one skipped): 2 channel_id (32), 4 id (u64, the
 * HTLC id the host offered), 6 commitment_number (u64), 8 commitment_txid
 * (32, internal byte order), 10 rung_signatures (64 each, 1 to 40, lowest
 * rung first). Types and lengths are BOLT 1 bigsize, minimal. */
#include "gazpacho/channel.h"

#include <string.h>

enum { RS_CHANNEL = 2, RS_ID = 4, RS_N = 6, RS_TXID = 8, RS_SIGS = 10 };

static size_t bs_put(uint64_t v, uint8_t *b)
{
    if (v < 0xfd) {
        b[0] = (uint8_t)v;
        return 1;
    }
    if (v <= 0xffff) {
        b[0] = 0xfd;
        b[1] = (uint8_t)(v >> 8);
        b[2] = (uint8_t)v;
        return 3;
    }
    b[0] = 0xfe;   /* no record here is 4 GB: u32 at most */
    for (int i = 0; i < 4; i++) b[1 + i] = (uint8_t)(v >> (24 - 8 * i));
    return 5;
}

/* A minimal bigsize at b[*at..len); 0 when malformed or not minimal. */
static int bs_get(const uint8_t *b, size_t len, size_t *at, uint64_t *v)
{
    size_t n, i;
    uint64_t x = 0, min;
    if (*at >= len) return 0;
    switch (b[*at]) {
    case 0xfd: n = 2; min = 0xfd; break;
    case 0xfe: n = 4; min = 0x10000; break;
    case 0xff: n = 8; min = 0x100000000ull; break;
    default:
        *v = b[(*at)++];
        return 1;
    }
    if (len - *at - 1 < n) return 0;
    for (i = 0; i < n; i++) x = (x << 8) | b[*at + 1 + i];
    if (x < min) return 0;
    *at += 1 + n;
    *v = x;
    return 1;
}

static int rec_put(uint8_t *b, size_t cap, size_t *at, uint64_t type, const uint8_t *v, size_t n)
{
    uint8_t h[10];
    size_t k = bs_put(type, h);
    k += bs_put(n, h + k);
    if (*at > cap || k + n > cap - *at) return 0;
    memcpy(b + *at, h, k);
    if (n) memcpy(b + *at + k, v, n);
    *at += k + n;
    return 1;
}

static void put64(uint8_t b[8], uint64_t v)
{
    for (int i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (56 - 8 * i));
}

static uint64_t get64(const uint8_t b[8])
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | b[i];
    return v;
}

gz_ch_err_t gz_ch_rung_sigs_encode(const gz_ch_rung_sigs_t *m, uint8_t *b, size_t cap, size_t *len)
{
    uint8_t u[8];
    size_t at = 0;
    if (len) *len = 0;
    if (!m || !b || !len || m->count == 0 || m->count > GZ_CH_RUNG_SIGS_MAX) return GZ_CH_E_ARG;
    if (!rec_put(b, cap, &at, RS_CHANNEL, m->channel_id, 32)) return GZ_CH_E_ARG;
    put64(u, m->id);
    if (!rec_put(b, cap, &at, RS_ID, u, 8)) return GZ_CH_E_ARG;
    put64(u, m->n);
    if (!rec_put(b, cap, &at, RS_N, u, 8)) return GZ_CH_E_ARG;
    if (!rec_put(b, cap, &at, RS_TXID, m->txid, 32)) return GZ_CH_E_ARG;
    if (!rec_put(b, cap, &at, RS_SIGS, &m->sig[0][0], 64u * m->count)) return GZ_CH_E_ARG;
    *len = at;
    return GZ_CH_OK;
}

gz_ch_err_t gz_ch_rung_sigs_decode(const uint8_t *b, size_t len, gz_ch_rung_sigs_t *m)
{
    size_t at = 0;
    uint64_t last = 0, type, n;
    uint32_t seen = 0;
    int first = 1;
    if (m) memset(m, 0, sizeof *m);
    if (!b || !m) return GZ_CH_E_ARG;
    while (at < len) {
        const uint8_t *v;
        if (!bs_get(b, len, &at, &type) || !bs_get(b, len, &at, &n) || n > len - at) goto bad;
        if (!first && type <= last) goto bad;   /* RULE-CE2:RS_ASCENDING */
        first = 0;
        last = type;
        v = b + at;
        at += (size_t)n;
        switch (type) {
        case RS_CHANNEL:
            if (n != 32) goto bad;
            memcpy(m->channel_id, v, 32);
            break;
        case RS_ID:
            if (n != 8) goto bad;
            m->id = get64(v);
            break;
        case RS_N:
            if (n != 8) goto bad;
            m->n = get64(v);
            break;
        case RS_TXID:
            if (n != 32) goto bad;
            memcpy(m->txid, v, 32);
            break;
        case RS_SIGS:
            /* RULE-CE2:RS_COUNT: 1 to 40, whole signatures */
            if (n == 0 || n % 64u || n / 64u > GZ_CH_RUNG_SIGS_MAX) goto bad;
            m->count = (uint32_t)(n / 64u);
            memcpy(m->sig, v, (size_t)n);
            break;
        default:
            if ((type & 1u) == 0) goto bad;   /* RULE-CE2:RS_EVEN_UNKNOWN */
            continue;
        }
        seen |= 1u << (type / 2u);
    }
    /* RULE-CE2:RS_REQUIRED: every record of 14.12 present */
    if (seen != ((1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 5))) goto bad;
    return GZ_CH_OK;
bad:
    memset(m, 0, sizeof *m);
    return GZ_CH_E_ARG;
}
