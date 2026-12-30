/* The locked watcher (program/lwatch.c) compiled into a test, its chain calls handed to the test. Kept apart from the
 * test's own file, whose names it would meet. */
#ifndef LWATCH_PROBE_H
#define LWATCH_PROBE_H
#include "gazpacho/action.h"
#include "gazpacho/event.h"
#include "../../program/lwatch.h"

typedef void (*probe_act_t)(const gz_action_t *a);   /* a broadcast, a package, a watch or its end */
int probe_start(gzp_lwatch_t *w, gzp_pfile_t *pf, probe_act_t act);
void probe_event(gzp_lwatch_t *w, const gz_event_t *ev);
/* The watcher's hand, given a package as if engine k had asked for it. */
void probe_hand(gzp_lwatch_t *w, uint32_t k, const uint8_t *txs, size_t len, size_t parent_len);
#endif
