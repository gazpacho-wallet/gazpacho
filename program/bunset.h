/* The entries of the watch-and-exit bundle, watch.gzw (exit_bundle.h; exit.md 6.6, W4), kept from the journal's
 * records by the unlocked program and written whole: at every unlocked start from the whole journal, and in the save of
 * a batch that changes them, before that save is confirmed. The locked watcher (lwatch.c) reads them. */
#ifndef GZP_BUNSET_H
#define GZP_BUNSET_H

#include "gazpacho/exit_bundle.h"
#include "pfile.h"

/* One journal record, in order: 1 when the bundle must be written again. */
int gzp_bun_note(const gz_record_t *r);
/* Forgets every record: a start reads the journal afresh. */
void gzp_bun_clear(void);
/* The bundle from the records noted and the ndl deadlines of B10. When nothing is left and a bundle exists, it is
 * written again empty (a new counter), so a locked watcher never runs an exit that has ended. 0, or -1 when the file
 * could not be written. */
int gzp_bun_write(gzp_pfile_t *pf, const gz_xb_deadline_t *dl, size_t ndl);

/* An entry as the locked watcher of this build loads it (exit_bundle.h's codes); the watcher and the check before a
 * write both ask here. A solo tree's factory: GZ_XB_VERSION in a release program, whatever the entry holds
 * (RULE:SOLO_NOT_LOADED stands; [MILESTONE-ONLY], D-solo4b-19); a test build runs it, with *walk its memory (made when NULL;
 * the caller frees it). THE ONE PLACE the program names the walk (tests/exit/check_solo_unreachable.py). */
gz_xb_err_t gzp_bun_load(gz_xe_t *x, gz_xe_solo_t **walk, const gz_xe_port_t *port, gz_bytes_t entry);

#endif
