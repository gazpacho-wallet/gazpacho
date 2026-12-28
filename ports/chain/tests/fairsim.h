/*
 * A made-up regtest chain of any length with hundreds of watched outpoints,
 * told by two servers, on a simulated clock: how long the watch engine takes
 * to see a spend, and to hand its answer to a server, when the other server
 * is slow, refuses, hangs or answers garbage. The backends are the real
 * ones (Esplora, Electrum, own node) and the comparing one over them; only
 * the transports and the clock are simulated. Nothing here waits.
 */
#ifndef GZ_CHAIN_FAIRSIM_H
#define GZ_CHAIN_FAIRSIM_H

#include "../watch.h"
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_multi.h"

#define FS_MAX_WATCHES 1024
#define FS_MIN 60000u
#define FS_HOUR 3600000u

/* What a server does with the requests its scope covers. */
enum { FS_OK = 0, FS_429, FS_503, FS_SLOW, FS_HANG, FS_GARBAGE, FS_REFUSE, FS_FLIP /* it hangs and answers in turn */, FS_SLOWEST /* just within the time limit */,
       FS_GLITCH /* every 16th request fails */ };
/* Which requests: all, all but those that read the tip, only those that read it, only those for a transaction's bytes. */
enum { FS_ALL = 0, FS_NOT_TIP, FS_TIP, FS_BYTES };
/* What the server that is not the honest one speaks. */
enum { FS_ESPLORA = 0, FS_ELECTRUM, FS_OWN_NODE };

typedef struct fs_opts {
  size_t watches;
  int mode, scope;
  int kind;       /* of the bad server */
  bool bad_first; /* it is asked before the honest one */
  bool late;      /* the spend is in a block above the tip the engine holds */
  uint32_t burst; /* blocks found all at once, an hour after the start */
  bool plain;     /* fairness off (gz_multi_set_fair) */
  uint32_t resends; /* broadcasts queued at every tip told */
  uint64_t run_ms;
} fs_opts;

typedef struct fs_result {
  bool seen, answered;     /* the spend told; its answer posted to the honest server */
  uint64_t seen_ms, answered_ms;    /* after the spend */
  uint64_t gap_ms;         /* the longest any watch waited between two questions to the honest server */
  uint64_t first_gap_ms;   /* the same, for the channel outputs (watches 0 to 3, a wallet's most) alone */
  uint64_t synced;         /* TIP_SYNCED events */
  uint64_t synced_early;   /* those told with a watch not answered by both servers since the tip told */
  uint64_t caught_up;      /* tips told at or above the last block of the burst */
  uint64_t least_apart_ms; /* the least time between two requests to one server */
  uint64_t bad_requests, good_requests;
  uint32_t bad_posts;      /* distinct answers the other server was given */
} fs_result;

void fs_run(const fs_opts *o, fs_result *r);
const char *fs_mode_name(int mode);

#endif
