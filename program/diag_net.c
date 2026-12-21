/* SPDX-License-Identifier: MIT */
/* The transport's trace (spec/diagnostics.md B15a, B15b). */
#include "diag_net.h"

#include "diag_exec.h"
#include "diag_types.h"
#include "gzp.h"
#include "net.h"

_Static_assert(GZ_PEER_WHY_CLOSED_LOCAL == 21, "GZD_E_PEER_WHY mirrors gz_peer_why_t by value");

static void peer_id8(const uint8_t key[33], uint8_t out[8])
{
    uint64_t id = gzp_peer_id(key);
    for (int i = 0; i < 8; i++)
        out[i] = (uint8_t)(id >> (56 - 8 * i));
}

static void put_peer(gzd_entry_t *e, const uint8_t *key)
{
    uint8_t p[8];
    if (!key) {
        gzd_skip(e);
        return;
    }
    peer_id8(key, p);
    gzd_id8(e, p);
}

static void put_digests(gzd_entry_t *e, const uint8_t (*d)[GZ_PEER_DIGEST_LEN], size_t n)
{
    if (!n) {
        gzd_skip(e);
        return;
    }
    gzd_list_id8(e, d, n > GZD_LIST_MAX ? GZD_LIST_MAX : n);
}

void gzpn_send(const uint8_t *key, uint16_t kind, size_t size, int outcome, int raw,
               const uint8_t (*digests)[GZ_PEER_DIGEST_LEN], size_t n_digests)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    if (!gzd_begin(&e, GZD_T_NET_SEND, gzpd_current ? gzpd_current->carry : (gzd_ref_t){0, 0}))
        return;
    put_peer(&e, key);
    gzd_u64(&e, kind);
    gzd_u64(&e, size);
    gzd_u64(&e, (uint64_t)outcome);
    if (raw)
        gzd_bool(&e, 1);
    else
        gzd_skip(&e);
    put_digests(&e, digests, n_digests);
    gzd_end(&e);
}

gzd_ref_t gzpn_recv(const uint8_t *key, int have_kind, uint16_t kind, size_t size, int outcome, int why,
                    const uint8_t (*digests)[GZ_PEER_DIGEST_LEN], size_t n_digests, int set_root)
{
    GZD_HOOK_OUT((gzd_ref_t){0, 0});
    gzd_entry_t e;
    gzd_ref_t r = {0, 0};
    if (gzd_begin(&e, GZD_T_NET_RECV, (gzd_ref_t){0, 0})) {
        put_peer(&e, key);
        if (have_kind)
            gzd_u64(&e, kind);
        else
            gzd_skip(&e);
        gzd_u64(&e, size);
        gzd_u64(&e, (uint64_t)outcome);
        if (why >= 0)
            gzd_u64(&e, (uint64_t)why);
        else
            gzd_skip(&e);
        put_digests(&e, digests, n_digests);
        r = gzd_end(&e);
    }
    if (set_root && gzpd_current) gzpd_current->root = r;
    return r;
}

gzd_ref_t gzpn_link(const uint8_t *key, int event, int outbound, int have_key_slot, uint32_t key_epoch,
                    uint32_t key_index, int why, int set_root)
{
    GZD_HOOK_OUT((gzd_ref_t){0, 0});
    gzd_entry_t e;
    gzd_ref_t r = {0, 0};
    if (gzd_begin(&e, GZD_T_NET_LINK, (gzd_ref_t){0, 0})) {
        put_peer(&e, key);
        gzd_u64(&e, (uint64_t)event);
        if (outbound >= 0)
            gzd_bool(&e, outbound);
        else
            gzd_skip(&e);
        if (have_key_slot) {
            gzd_u64(&e, key_epoch);
            gzd_u64(&e, key_index);
        } else {
            gzd_skip(&e);
            gzd_skip(&e);
        }
        if (why >= 0)
            gzd_u64(&e, (uint64_t)why);
        else
            gzd_skip(&e);
        gzd_skip(&e); /* latency_ms: not measured yet */
        r = gzd_end(&e);
    }
    if (set_root && gzpd_current) gzpd_current->root = r;
    return r;
}

void gzpn_own(void *ctx, const gz_peer_frame_t *f)
{
    GZD_HOOK_OUT();
    gzd_entry_t e;
    (void)ctx;
    if (f->envelope) {
        /* A factory message received and not delivered: its net.recv. */
        gzpn_recv(f->have_node_id ? f->node_id : NULL, 0, 0, f->size,
                  f->outcome == GZ_PEER_OWN_IGNORED ? GZPN_RECV_UNKNOWN_KIND : GZPN_RECV_REFUSED,
                  f->outcome == GZ_PEER_OWN_IGNORED ? GZPN_WHY_ENVELOPE_IGNORED : GZPN_WHY_ENVELOPE_REFUSED,
                  &f->digest, 1, 0);
        return;
    }
    if (!gzd_begin(&e, GZD_T_NET_FRAME_OWN, (gzd_ref_t){0, 0}))
        return;
    put_peer(&e, f->have_node_id ? f->node_id : NULL);
    gzd_u64(&e, f->dir == GZ_PEER_FRAME_IN ? 1 : 0);
    gzd_u64(&e, f->type);
    gzd_u64(&e, f->size);
    gzd_id8(&e, f->digest);
    gzd_u64(&e, (uint64_t)f->outcome);
    if (f->why != GZ_PEER_WHY_NONE)
        gzd_u64(&e, (uint64_t)f->why);
    else
        gzd_skip(&e);
    gzd_end(&e);
}

void gzpn_wire(void *ctx, const gz_peer_frame_t *f)
{
    GZD_HOOK_OUT();
    (void)ctx;
#ifdef GZP_TEST_BUILD
    char hex[2 * GZ_PEER_DIGEST_LEN + 1];
    gzp_hex(f->digest, GZ_PEER_DIGEST_LEN, hex);
    gzp_log("frame dir=%s peer=%016llx type=%u len=%zu digest=%s", f->dir == GZ_PEER_FRAME_IN ? "in" : "out",
            f->have_node_id ? (unsigned long long)gzp_peer_id(f->node_id) : 0ULL, (unsigned)f->type, f->size, hex);
#else
    (void)f;
#endif
}
