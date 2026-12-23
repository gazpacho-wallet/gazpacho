/* The member's L8 settings for a channel whose factory the channel part does
 * not know yet (channel.md 7.3 L8; exit.md 4.4). Built on tentative owner
 * decisions (2026-12-07); decision C463 (row 264 revised, tentative).
 *
 * Until the opening (SL2-B9) gives the channel its factory, the node knows
 * neither the member's own tree depth nor the factory's end height. Both are
 * then set the safe way:
 *   - the expiry delta for the DEEPEST tree the program accepts
 *     (GZ_NODE_EXIT_MAX_DEPTH, the depth signslot.c's size check refuses
 *     beyond), so it is never shorter than any real tree's;
 *   - no end height: host_stop_credit is GZ_CH_STANDIN_STOP_UNKNOWN, a height
 *     every known tip has reached, so L8 fails back every incoming payment.
 *     Slice 2 balances wait on SL2-B9 for this.
 * TODO(SL2-B9): the real depth (n = the member's leaf depth + 3) and the
 * factory's end height, from the factory, replace both. */
#ifndef GAZPACHO_CHANNEL_STANDIN_H
#define GAZPACHO_CHANNEL_STANDIN_H

#include <stdint.h>

/* Signet's exit plan (exit.md 4.3): A, B and M, the payment engine's values. */
#define GZ_CH_STANDIN_A 6u
#define GZ_CH_STANDIN_B 3u
#define GZ_CH_STANDIN_M 14u
#define GZ_CH_STANDIN_M_HOST 8u   /* M_safe + M_lag (exit.md 4.3) */

/* No end height known: every tip the engine is given (one at least, the node
 * gives none before it knows the tip) is at or past it, so no payment is kept. */
#define GZ_CH_STANDIN_STOP_UNKNOWN 1u

/* payment.md's final delta (n + 1)·A + (B − 1) + M, n = d + 3 for a member
 * whose leaf is at depth d (the payment engine's gz_pay_final_delta). */
static inline uint32_t gz_ch_final_delta(uint32_t depth, uint32_t A, uint32_t B, uint32_t M)
{
    return (depth + 3u + 1u) * A + (B ? B - 1u : 0u) + M;
}

/* The stand-in delta for a member at most `max_depth` deep. */
static inline uint32_t gz_ch_standin_delta(uint32_t max_depth)
{
    return gz_ch_final_delta(max_depth, GZ_CH_STANDIN_A, GZ_CH_STANDIN_B, GZ_CH_STANDIN_M);
}

/* L8a (I-2, fix round 1; payment.md section 0): the acceptance floor, the
 * host's own delta toward the member at M_host (exit.md H18) plus the release
 * margin A: (n + 1)·A + (B − 1) + M_host + A, n = d + 3. The member's last
 * commit or release is then A blocks before the host's forced-exit date
 * toward it, go_on_chain_by(h) at M_host (PM-13). */
static inline uint32_t gz_ch_accept_delta(uint32_t depth, uint32_t A, uint32_t B, uint32_t M_host)
{
    return gz_ch_final_delta(depth, A, B, M_host) + A;
}

/* The stand-in floor for a member at most `max_depth` deep (at signet's
 * constants it equals gz_ch_standin_delta: M = M_host + A). */
static inline uint32_t gz_ch_standin_accept_delta(uint32_t max_depth)
{
    return gz_ch_accept_delta(max_depth, GZ_CH_STANDIN_A, GZ_CH_STANDIN_B, GZ_CH_STANDIN_M_HOST);
}

#endif
