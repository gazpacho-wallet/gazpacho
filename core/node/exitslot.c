/* The exit engines in the composite (P4; docs/notes/p4-exit-wiring.md).
 * Not written yet (test first): sizes only, every hook does nothing. */
#include "internal.h"
#include "gazpacho/exit_engine.h"

size_t gz_node_exit_size(void)
{
    return (size_t)GZ_NODE_MAX_EXITS * sizeof(gz_xe_t);
}

gz_status_t gz_c_exit_live(gz_node_t *c, const void *tree_in, uint32_t member, const uint8_t own_key[33],
                           gz_action_list_t *out)
{
    (void)c; (void)tree_in; (void)member; (void)own_key; (void)out;
    return GZ_OK;
}

void gz_c_channel_state(const gz_node_t *c, const uint8_t scope[32], int *has_channel, uint64_t *balance_sat)
{
    (void)c; (void)scope;
    *has_channel = 0;
    *balance_sat = 0;
}

#ifdef GZ_TEST_KINDS
void gz_c_test_channel(gz_node_t *c, const uint8_t scope[32], int has_channel, uint64_t balance_sat)
{
    (void)c; (void)scope; (void)has_channel; (void)balance_sat;
}
#endif
