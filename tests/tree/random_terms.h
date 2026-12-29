/* Random valid terms for the payout cross-check's agreement tests (G43):
 * test_tree_crosscheck.c (against both builders) and tests/oracle/
 * test_oracle_payout.c (against the merged oracle). Seeded: the same seed
 * gives the same terms. */
#ifndef GAZPACHO_TEST_RANDOM_TERMS_H
#define GAZPACHO_TEST_RANDOM_TERMS_H

#include "tree_test.h"

static uint64_t rng_state;
static inline uint64_t rnd(void)
{
    uint64_t z = (rng_state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
static inline uint64_t below(uint64_t n) { return rnd() % n; }

/* A shape table terms.md 4.1 and 4.3 allow for up to `most` members (1 to 3
 * entries, widths 4 to 15), the rate from 1 to 1,000,000 sat/kvB, the channel
 * from 5,000 satoshis to 2e12. */
static inline void random_terms(gz_terms_outer_t *t, uint32_t most)
{
    static const uint32_t RATES[] = {1, 7, 8, 9, 100, 253, 999, 1000, 1001, 10000, 1000000};
    t1_terms(t);
    do {
        uint32_t top = 3;
        t->n_shapes = 1 + below(3);
        for (size_t i = 0; i < t->n_shapes; i++) {
            gz_shape_entry_t *e = &t->shapes[i];
            memset(e, 0, sizeof *e);
            top += 1 + (uint32_t)below(i + 1 == t->n_shapes ? 61 : 20);
            e->max_members = (uint16_t)(top > most ? most : top);
            e->n_interior = (uint8_t)below(3);
            for (size_t k = 0; k < e->n_interior; k++) e->interior[k] = (uint8_t)(4 + below(12));
            e->leaf_kind = 3;
        }
        t->target = t->shapes[t->n_shapes - 1].max_members;
    } while (gz_terms_check_shapes(t->shapes, t->n_shapes, t->target) != GZ_TERMS_OK);
    t->tree_feerate = below(2) ? RATES[below(sizeof RATES / sizeof *RATES)] : 1 + (uint32_t)below(20000);
    t->channel_sat = below(8) == 0 ? 1000000000000ull + below(1000000000000ull) : 5000 + below(1ull << (10 + below(24)));
}

#endif
