/*
 * The watch engine and the guards at once, over one truthful server and one
 * to three others, on a simulated clock: how long a breach stays unanswered,
 * and what the guards cost the rest (hostile cases HH-30 and HH-31). The
 * engine (watch.c), the guards (guard.c), the comparing backend and the
 * Esplora and Electrum backends are the real ones; only the transports, the
 * clock and the program's loop are simulated. The engine and each guard run
 * in a thread of their own, one at a time: whoever waits hands over to the
 * one that wakes next, so a run is the same every time and nothing here
 * waits.
 */
#ifndef GZ_CHAIN_GUARDSIM_H
#define GZ_CHAIN_GUARDSIM_H

#include "../guard.h"
#include "../watch.h"
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_multi.h"

#define GS_MAX_WATCHES 1024
#define GS_MIN 60000u
#define GS_HOUR 3600000u
#define GS_MAX_ANSWERS 44

/* What a server does with the requests its scope covers. */
enum { GS_OK = 0, GS_429, GS_503, GS_SLOW, GS_HANG, GS_GARBAGE, GS_REFUSE, GS_FLIP /* it hangs and answers in turn */,
       GS_GLITCH /* every 16th request fails */, GS_MODES };
/* Which requests: all, all but those that read the tip, only those, only those for a transaction's bytes, only those
 * about an output. */
enum { GS_ALL = 0, GS_NOT_TIP, GS_TIP, GS_BYTES, GS_OUTPUTS, GS_SCOPES };
enum { GS_ESPLORA = 0, GS_ELECTRUM };
/* What it says when it does answer. */
enum { GS_TRUE = 0,
       GS_UNSPENT,        /* the right tip, and every output unspent */
       GS_DECOYS,         /* every output spent by a transaction that does not spend it (Electrum: 200 of them) */
       GS_EARLY,          /* the true spender, from the start: before it was published */
       GS_DECOYS_SPENT,   /* Electrum: 199 decoys, then the true spender, once there is one */
       GS_HEADERS_SILENT, /* Electrum: a longer chain than the true one; the last headers never come */
       GS_HEADERS_WRONG,  /* Electrum: the same; the last header does not link */
       GS_LIES };

typedef struct gs_server {
  int mode, scope, kind, lie;
  uint32_t ms; /* of one answer; 0: 0.1 s */
} gs_server;
#define GS_MAX_BAD 3

typedef struct gs_opts {
  size_t watches;
  gs_server bad[GS_MAX_BAD]; /* the servers beside the truthful one */
  size_t n_bad;       /* 0: one */
  uint32_t good_ms;   /* of one answer of the truthful server; 0: 0.1 s */
  bool guards;        /* false: main's worker, alone */
  bool bad_first;     /* asked before the truthful one */
  bool late;          /* the spend is in a block at once */
  bool tip_ends;      /* half an hour after the first answer, the others stop answering about the tip */
  bool whole;         /* run for run_ms, not only until every answer is in */
  uint32_t answers;   /* transactions that answer the breach; 0: one */
  uint32_t others;    /* other broadcasts asked for at every tip told */
  uint64_t seed;      /* not 0: what the others do changes with the time, by this seed; `bad` gives their kinds */
  uint64_t warm_ms;   /* the breach comes after this; 0: an hour */
  uint64_t run_ms;
} gs_opts;

typedef struct gs_result {
  bool answered, all;              /* the truthful server has the first answer; all of them */
  uint64_t answered_ms, all_ms;    /* after the spend was published; not yet: the time it waited */
  uint64_t gap_ms;                 /* the longest any output but the guarded went unasked at the truthful server */
  uint64_t tips, tip_gap_ms;       /* tips told, and the longest time between two */
  uint64_t synced, synced_gap_ms;  /* TIP_SYNCED told, and the longest time between two */
  uint64_t least_apart_ms;         /* the least time between two requests to one Esplora server */
  uint64_t good_requests;          /* at the truthful server */
  uint32_t told;                   /* how often the breach was told by one source */
  uint32_t false_told;             /* a spender told that does not spend the output, or that is not out and nobody named */
  uint32_t told_again;             /* with tip_ends: tellings after the tip ended */
  uint64_t again_gap_ms;           /* and the longest time between two of them */
  uint64_t good_posts;             /* transactions sent to the truthful server */
} gs_result;

void gs_run(const gs_opts *o, gs_result *r);
const char *gs_mode_name(int mode);

/* The bound the guards are built for, for a truthful server whose every answer takes `ms`, C guarded outputs and
 * `answers` answers, each request waiting for at most one other client at the pacer besides its own interval. */
uint64_t gs_bound_first(uint32_t ms, uint32_t outputs);
uint64_t gs_bound_all(uint32_t ms, uint32_t outputs, uint32_t answers);

#endif
