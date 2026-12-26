/* SPDX-License-Identifier: MIT */
/* B1: the step's two hook sites, as deliver() (executor.c) makes them around gz_node_handle. One
 * definition, inlined where it is called, as the step hooks are: deliver() calls these and so does
 * DG-T6a's counted step (tests/program/test_off_icount.c), so the instructions counted are deliver()'s
 * own; diag_off_icount.py reads both sources to check that deliver() calls nothing else of the trace
 * between them and that the counted step calls the same two (D-offm1-3). */
#ifndef GZP_EXECUTOR_STEP_H
#define GZP_EXECUTOR_STEP_H

#include "gazpacho/node.h"

#include "diag_exec.h"

static inline void gzp_exec_step_open(gzpd_exec_t *dg, const gz_event_t *ev)
{
    gzpd_step_begin(dg, ev);
}

static inline void gzp_exec_step_close(gzpd_exec_t *dg, gz_node_t *node, gz_status_t st,
                                       const gz_action_list_t *list, int gate)
{
    gzpd_step_end(dg, st, list, gate, (unsigned)(st != GZ_OK ? gz_node_error_area(node) : 0));
}

#endif
