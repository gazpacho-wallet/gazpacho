/* SPDX-License-Identifier: MIT */
/* The diagnostic trace's table (spec/diagnostics.md 8.2, appendix A). */
#include "diag_types.h"

#include <string.h>

const char *const gzd_component_names[GZD_C__COUNT + 1] = {
    "engine", "runner", "port", "signer", "wallet", "chain", "net",
    "journal", "file", "timer", "program", "api", "watcher", "diag", NULL,
};

const char *const GZD_E_MODE[] = {"off", "on", NULL};
const char *const GZD_E_SOURCE[] = {"build_default", "person", "command_line", NULL};
const char *const GZD_E_MODE_WHY[] = {"start", "person", "command_line", "time_limit", "unlock", "writer_failed",
                                      NULL};
const char *const GZD_E_OUTCOME[] = {"ok", "failed", "refused", "wrong_passphrase", "locked_out", NULL};
const char *const GZD_E_NETWORK[] = {"signet", "testnet4", "regtest", "mainnet", NULL};
const char *const GZD_E_EVENT[] = {"start", "message_received", "timer_fired", "chain", "user_command",
                                   "storage_confirmed", "peer_connected", "peer_disconnected", NULL};
const char *const GZD_E_ACTION[] = {"none", "save", "send", "broadcast", "watch_script", "set_timer", "cancel_timer",
                                    "notify", "watch_tx", "watch_outpoint", "connect", "disconnect", "set_seated",
                                    "unwatch", "broadcast_package", NULL};
const char *const GZD_E_STATUS[] = {"ok", "argument", "no_space", "refused", "failed", "reentrant", "stale_batch",
                                    "unknown_batch", "out_of_order", "corrupt", "waiting", "bug", "version", NULL};
const char *const GZD_E_CHAIN_KIND[] = {"none", "script_spent", "tx_confirmed", "new_tip", "tx_unconfirmed",
                                        "outpoint_spent", "broadcast_result", "watch_synced", "tip_synced",
                                        "watch_failed", "watch_pending", "outpoint_unspent", "spend_one_source", NULL};
const char *const GZD_E_SUBMIT[] = {"ok", "refused", "failed", "storage_broken", NULL};
const char *const GZD_E_CARRY[] = {"ok", "failed", "backlog_full", "fifo_mismatch", NULL};
const char *const GZD_E_DROP[] = {"storage_broken", "fatal", "unknown_action", "start_resend_counted",
                                  "test_fault", "test_drop_view", NULL};
const char *const GZD_E_GATE[] = {"none", "ready", "join", NULL};
const char *const GZD_E_KEY_OP[] = {"pub", "secret", "host_pub", "host_secret", "epoch_ok", NULL};
const char *const GZD_E_WALLET_OP[] = {"plan", "sign_plan", "adopt", "release", "spend_back", "can_plan",
                                       "note_tx", "adopt_plan", "forget", NULL};
static const char *const E_OUTCOME_GIVEN[] = {"given", "none", NULL};
static const char *const E_PURPOSE[] = {"ordinary", "secret", NULL};
static const char *const E_CRYPTO_OP[] = {"sign", "forget", "verify", "point_ok", NULL};
static const char *const E_KEY_ROLE[] = {"host", "lobby", "member", NULL};
static const char *const E_REPLAY[] = {"rewind", "batch", "end", NULL};
static const char *const E_BATCH_OUTCOME[] = {"stored", "failed", NULL};
static const char *const E_KEY_WHAT[] = {"trusted", "foreign_segment_deleted", NULL};
static const char *const E_LEVEL[] = {"redacted", "full", NULL};
static const char *const E_BUILD[] = {"release", "debug", "other", NULL};
static const char *const E_PREV[] = {"clean", "no_stop_entry", "never_unlocked_unwritten", NULL};
static const char *const E_STOP_WHY[] = {"signal", "fatal", "storage", "command", "other", NULL};
static const char *const E_SETTINGS_SCOPE[] = {"diagnostics", "wallet", "chain", "network", "other", NULL};
static const char *const E_FILE_TABLE[] = {"journal", "storage", NULL};
static const char *const E_FILE_CALL[] = {"open", "close", "read", "pread", "write", "pwrite", "sync", "fsync",
                                          "sync_dir", "truncate", "ftruncate", "size", "lock", "link", "rename",
                                          "unlink", "pread_device", "random", NULL};
static const char *const E_FILE_CLASS[] = {
    "key_file", "journal", "journal_tmp", "journal_lock", "mark", "guard", "starts", "attempts", "setup_marker",
    "change_mark", "receive_mark", "watch_bundle", "watch_penalties", "watch_log", "socket_token", "folder_lock",
    "folder", "device", "backup", "backup_staged", "restore_marker", "diag_key", "diag_run", "other", NULL};
static const char *const E_FILE_OUTCOME[] = {"ok", "failed", NULL};
static const char *const E_ERRNO[] = {"EIO", "ENOSPC", "ENOENT", "EEXIST", "EACCES", "EPERM", "EAGAIN", "EINTR",
                                      "EBADF", "EROFS", "EDQUOT", "EINVAL", "ENOTEMPTY", "other", NULL};
static const char *const E_WITHIN[] = {"batch", "start", NULL};
static const char *const E_NET_SEND[] = {"queued", "sent", "no_link", "too_large", "reserved_kind", "failed", NULL};
static const char *const E_NET_RECV[] = {"delivered", "refused", "duplicate", "unknown_kind", "too_large",
                                         "bad_envelope", NULL};
static const char *const E_NET_RECV_WHY[] = {"closing", "test_drop", "start_queue_full", "closed_during_start",
                                             "envelope_refused", "envelope_ignored", NULL};
static const char *const E_FRAME_DIR[] = {"out", "in", NULL};
static const char *const E_FRAME_OUTCOME[] = {"queued", "queue_full", "accepted", "refused", "ignored",
                                              "counted_only", NULL};
/* gz_peer_why_t, by value (ports/net/peers.h; diag_net.c asserts the count). */
const char *const GZD_E_PEER_WHY[] = {"none", "lost", "refused", "timeout_connect", "timeout_handshake",
                                      "timeout_pong", "timeout_message", "timeout_send", "handshake", "not_member",
                                      "init", "protocol", "peer_error", "crypto", "socket", "address", "local",
                                      "evicted", "full", "replaced", "send_refused", "closed_local", NULL};
static const char *const E_LINK_EVENT[] = {"connect_asked", "connecting", "handshake_ok", "handshake_failed",
                                           "init_ok", "init_refused", "ping_late", "closed", "seated",
                                           "unseated", NULL};
static const char *const E_SETTINGS_FIELD[] = {"mode", "until", "cap_bytes", "keep_days", "other", NULL};

#define N(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))
#define F(name, kind) {name, kind, 0, NULL}
#define FO(name, kind) {name, kind, 1, NULL}
#define FE(name, list) {name, GZD_K_ENUM, 0, list}
#define FEO(name, list) {name, GZD_K_ENUM, 1, list}

static const gzd_field_t F_DIAG_MODE[] = {
    FE("mode", GZD_E_MODE), FEO("source", GZD_E_SOURCE), FE("why", GZD_E_MODE_WHY), FO("until_ms", GZD_K_WALL_MS),
};
static const gzd_field_t F_DIAG_DROPPED[] = {
    F("count", GZD_K_U64), F("first", GZD_K_U64), F("last", GZD_K_U64), F("held_lost", GZD_K_U64),
};
static const gzd_field_t F_DIAG_KEY[] = {FE("what", E_KEY_WHAT), F("count", GZD_K_U64)};
static const gzd_field_t F_DIAG_EXPORT[] = {
    FE("level", E_LEVEL), F("entries", GZD_K_U64), F("from_ms", GZD_K_WALL_MS), F("to_ms", GZD_K_WALL_MS),
};
static const gzd_field_t F_PROGRAM_START[] = {
    FE("build_type", E_BUILD), F("test_build", GZD_K_BOOL), F("sanitizer", GZD_K_BOOL),
    F("diag_default_on", GZD_K_BOOL), FE("network", GZD_E_NETWORK), F("role", GZD_K_U64),
    F("data_folder_id", GZD_K_DIGEST8),
};
static const gzd_field_t F_PROGRAM_PREVIOUS_RUN[] = {FE("ended", E_PREV), F("run_id", GZD_K_DIGEST8)};
static const gzd_field_t F_PROGRAM_STOP[] = {FE("why", E_STOP_WHY), F("uptime_ms", GZD_K_MS)};
static const gzd_field_t F_PROGRAM_LOCK[] = {FE("outcome", GZD_E_OUTCOME), FO("derive_ms", GZD_K_MS)};
static const gzd_field_t F_PROGRAM_SETTINGS[] = {
    FE("scope", E_SETTINGS_SCOPE), FE("field", E_SETTINGS_FIELD), FO("old", GZD_K_U64), FO("new", GZD_K_U64),
    FO("changed", GZD_K_BOOL),
};
static const gzd_field_t F_PROGRAM_COUNTERS[] = {
    F("random_draws", GZD_K_U64), F("clock_reads", GZD_K_U64), F("ring_dropped", GZD_K_U64),
};
static const gzd_field_t F_ENGINE_STEP_BEGIN[] = {
    FE("event", GZD_E_EVENT), FO("sub", GZD_K_U64), FEO("chain_kind", GZD_E_CHAIN_KIND), FO("peer", GZD_K_PEER_ID),
};
static const gzd_field_t F_ENGINE_STEP_END[] = {
    F("step", GZD_K_U64), FE("status", GZD_E_STATUS), F("actions", GZD_K_U64), F("step_us", GZD_K_US),
    FE("gate", GZD_E_GATE),
};
static const gzd_field_t F_ENGINE_ACTION[] = {
    F("index", GZD_K_U64), FE("action", GZD_E_ACTION),
    /* by kind */
    FO("batch_incarnation", GZD_K_U64), FO("batch_sequence", GZD_K_U64), FO("records", GZD_K_U64),
    FO("record_types", GZD_K_LIST_U32), FO("peer", GZD_K_PEER_ID), FO("kind", GZD_K_U64), FO("size", GZD_K_SIZE),
    FO("txid", GZD_K_TXID), FO("parent_size", GZD_K_SIZE), FO("timer", GZD_K_U64), FO("delay_ms", GZD_K_MS),
    FO("outpoint", GZD_K_OUTPOINT), FO("depth", GZD_K_U64), FO("gen", GZD_K_U64), FO("is_tx", GZD_K_BOOL),
    FO("code", GZD_K_U64), FO("key_epoch", GZD_K_U64), FO("key_index", GZD_K_U64), FO("seated", GZD_K_BOOL),
};
static const gzd_field_t F_ENGINE_ERROR[] = {F("area", GZD_K_U64), FE("status", GZD_E_STATUS), F("fatal", GZD_K_BOOL)};
static const gzd_field_t F_RUNNER_SUBMIT[] = {
    F("step", GZD_K_U64), FE("outcome", GZD_E_SUBMIT), F("passed", GZD_K_U64), F("held", GZD_K_U64),
};
static const gzd_field_t F_RUNNER_CARRY[] = {
    F("action", GZD_K_U64), FE("kind", GZD_E_ACTION), FO("after", GZD_K_U64), FE("outcome", GZD_E_CARRY),
};
static const gzd_field_t F_RUNNER_DROP[] = {F("action", GZD_K_U64), FE("kind", GZD_E_ACTION), FE("why", GZD_E_DROP)};
static const gzd_field_t F_JOURNAL_BATCH[] = {
    F("batch_incarnation", GZD_K_U64), F("batch_sequence", GZD_K_U64), F("records", GZD_K_U64),
    F("record_types", GZD_K_LIST_U32), F("bytes", GZD_K_SIZE), FE("outcome", E_BATCH_OUTCOME), F("append_us", GZD_K_US),
};
static const gzd_field_t F_JOURNAL_CONFIRM[] = {
    F("batch_incarnation", GZD_K_U64), F("batch_sequence", GZD_K_U64), F("released", GZD_K_U64),
};
/* B14: the start; start_rule is what the start counter said (executor.c's counter_name) */
static const char *const E_START_RULE[] = {"found", "created", "setup_interrupted", "missing", NULL};
static const gzd_field_t F_JOURNAL_START[] = {
    F("incarnation", GZD_K_U64), F("torn_tail_cut_bytes", GZD_K_SIZE), F("restore_marker", GZD_K_BOOL),
    FE("start_rule", E_START_RULE),
};
static const gzd_field_t F_JOURNAL_REPLAY[] = {
    F("pass", GZD_K_U64), FE("event", E_REPLAY), FO("batch_incarnation", GZD_K_U64), FO("batch_sequence", GZD_K_U64),
    FO("records", GZD_K_U64), FO("record_types", GZD_K_LIST_U32), FO("batches", GZD_K_U64),
};
static const gzd_field_t F_TIMER[] = {
    F("timer", GZD_K_U64), FO("delay_ms", GZD_K_MS), FO("due_mono_ms", GZD_K_MS), FO("late_ms", GZD_K_MS),
    FO("replaced", GZD_K_BOOL),
};
static const gzd_field_t F_PORT_RANDOM[] = {FE("purpose", E_PURPOSE), F("len", GZD_K_U64)};
static const gzd_field_t F_PORT_CLOCK[] = {
    F("now_calls", GZD_K_U64), F("mono_calls", GZD_K_U64), FO("now_first_ms", GZD_K_WALL_MS),
    FO("now_last_ms", GZD_K_WALL_MS), FO("mono_first_ms", GZD_K_MS), FO("mono_last_ms", GZD_K_MS),
};
static const gzd_field_t F_SIGNER_KEY[] = {
    FE("op", GZD_E_KEY_OP), FO("epoch", GZD_K_U64), FO("index", GZD_K_U64), FE("outcome", E_OUTCOME_GIVEN),
};
static const gzd_field_t F_SIGNER_CRYPTO[] = {
    FE("op", E_CRYPTO_OP), FEO("key_role", E_KEY_ROLE), FO("epoch", GZD_K_U64), FO("index", GZD_K_U64),
    FE("outcome", GZD_E_OUTCOME),
};
static const gzd_field_t F_SIGNER_VERIFY[] = {
    F("verify_ok", GZD_K_U64), F("verify_failed", GZD_K_U64), F("point_ok", GZD_K_U64), F("point_bad", GZD_K_U64),
};
static const gzd_field_t F_SIGNER_TREE[] = {
    F("point_valid_calls", GZD_K_U64), F("verify_ok", GZD_K_U64), F("verify_failed", GZD_K_U64),
    F("agg_tweak_calls", GZD_K_U64), F("agg_tweak_failed", GZD_K_U64),
};
static const gzd_field_t F_SIGNER_TREE_IMPORT[] = {FE("outcome", GZD_E_OUTCOME)};
static const gzd_field_t F_WALLET_CALL[] = {
    FE("op", GZD_E_WALLET_OP), FO("amount_sat", GZD_K_SAT), FO("feerate_sat_per_kvb", GZD_K_FEE),
    FO("txid", GZD_K_TXID), FO("index", GZD_K_U64), FO("fee_sat", GZD_K_FEE), FO("must_spend", GZD_K_OUTPOINT),
    FO("n_inputs", GZD_K_U64), F("outcome", GZD_K_I64), FO("have_sat", GZD_K_SAT), FO("n_coins", GZD_K_U64),
    F("us", GZD_K_US),
};
#ifdef GZP_TEST_BUILD
static const gzd_field_t F_TEST_PLANTED[] = {F("hex", GZD_K_TXID), F("number", GZD_K_U64)};
static const gzd_field_t F_TEST_KINDS[] = {
    F("u", GZD_K_U64), F("i", GZD_K_I64), F("b", GZD_K_BOOL), FE("e", GZD_E_MODE), F("sat", GZD_K_SAT),
    F("msat", GZD_K_MSAT), F("height", GZD_K_HEIGHT), F("wall_ms", GZD_K_WALL_MS), F("ms", GZD_K_MS),
    F("us", GZD_K_US), F("size", GZD_K_SIZE), F("fee_sat", GZD_K_FEE), F("factory_id", GZD_K_LOCAL_ID),
    F("txid", GZD_K_TXID), F("outpoint", GZD_K_OUTPOINT), F("hash", GZD_K_BLOCK_HASH), FO("script", GZD_K_SCRIPT),
    F("peer", GZD_K_PEER_ID), F("digest", GZD_K_DIGEST8), F("digests", GZD_K_LIST_DIGEST8),
    F("types", GZD_K_LIST_U32),
};
#endif

static const gzd_field_t F_FILE_OP[] = {
    FE("table", E_FILE_TABLE), FE("call", E_FILE_CALL), FE("file", E_FILE_CLASS), FO("bytes", GZD_K_SIZE),
    FE("outcome", E_FILE_OUTCOME), FEO("errno_name", E_ERRNO), F("us", GZD_K_US),
};
static const gzd_field_t F_NET_SEND[] = {
    FO("peer", GZD_K_PEER_ID), F("kind", GZD_K_U64), F("size", GZD_K_SIZE), FE("outcome", E_NET_SEND),
    FO("raw", GZD_K_BOOL), FO("frame_digests", GZD_K_LIST_DIGEST8),
};
static const gzd_field_t F_NET_RECV[] = {
    FO("peer", GZD_K_PEER_ID), FO("kind", GZD_K_U64), F("size", GZD_K_SIZE), FE("outcome", E_NET_RECV),
    FEO("why", E_NET_RECV_WHY), FO("frame_digests", GZD_K_LIST_DIGEST8),
};
static const gzd_field_t F_NET_FRAME_OWN[] = {
    FO("peer", GZD_K_PEER_ID), FE("dir", E_FRAME_DIR), F("msg_type", GZD_K_U64), F("size", GZD_K_SIZE),
    F("msg_digest", GZD_K_DIGEST8), FE("outcome", E_FRAME_OUTCOME), FEO("why", GZD_E_PEER_WHY),
};
static const gzd_field_t F_NET_LINK[] = {
    FO("peer", GZD_K_PEER_ID), FE("event", E_LINK_EVENT), FO("outbound", GZD_K_BOOL), FO("key_epoch", GZD_K_U64),
    FO("key_index", GZD_K_U64), FEO("why", GZD_E_PEER_WHY), FO("latency_ms", GZD_K_MS),
};
/* B16, B17, B19 (chain.*, api.request): one block. */
const char *const GZD_E_HTTP_CLIENT[] = {"chain", "wallet", NULL};
const char *const GZD_E_HTTP_OP[] = {"tip_height", "tip_hash", "block_header", "block_txids", "tx_status", "tx_hex",
                                     "outspend", "post_tx", "post_package", "fee_estimates", "address_utxo",
                                     "scripthash_txs", "other", NULL};
static const char *const E_HTTP_RESULT[] = {"ok", "connect", "timeout", "too_large", "failed", NULL};
const char *const GZD_E_WATCH_OP[] = {"watch_tx", "watch_outpoint", "unwatch", NULL};
const char *const GZD_E_REQ_OUTCOME[] = {"queued", "no_chain", "refused", "failed", NULL};
/* gz_chain_result by gzpc_state_index (diag_chain.c), gz_chain_result_name's words with "_". */
const char *const GZD_E_CHAIN_STATE[] = {"ok", "not_found", "rejected", "unreachable", "malformed", "too_large",
                                         "bad_proof", "wrong_network", "unsupported", "servers_disagree",
                                         "no_quorum", "server_lagging", "invalid_argument", "no_memory",
                                         "unknown", "needs_other_source", NULL};
static const char *const E_BROADCAST_OUTCOME[] = {"none", "accepted", "refused", "unreachable", NULL};
static const char *const E_HTTP_METHOD[] = {"other", "GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS", NULL};
static const char *const E_VIA[] = {"http", "socket", NULL};
static const char *const E_PEER_CHECK[] = {"unavailable", "same_user", "other_user", NULL};
/* The API's route templates, filled from the server's own table at load
 * (gz_api_route_info), with "static" and "-": generated, never hand-kept. */
#define GZD_ROUTES_MAX 512
static const char *E_ROUTE[GZD_ROUTES_MAX + 3];
int gz_api_route_count(void);
int gz_api_route_info(int i, int *method, const char **pattern, const char **release);
__attribute__((constructor)) static void routes_init(void)
{
    size_t n = 0;
    E_ROUTE[n++] = "static";
    E_ROUTE[n++] = "-";
    for (int i = 0; i < gz_api_route_count() && n < GZD_ROUTES_MAX + 2; i++) {
        int m;
        const char *p, *rel;
        size_t k;
        if (gz_api_route_info(i, &m, &p, &rel) != 0)
            continue;
        for (k = 0; k < n && strcmp(E_ROUTE[k], p); k++)
            ;
        if (k == n)
            E_ROUTE[n++] = p;
    }
    E_ROUTE[n] = NULL;
}
const char *const *gzd_route_names(void) { return E_ROUTE; }
/* The API's error codes, from its own table (gz_api_error_code), with "other" at 0. */
#define GZD_CODES_MAX 256
static const char *E_API_CODE[GZD_CODES_MAX + 2];
int gz_api_error_count(void);
const char *gz_api_error_code(int i);
__attribute__((constructor)) static void codes_init(void)
{
    size_t n = 0;
    E_API_CODE[n++] = "other";
    for (int i = 0; i < gz_api_error_count() && n < GZD_CODES_MAX + 1; i++)
        if (gz_api_error_code(i))
            E_API_CODE[n++] = gz_api_error_code(i);
    E_API_CODE[n] = NULL;
}
const char *const *gzd_api_code_names(void) { return E_API_CODE; }
static const gzd_field_t F_CHAIN_HTTP[] = {
    FE("client", GZD_E_HTTP_CLIENT), FE("op", GZD_E_HTTP_OP), FE("result", E_HTTP_RESULT), FO("http", GZD_K_U64),
    F("latency_ms", GZD_K_MS), FO("size", GZD_K_SIZE), FO("server", GZD_K_U64), F("call", GZD_K_U64),
    FO("subject_txid", GZD_K_TXID), FO("subject_outpoint", GZD_K_OUTPOINT), FO("subject_height", GZD_K_HEIGHT),
};
static const gzd_field_t F_CHAIN_WATCH[] = {
    FE("op", GZD_E_WATCH_OP), FO("txid", GZD_K_TXID), FO("outpoint", GZD_K_OUTPOINT), FO("depth", GZD_K_U64),
    FO("gen", GZD_K_U64), FE("outcome", GZD_E_REQ_OUTCOME),
};
static const gzd_field_t F_CHAIN_BROADCAST[] = {
    FO("txid", GZD_K_TXID), FO("child_txid", GZD_K_TXID), FO("size", GZD_K_SIZE), FO("vsize", GZD_K_U64),
    FE("outcome", GZD_E_REQ_OUTCOME),
};
static const gzd_field_t F_CHAIN_REPORT[] = {
    FE("report", GZD_E_CHAIN_KIND), FO("txid", GZD_K_TXID), FO("outpoint", GZD_K_OUTPOINT),
    FO("confirmations", GZD_K_U64), FO("height", GZD_K_HEIGHT), FO("hash", GZD_K_BLOCK_HASH),
    FO("gen", GZD_K_U64), FEO("broadcast", E_BROADCAST_OUTCOME), FO("spent_by", GZD_K_TXID),
};
static const gzd_field_t F_CHAIN_TIP[] = {
    F("height", GZD_K_HEIGHT), FO("hash", GZD_K_BLOCK_HASH), FO("servers_agreeing", GZD_K_U64),
    FO("operators", GZD_K_U64), FE("state", GZD_E_CHAIN_STATE),
};
static const gzd_field_t F_CHAIN_REORG[] = {
    F("from_height", GZD_K_HEIGHT), F("from_hash", GZD_K_BLOCK_HASH), F("to_height", GZD_K_HEIGHT),
    F("to_hash", GZD_K_BLOCK_HASH), F("depth", GZD_K_U64),
};
static const gzd_field_t F_API_REQUEST[] = {
    FE("method", E_HTTP_METHOD), {"route", GZD_K_ENUM, 0, E_ROUTE}, F("status", GZD_K_U64),
    F("duration_ms", GZD_K_MS), FO("session", GZD_K_U64), F("fresh_sign_in", GZD_K_BOOL), FE("via", E_VIA),
    FE("peer_check", E_PEER_CHECK), FO("step", GZD_K_U64), {"code", GZD_K_ENUM, 1, E_API_CODE},
    FO("id", GZD_K_U64), FO("id2", GZD_K_U64),
};
/* calls, counts and us are parallel lists, one item per call made. */
static const gzd_field_t F_FILE_SUMMARY[] = {
    FE("within_kind", E_WITHIN), F("within", GZD_K_U64), F("calls", GZD_K_LIST_U32), F("counts", GZD_K_LIST_U32),
    F("us", GZD_K_LIST_U32), F("bytes", GZD_K_SIZE),
};

const gzd_type_info_t gzd_types[GZD_T__COUNT] = {
    [GZD_T_DIAG_MODE] = {"diag.mode", GZD_C_DIAG, N(F_DIAG_MODE), F_DIAG_MODE},
    [GZD_T_DIAG_DROPPED] = {"diag.dropped", GZD_C_DIAG, N(F_DIAG_DROPPED), F_DIAG_DROPPED},
    [GZD_T_DIAG_KEY] = {"diag.key", GZD_C_DIAG, N(F_DIAG_KEY), F_DIAG_KEY},
    [GZD_T_DIAG_EXPORT] = {"diag.export", GZD_C_DIAG, N(F_DIAG_EXPORT), F_DIAG_EXPORT},
    [GZD_T_PROGRAM_START] = {"program.start", GZD_C_PROGRAM, N(F_PROGRAM_START), F_PROGRAM_START},
    [GZD_T_PROGRAM_PREVIOUS_RUN] = {"program.previous_run", GZD_C_PROGRAM, N(F_PROGRAM_PREVIOUS_RUN),
                                    F_PROGRAM_PREVIOUS_RUN},
    [GZD_T_PROGRAM_STOP] = {"program.stop", GZD_C_PROGRAM, N(F_PROGRAM_STOP), F_PROGRAM_STOP},
    [GZD_T_PROGRAM_LOCK] = {"program.lock", GZD_C_PROGRAM, N(F_PROGRAM_LOCK), F_PROGRAM_LOCK},
    [GZD_T_PROGRAM_UNLOCK] = {"program.unlock", GZD_C_PROGRAM, N(F_PROGRAM_LOCK), F_PROGRAM_LOCK},
    [GZD_T_PROGRAM_SETTINGS] = {"program.settings", GZD_C_PROGRAM, N(F_PROGRAM_SETTINGS), F_PROGRAM_SETTINGS},
    [GZD_T_PROGRAM_COUNTERS] = {"program.counters", GZD_C_PROGRAM, N(F_PROGRAM_COUNTERS), F_PROGRAM_COUNTERS},
    [GZD_T_ENGINE_STEP_BEGIN] = {"engine.step_begin", GZD_C_ENGINE, N(F_ENGINE_STEP_BEGIN), F_ENGINE_STEP_BEGIN},
    [GZD_T_ENGINE_STEP_END] = {"engine.step_end", GZD_C_ENGINE, N(F_ENGINE_STEP_END), F_ENGINE_STEP_END},
    [GZD_T_ENGINE_ACTION] = {"engine.action", GZD_C_ENGINE, N(F_ENGINE_ACTION), F_ENGINE_ACTION},
    [GZD_T_ENGINE_ERROR] = {"engine.error", GZD_C_ENGINE, N(F_ENGINE_ERROR), F_ENGINE_ERROR},
    [GZD_T_RUNNER_SUBMIT] = {"runner.submit", GZD_C_RUNNER, N(F_RUNNER_SUBMIT), F_RUNNER_SUBMIT},
    [GZD_T_RUNNER_CARRY] = {"runner.carry", GZD_C_RUNNER, N(F_RUNNER_CARRY), F_RUNNER_CARRY},
    [GZD_T_RUNNER_DROP] = {"runner.drop", GZD_C_RUNNER, N(F_RUNNER_DROP), F_RUNNER_DROP},
    [GZD_T_JOURNAL_BATCH] = {"journal.batch", GZD_C_JOURNAL, N(F_JOURNAL_BATCH), F_JOURNAL_BATCH},
    [GZD_T_JOURNAL_CONFIRM] = {"journal.confirm", GZD_C_JOURNAL, N(F_JOURNAL_CONFIRM), F_JOURNAL_CONFIRM},
    [GZD_T_JOURNAL_REPLAY] = {"journal.replay", GZD_C_JOURNAL, N(F_JOURNAL_REPLAY), F_JOURNAL_REPLAY},
    [GZD_T_JOURNAL_START] = {"journal.start", GZD_C_JOURNAL, N(F_JOURNAL_START), F_JOURNAL_START},
    [GZD_T_TIMER_SET] = {"timer.set", GZD_C_TIMER, N(F_TIMER), F_TIMER},
    [GZD_T_TIMER_CANCEL] = {"timer.cancel", GZD_C_TIMER, N(F_TIMER), F_TIMER},
    [GZD_T_TIMER_FIRE] = {"timer.fire", GZD_C_TIMER, N(F_TIMER), F_TIMER},
    [GZD_T_PORT_RANDOM] = {"port.random", GZD_C_PORT, N(F_PORT_RANDOM), F_PORT_RANDOM},
    [GZD_T_PORT_CLOCK] = {"port.clock", GZD_C_PORT, N(F_PORT_CLOCK), F_PORT_CLOCK},
    [GZD_T_SIGNER_KEY] = {"signer.key", GZD_C_SIGNER, N(F_SIGNER_KEY), F_SIGNER_KEY},
    [GZD_T_SIGNER_CRYPTO] = {"signer.crypto", GZD_C_SIGNER, N(F_SIGNER_CRYPTO), F_SIGNER_CRYPTO},
    [GZD_T_SIGNER_VERIFY] = {"signer.verify", GZD_C_SIGNER, N(F_SIGNER_VERIFY), F_SIGNER_VERIFY},
    [GZD_T_SIGNER_TREE] = {"signer.tree", GZD_C_SIGNER, N(F_SIGNER_TREE), F_SIGNER_TREE},
    [GZD_T_SIGNER_TREE_IMPORT] = {"signer.tree_import", GZD_C_SIGNER, N(F_SIGNER_TREE_IMPORT), F_SIGNER_TREE_IMPORT},
    [GZD_T_WALLET_CALL] = {"wallet.call", GZD_C_WALLET, N(F_WALLET_CALL), F_WALLET_CALL},
    [GZD_T_FILE_OP] = {"file.op", GZD_C_FILE, N(F_FILE_OP), F_FILE_OP},
    [GZD_T_FILE_SUMMARY] = {"file.summary", GZD_C_FILE, N(F_FILE_SUMMARY), F_FILE_SUMMARY},
    [GZD_T_NET_SEND] = {"net.send", GZD_C_NET, N(F_NET_SEND), F_NET_SEND},
    [GZD_T_NET_RECV] = {"net.recv", GZD_C_NET, N(F_NET_RECV), F_NET_RECV},
    [GZD_T_NET_FRAME_OWN] = {"net.frame_own", GZD_C_NET, N(F_NET_FRAME_OWN), F_NET_FRAME_OWN},
    [GZD_T_NET_LINK] = {"net.link", GZD_C_NET, N(F_NET_LINK), F_NET_LINK},
    [GZD_T_CHAIN_HTTP] = {"chain.http", GZD_C_CHAIN, N(F_CHAIN_HTTP), F_CHAIN_HTTP},
    [GZD_T_CHAIN_WATCH] = {"chain.watch", GZD_C_CHAIN, N(F_CHAIN_WATCH), F_CHAIN_WATCH},
    [GZD_T_CHAIN_BROADCAST] = {"chain.broadcast", GZD_C_CHAIN, N(F_CHAIN_BROADCAST), F_CHAIN_BROADCAST},
    [GZD_T_CHAIN_REPORT] = {"chain.report", GZD_C_CHAIN, N(F_CHAIN_REPORT), F_CHAIN_REPORT},
    [GZD_T_CHAIN_TIP] = {"chain.tip", GZD_C_CHAIN, N(F_CHAIN_TIP), F_CHAIN_TIP},
    [GZD_T_CHAIN_REORG] = {"chain.reorg", GZD_C_CHAIN, N(F_CHAIN_REORG), F_CHAIN_REORG},
    [GZD_T_API_REQUEST] = {"api.request", GZD_C_API, N(F_API_REQUEST), F_API_REQUEST},
#ifdef GZP_TEST_BUILD
    [GZD_T_TEST_PLANTED] = {"test.planted", GZD_C_DIAG, N(F_TEST_PLANTED), F_TEST_PLANTED},
    [GZD_T_TEST_KINDS] = {"test.kinds", GZD_C_DIAG, N(F_TEST_KINDS), F_TEST_KINDS},
#endif
};

int gzd_enum_index(const char *const *names, const char *name, size_t len)
{
    for (int i = 0; names && names[i]; i++)
        if (strlen(names[i]) == len && memcmp(names[i], name, len) == 0)
            return i;
    return -1;
}
