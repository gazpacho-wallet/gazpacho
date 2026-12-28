/*
 * A made-up regtest chain of any length with hundreds of watched outpoints,
 * told by one honest server and one to three others, on a simulated clock:
 * how long the watch engine takes to see a spend, to hand its answer to the
 * honest server, to ask about every output and to tell the tip, when the
 * others are slow, refuse, hang, answer garbage or lie. The backends are the real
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
/* What a server that is not the honest one speaks. */
enum { FS_ESPLORA = 0, FS_ELECTRUM, FS_OWN_NODE /* cannot be reached, whatever its mode, or hangs */ };
/* What it says when it does answer. The four after the second: Electrum only. */
enum { FS_TRUE = 0,
       FS_UNSPENT,         /* the right tip, and every output unspent */
       FS_DECOYS,          /* every output spent, by one of 200 transactions; none of them does */
       FS_DECOYS_SPENT,    /* the same, but the last listed is the true spender, once there is one */
       FS_HEADERS_SILENT,  /* a longer chain than the honest one; the last headers never come */
       FS_HEADERS_WRONG,   /* the same; the last header does not link */
       FS_ONE_A_ROUND };   /* Esplora: output i has an answer only from the i-th time it is asked about since the tip told */

typedef struct fs_server {
  int mode, scope, kind, lie;
  uint32_t ms; /* of one answer in the mode FS_SLOW; 0: 14 s */
} fs_server;
#define FS_MAX_BAD 3

typedef struct fs_opts {
  size_t watches;
  fs_server bad[FS_MAX_BAD]; /* the servers beside the honest one */
  size_t n_bad;      /* 0: one */
  uint32_t good_ms;  /* of one answer of the honest server; 0: 0.1 s */
  bool bad_first;    /* they are asked before the honest one */
  bool whole;        /* run for run_ms, not only until two hours after the answer */
  bool late;      /* the spend is in a block above the tip the engine holds */
  bool tip_ends;  /* half an hour after the spend is told, the others stop answering about the tip */
  bool unseen;    /* the honest server does not know of the spend */
  uint32_t height; /* blocks at the start; 0: five */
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
  uint64_t tips;           /* tips told */
  uint64_t tip_gap_ms;     /* the longest time between two of them */
  uint64_t tip_ask_gap_ms; /* the longest the honest server was not asked for the tip */
  uint64_t synced;         /* TIP_SYNCED events */
  uint64_t synced_early;   /* those told with a watch not answered by two servers since the tip told */
  uint64_t caught_up;      /* tips told at or above the last block of the burst */
  uint64_t least_apart_ms; /* the least time between two requests to one server (Esplora) */
  uint64_t bad_requests, good_requests;
  uint32_t told_again;     /* with tip_ends: how often the spend was told again after that */
  uint64_t again_gap_ms;   /* and the longest time between two of these */
  uint32_t alone;          /* how often the spend was told as one source's */
  uint64_t alone_apart_ms; /* the least time between two of these */
  uint32_t bad_posts;      /* times the other servers were given the answer */
} fs_result;

void fs_run(const fs_opts *o, fs_result *r);
const char *fs_mode_name(int mode);

#endif
