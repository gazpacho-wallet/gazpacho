#define _Static_assert(c, m) struct gz_noassert_dummy
#include "internal.h"
#include <stdio.h>
#define LIST_ACTIONS_NEEDED (NP_MAX_STEP_ACTIONS + GZ_NODE_N_TEST * TE_MAX_STEP_ACTIONS + \
                             GZ_NODE_MAX_SLOTS * TS_MAX_STEP_ACTIONS + SLOT_MAX_TIMERS + LS_MAX_STEP_ACTIONS + \
                             GZ_NODE_MAX_SLOTS * 4 + SG_MAX_STEP_ACTIONS + \
                             GZ_NODE_FD_STEP_ACTIONS + GZ_NODE_FD_ARCH + XS_ENGINE_STEP_ACTIONS + CHP_PART_STEP_ACTIONS)
#define LIST_BYTES_NEEDED (NP_MAX_STEP_BYTES + GZ_NODE_N_TEST * TE_MAX_STEP_BYTES + \
                           GZ_NODE_MAX_SLOTS * TS_MAX_STEP_BYTES + GZ_ACTION_MERGE_BYTES(GZ_NODE_LIST_ACTIONS) + \
                           LS_MAX_STEP_BYTES + GZ_NODE_MAX_SLOTS * 8192u + SG_MAX_STEP_BYTES + \
                           GZ_NODE_FD_STEP_BYTES + GZ_NODE_FD_ARCH * (GZ_SIGN_REC_ARCHIVED_MAX + 64u) + \
                           GZ_ACTION_MERGE_BYTES(GZ_NODE_LIST_ACTIONS) + XS_ENGINE_STEP_BYTES + CHP_PART_STEP_BYTES)
int main(void){
 printf("N_TEST=%u channels=%u items=%u\n",(unsigned)GZ_NODE_N_TEST,(unsigned)GZ_NODE_MAX_CHANNELS,(unsigned)GZ_SIGN_MAX_ITEMS);
 printf("LIST_ACTIONS_NEEDED=%zu (limit %u)\n",(size_t)(LIST_ACTIONS_NEEDED),(unsigned)GZ_NODE_LIST_ACTIONS);
 printf("LIST_BYTES_NEEDED=%zu (limit %u)\n",(size_t)(LIST_BYTES_NEEDED),(unsigned)GZ_NODE_LIST_BYTES);
 printf("XS_ENGINE_STEP_ACTIONS=%zu CHP_PART_STEP_ACTIONS=%zu CHP_PART_STEP_BYTES=%zu CHP_MAX_STEP_BYTES=%zu CHP_PAY_STEP_BYTES=%zu CHP_REC_MAX=%zu\n",
  (size_t)XS_ENGINE_STEP_ACTIONS,(size_t)CHP_PART_STEP_ACTIONS,(size_t)CHP_PART_STEP_BYTES,(size_t)CHP_MAX_STEP_BYTES,(size_t)CHP_PAY_STEP_BYTES,(size_t)CHP_REC_MAX);
 printf("GZ_NODE_CHAN_WATCHES=%u CHP_MAX_WATCHES=%u sizeof(chp_t)=%zu sizeof(struct xs_hmem)=%zu\n",(unsigned)GZ_NODE_CHAN_WATCHES,(unsigned)CHP_MAX_WATCHES,sizeof(chp_t),sizeof(struct xs_hmem));
 return 0;}
