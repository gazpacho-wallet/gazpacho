/* SPDX-License-Identifier: MIT */
/* The diagnostic trace's one table (spec/diagnostics.md 8.2, 5.10): every
 * entry type, its fields in order, one closed kind each. The writer formats
 * only through it and the reader validates against it; no call takes a field
 * name at run time. There is no kind for arbitrary bytes or text, and none
 * for an address (DG-R3, DG-R4). */
#ifndef GZP_DIAG_TYPES_H
#define GZP_DIAG_TYPES_H

#include <stddef.h>
#include <stdint.h>

#define GZD_MAX_FIELDS 32

typedef enum {
    GZD_K_U64,      /* a count or number */
    GZD_K_I64,
    GZD_K_BOOL,
    GZD_K_ENUM,     /* a name from the field's closed list */
    GZD_K_SAT,      /* an amount: bucketed when redacted */
    GZD_K_MSAT,
    GZD_K_HEIGHT,   /* relative when redacted */
    GZD_K_WALL_MS,  /* wall clock: relative, rounded to 1 s, when redacted */
    GZD_K_MS,       /* a duration or monotonic time: kept */
    GZD_K_US,
    GZD_K_SIZE,     /* a size in bytes: dropped when redacted (B-M8) */
    GZD_K_FEE,      /* a fee or fee rate: dropped when redacted */
    GZD_K_LOCAL_ID,
    GZD_K_TXID,     /* identifiers: pseudonyms when redacted */
    GZD_K_OUTPOINT,
    GZD_K_BLOCK_HASH,
    GZD_K_SCRIPT,   /* at most 80 bytes */
    GZD_K_PEER_ID,  /* 8 bytes */
    GZD_K_DIGEST8,
    GZD_K_LIST_DIGEST8, /* at most 64 */
    GZD_K_LIST_U32,     /* at most 64 */
    GZD_K__COUNT
} gzd_kind_t;

#define GZD_LIST_MAX 64

typedef struct {
    const char *name;
    uint8_t kind;          /* gzd_kind_t */
    uint8_t optional;      /* may be left out */
    const char *const *names; /* GZD_K_ENUM: NULL-terminated */
} gzd_field_t;

typedef enum {
    GZD_C_ENGINE, GZD_C_RUNNER, GZD_C_PORT, GZD_C_SIGNER, GZD_C_WALLET, GZD_C_CHAIN, GZD_C_NET,
    GZD_C_JOURNAL, GZD_C_FILE, GZD_C_TIMER, GZD_C_PROGRAM, GZD_C_API, GZD_C_WATCHER, GZD_C_DIAG,
    GZD_C__COUNT
} gzd_component_t;

typedef struct {
    const char *name;      /* "<component>.<name>" */
    uint8_t component;     /* gzd_component_t */
    uint8_t n;
    const gzd_field_t *fields;
} gzd_type_info_t;

/* The types. Each is defined in diag_types.c; the list and the table are
 * checked against each other at compile time. */
typedef enum {
    GZD_T_DIAG_MODE,
    GZD_T_DIAG_DROPPED,
    GZD_T_DIAG_KEY,
    GZD_T_DIAG_EXPORT,
    GZD_T_PROGRAM_START,
    GZD_T_PROGRAM_PREVIOUS_RUN,
    GZD_T_PROGRAM_STOP,
    GZD_T_PROGRAM_LOCK,
    GZD_T_PROGRAM_UNLOCK,
    GZD_T_PROGRAM_SETTINGS,
    GZD_T_PROGRAM_COUNTERS,
    GZD_T_ENGINE_STEP_BEGIN,
    GZD_T_ENGINE_STEP_END,
    GZD_T_ENGINE_ACTION,
    GZD_T_ENGINE_ERROR,
    GZD_T_RUNNER_SUBMIT,
    GZD_T_RUNNER_CARRY,
    GZD_T_RUNNER_DROP,
    GZD_T_JOURNAL_BATCH,
    GZD_T_JOURNAL_CONFIRM,
    GZD_T_JOURNAL_REPLAY,
    GZD_T_JOURNAL_START,
    GZD_T_TIMER_SET,
    GZD_T_TIMER_CANCEL,
    GZD_T_TIMER_FIRE,
    GZD_T_PORT_RANDOM,
    GZD_T_PORT_CLOCK,
    GZD_T_SIGNER_KEY,
    GZD_T_SIGNER_CRYPTO,
    GZD_T_SIGNER_VERIFY,
    GZD_T_SIGNER_TREE,
    GZD_T_SIGNER_TREE_IMPORT,
    GZD_T_WALLET_CALL,
    GZD_T_FILE_OP,
    GZD_T_FILE_SUMMARY,
    GZD_T_NET_SEND,
    GZD_T_NET_RECV,
    GZD_T_NET_FRAME_OWN,
    GZD_T_NET_LINK,
    GZD_T_CHAIN_HTTP,
    GZD_T_CHAIN_WATCH,
    GZD_T_CHAIN_BROADCAST,
    GZD_T_CHAIN_REPORT,
    GZD_T_CHAIN_TIP,
    GZD_T_CHAIN_REORG,
    GZD_T_API_REQUEST,
#ifdef GZP_TEST_BUILD
    GZD_T_TEST_PLANTED, /* the secret scan's planted controls (8.3); test build only */
    GZD_T_TEST_KINDS,   /* one field of every kind: the format and parse tests */
#endif
    GZD_T__COUNT
} gzd_type_t;

extern const gzd_type_info_t gzd_types[GZD_T__COUNT];
extern const char *const gzd_component_names[GZD_C__COUNT + 1]; /* NULL-terminated */
/* The index of name in a NULL-terminated list, or -1. */
int gzd_enum_index(const char *const *names, const char *name, size_t len);

/* Enumerations shared by several types. */
extern const char *const GZD_E_MODE[];       /* off, on */
extern const char *const GZD_E_SOURCE[];     /* build_default, person, command_line */
extern const char *const GZD_E_MODE_WHY[];   /* start, person, command_line, time_limit, unlock, writer_failed */
extern const char *const GZD_E_OUTCOME[];    /* ok, failed, refused, ... */
extern const char *const GZD_E_NETWORK[];    /* signet, testnet4, regtest, mainnet */
/* Mirrors of the core's enumerations, by value (index = the C value); kept
 * whole by diag_exec.c's switches (-Wswitch-enum, on every diag_*.c) and
 * check-diag-coverage.py. */
extern const char *const GZD_E_EVENT[];      /* GZ_EVENT_*, and "start" at 0 */
extern const char *const GZD_E_ACTION[];     /* GZ_ACTION_*; 0 unused */
extern const char *const GZD_E_STATUS[];     /* gz_status_t */
extern const char *const GZD_E_CHAIN_KIND[]; /* gz_chain_kind_t; 0 unused */
extern const char *const GZD_E_CHAIN_STATE[]; /* gz_chain_result, dense: gzpc_state_index */
extern const char *const GZD_E_SUBMIT[];     /* ok, refused, failed, storage_broken */
extern const char *const GZD_E_CARRY[];      /* the adapters' immediate outcomes */
extern const char *const GZD_E_DROP[];       /* why an action was not carried out */
extern const char *const GZD_E_GATE[];       /* none, ready, join */
extern const char *const GZD_E_KEY_OP[];     /* pub, secret, host_pub, host_secret, epoch_ok */
extern const char *const GZD_E_PEER_WHY[];   /* gz_peer_why_t, by value */
extern const char *const GZD_E_WALLET_OP[];  /* the nine gz_wallet_port_t functions */
extern const char *const GZD_E_HTTP_CLIENT[]; /* chain, wallet */
extern const char *const GZD_E_HTTP_OP[];     /* the Esplora endpoint templates, then other */
extern const char *const GZD_E_WATCH_OP[];    /* watch_tx, watch_outpoint, unwatch */
extern const char *const GZD_E_REQ_OUTCOME[]; /* queued, no_chain, refused, failed */
/* api.request's route names: "static", "-", then the API's own templates. */
const char *const *gzd_route_names(void);
const char *const *gzd_api_code_names(void);
enum { GZD_SUBMIT_OK, GZD_SUBMIT_REFUSED, GZD_SUBMIT_FAILED, GZD_SUBMIT_STORAGE_BROKEN };
enum { GZD_CARRY_OK, GZD_CARRY_FAILED, GZD_CARRY_BACKLOG_FULL, GZD_CARRY_FIFO_MISMATCH };
enum { GZD_DROP_STORAGE_BROKEN, GZD_DROP_FATAL, GZD_DROP_UNKNOWN_ACTION, GZD_DROP_START_RESEND_COUNTED,
       GZD_DROP_TEST_FAULT, GZD_DROP_TEST_DROP_VIEW };
enum { GZD_KEY_PUB, GZD_KEY_SECRET, GZD_KEY_HOST_PUB, GZD_KEY_HOST_SECRET, GZD_KEY_EPOCH_OK };
enum { GZD_WALLET_PLAN, GZD_WALLET_SIGN_PLAN, GZD_WALLET_ADOPT, GZD_WALLET_RELEASE, GZD_WALLET_SPEND_BACK,
       GZD_WALLET_CAN_PLAN, GZD_WALLET_NOTE_TX, GZD_WALLET_ADOPT_PLAN, GZD_WALLET_FORGET };

/* Indices into GZD_E_MODE_WHY, GZD_E_SOURCE */
enum { GZD_WHY_START, GZD_WHY_PERSON, GZD_WHY_COMMAND_LINE, GZD_WHY_TIME_LIMIT, GZD_WHY_UNLOCK,
       GZD_WHY_WRITER_FAILED };
enum { GZD_SRC_BUILD_DEFAULT, GZD_SRC_PERSON, GZD_SRC_COMMAND_LINE };

#endif
