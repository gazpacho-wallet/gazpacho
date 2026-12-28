/*
 * The comparing backend: a gz_chain that wraps several gz_chain backends,
 * asks all of them every question, and answers only when they agree.
 *
 * What it does NOT do: it does not make anything true. It reports that
 * servers run by different operators said the same thing. If they are all
 * wrong, lying together, or secretly one operator, it reports their common
 * answer. Fee estimates are never an agreed fact at all (see below).
 *
 * Who counts
 * ----------
 * - A server is used only after its block 0 has been seen to be the genesis
 *   block of the configured network. A server on another chain answers
 *   GZ_CHAIN_WRONG_NETWORK to everything and is never sent a broadcast.
 * - The same server cannot be given twice: creation refuses two handles to
 *   one backend, two backends with the same address, and two backends on the
 *   same host. Hosts are compared in the canonical form of
 *   gz_host_normalise, so "mempool.space." is "mempool.space".
 * - The quorum counts OPERATORS, not servers. Two servers of one operator
 *   (as named by gz_chain_describe) count once.
 *
 * Verdicts
 * --------
 * A server's reply is "usable" when it is GZ_CHAIN_OK or, for calls where a
 * clean "no" is meaningful, GZ_CHAIN_NOT_FOUND. Anything else (unreachable,
 * malformed, too large, wrong network) counts as no reply from that server.
 *
 *  - Usable replies from fewer operators than the quorum (default and
 *    minimum 2): GZ_CHAIN_NO_QUORUM; or, if every server failed in the same
 *    way, that failure code, so the caller can tell why.
 *  - Usable replies that contradict each other about confirmed data:
 *    GZ_CHAIN_DISAGREE, even if a majority agrees. There is no vote.
 *  - The same contradiction is GZ_CHAIN_LAG instead only when it has the
 *    shape of a server being behind, all of:
 *      . the disputed item (a block, a confirmation, a confirmed spend, a
 *        confirmed output) lies at a height ABOVE the tip of every server
 *        that lacks it, and at or below the tip of every server that has it
 *        (for an output that one server no longer lists: that server shows
 *        it spent in a block above the tip of the server that lists it);
 *      . the tips lie on one chain and differ by at most tip_slack, which is
 *        at most GZ_MULTI_LAG_MAX_BLOCKS;
 *      . lag has not been seen continuously for more than
 *        GZ_MULTI_LAG_MAX_MS (by the configured clock). The period ends when
 *        a call sees every server at the same tip.
 *    Anything at or below the lower server's tip that servers disagree
 *    about is GZ_CHAIN_DISAGREE: a server cannot turn a contradiction into
 *    lag by naming the block before the honest server's tip.
 *  - Otherwise GZ_CHAIN_OK (or GZ_CHAIN_NOT_FOUND) with the common answer.
 *
 * Unconfirmed data (mempool contents) differs between honest servers all the
 * time and anyone can put a transaction in one server's mempool. So a
 * difference that is only about unconfirmed things never blocks the answer:
 * the agreed, confirmed part is returned and a flag says the rest differs.
 *
 * Per call:
 *  - tip: the reported tips may differ in height by at most tip_slack
 *    (default 3). The answer is the lowest reported tip, and every server
 *    that reported a higher tip is asked for its block hash at that lower
 *    height, which must match exactly. Same height with different hashes
 *    disagrees. More than tip_slack apart disagrees.
 *  - block_hash, block_header, block_summary, merkle_proof: every field
 *    identical. One server having it and another not: LAG if it has the lag
 *    shape above (the block's height; for a proof, the proof's height),
 *    else DISAGREE.
 *  - tx_status: all confirmed: same height and block hash required; the
 *    claimed confirmation count returned is the lowest (still a claim).
 *    None confirmed: OK; the state is "mempool" or "unknown" if all say so,
 *    else "unknown" with unconfirmed_differs set. Some confirmed and some
 *    not: LAG if it has the lag shape, else DISAGREE.
 *  - outspend: the same pattern. A confirmed spend must be reported
 *    identically by all. No confirmed spend: OK; "not spent", or the
 *    unconfirmed spend if all report the same one, else "not spent" with
 *    unconfirmed_differs set (the report shows who claims what). A confirmed
 *    spend on some servers only: LAG or DISAGREE.
 *  - script_outputs: the confirmed outputs must be identical on all servers,
 *    else LAG or DISAGREE. The answer is those plus the unconfirmed outputs
 *    every server lists; unconfirmed_differs is set when any server's list
 *    is not exactly the answer. A list naming one outpoint twice counts as
 *    a malformed reply.
 *  - raw_tx: the same transaction. Each server's bytes must hash to the
 *    txid asked for, and the txid covers every byte but the witness, so the
 *    servers agree when their txids do: two valid witnesses for one
 *    transaction (another wtxid, which its maker can produce at will and give
 *    each server its own) are agreement, not DISAGREE (C-2). The bytes
 *    handed over are one server's, whole; nothing in the port reads a
 *    witness. Witness bytes are never authenticated, by one server or by
 *    this backend: a caller that reads a witness (a preimage, a signature)
 *    must verify it against the spent output's script itself, or must not
 *    use it. A transaction one server has and another lacks is DISAGREE
 *    (it has no height to judge lag by).
 *  - broadcast: sent to every server on the right network; GZ_CHAIN_OK if at
 *    least one accepts (or already has it). Every server's result is in the
 *    report. Accepted is not the same as relayed: follow up with tx_status.
 *  - broadcast_package: the same, for a parent and its child. The report's
 *    `package` flag is set and each answer's `package` holds that server's
 *    whole result (pair, parent, child); the union's broadcast member holds
 *    the child's, as for a single transaction. GZ_CHAIN_UNSUPPORTED only when
 *    every server asked has no package endpoint.
 *  - fee_estimates: opinions, not facts. At least a quorum of operators must
 *    answer the call. The result has an entry for each target any of them
 *    lists. A server ANSWERS FOR a target T with its estimate for the
 *    highest target it lists that is not above T (T itself or a faster
 *    target, so never a lower rate than T needs); a server that lists
 *    nothing at or below T does not answer for T. For each T, only the
 *    servers answering for T count: fewer than a quorum of operators and T
 *    is left out; otherwise the entry is the LOWEST rate they give, cut at
 *    fee_ceiling_sat_per_kvb, so no single server can raise what the user
 *    pays. If for any T the highest of those rates is more than
 *    fee_disagree_factor times the lowest plus
 *    fee_disagree_slack_sat_per_kvb, the call returns GZ_CHAIN_DISAGREE.
 *    So a single server can lower a target's rate only to about
 *    1/fee_disagree_factor of what the others give FOR THAT TARGET, less
 *    the slack: leaving targets out removes it from the targets it left
 *    out, it does not let its other estimates stand in for them. At most
 *    GZ_FEE_MAX_TARGETS targets are kept (the lowest). On test networks
 *    gz_chain_choose_fee_rate ignores estimates altogether.
 */
#ifndef GAZPACHO_CHAIN_MULTI_H
#define GAZPACHO_CHAIN_MULTI_H

#include "gazpacho/chain.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_MULTI_MAX_SERVERS 8

/* The limits on lag (see "Verdicts" above). A difference counts as lag only
 * while the servers' tips are at most GZ_MULTI_LAG_MAX_BLOCKS apart, and
 * only until lag has been seen continuously for GZ_MULTI_LAG_MAX_MS,
 * whichever limit is reached first; beyond either it is GZ_CHAIN_DISAGREE. */
#define GZ_MULTI_LAG_MAX_BLOCKS 3u
#define GZ_MULTI_LAG_MAX_MS (30u * 60u * 1000u)

/* What one server may be believed for alone (gz_multi_config.alone). */
#define GZ_MULTI_ALONE_NOTHING 0u
#define GZ_MULTI_ALONE_INCLUSION 1u

typedef struct gz_multi_config {
  /* The network every server must be on. Required. */
  gz_network network;
  /* Independent operators that must give a usable reply. At least 2. */
  uint32_t quorum;
  /* Largest tip height difference still treated as one chain (for the tip
   * and for lag). 0..GZ_MULTI_LAG_MAX_BLOCKS; default the maximum. */
  uint32_t tip_slack;
  /* The clock lag is timed by: milliseconds, never going backwards (the
   * transport's now_ms fits). Required. */
  uint64_t (*now_ms)(void *clock_ctx);
  void *clock_ctx;
  /* Most outputs kept per server for script_outputs. 1..4096. */
  size_t max_outputs;
  /* Combined fee estimates are cut at this rate. Supplied by the caller;
   * 1..GZ_FEE_MAX_SAT_PER_KVB. */
  uint64_t fee_ceiling_sat_per_kvb;
  /* See fee_estimates above. Factor 1..100. */
  uint32_t fee_disagree_factor;
  uint64_t fee_disagree_slack_sat_per_kvb;
  /* An operator is ABSENT from a call when every one of its servers
   * answered GZ_CHAIN_UNREACHABLE or GZ_CHAIN_NEEDS_OTHER_SOURCE (a pruned
   * node's old block). Nothing else makes it absent: a malformed reply, a bad
   * proof, another network or a reply too large still leave the call without
   * a quorum. The quorum is NEVER lowered by itself (fix round 1 of
   * D-chainwire-3: no automatic drop). When the servers that answered come
   * from fewer operators than the quorum and every other operator is absent,
   * the call returns GZ_CHAIN_NEEDS_OTHER_SOURCE ("waiting": the report's
   * `waiting` is set), never an answer, unless one of the two rules below
   * lets it stand:
   *
   *  - `accepted`, when set and it returns true, lets the servers that
   *    answered stand for the quorum (report `quorum_lowered`). It is told
   *    EXACTLY which servers answered and which were absent (bit i: server
   *    i), so that an acceptance names one source and one absent partner and
   *    holds for that case only (fix round 2, D-chainwire-3): the program
   *    returns true only after the person accepted, through an authenticated
   *    call, that exactly these servers answer alone while exactly those are
   *    absent (spec/local-api.md 20.3.1). `answered`, when set, is told the
   *    servers that gave a usable reply on every call that met the full
   *    quorum, so that an absent partner's return ends the acceptance at
   *    once, between two reads of the program's monitor.
   *  - `alone[i]` says what server i may be believed for ALONE. With
   *    GZ_MULTI_ALONE_INCLUSION a positive claim it can stand behind (a tip
   *    and its blocks, a block hash, header or summary, a confirmed
   *    transaction, a confirmed spend, a transaction's bytes, a proof) stands
   *    when every server that answered has that flag (report
   *    `proved_alone`). An ABSENCE never does: "not found", "unconfirmed",
   *    "in the mempool", "unspent" and every output or history list (a list
   *    says nothing is missing) keep the full quorum. Default
   *    GZ_MULTI_ALONE_NOTHING (0).
   *
   * Verified spends from one source (fix round 3, D-chainwire-17, -18).
   * Whenever outspend gives no settled "spent" answer (waiting, no quorum, a
   * disagreement, lag, or servers that differ about an unconfirmed spend),
   * each server that named a spender is asked for that spender's bytes and
   * for the spent transaction's, and gz_multi_spender_checks judges them
   * with `verify_spend`: the bytes hash to the named txid; the named input
   * spends the watched outpoint; the spent transaction hashes to the
   * outpoint's txid (so its output's amount and script are the real ones);
   * and `verify_spend` accepts the spender's signature against that output.
   * Without `verify_spend`, or when the server withholds either
   * transaction, nothing is reported. Each distinct spender that passes goes
   * in gz_outspend.seen[] (all servers are asked, so a liar's spender cannot
   * hide an honest server's); one that fails never takes a place. That is
   * never a belief: not "spent", no depth, never "unspent", never "not
   * found". The watch tells it as GZ_CHAINW_SPEND_ONE_SOURCE, which only a
   * protective answer (a penalty) takes.
   *
   * `verify_spend(verify_ctx, raw, len, vin, amount, script, script_len)`:
   * true only if input `vin` of the transaction `raw` validly spends an
   * output of `amount` satoshi locked by `script`. It must refuse what it
   * cannot verify in full (another input's spent output unknown, a script
   * path it does not execute). Called from the worker thread.
   *
   * Disagreement is never affected: usable replies that contradict each
   * other are GZ_CHAIN_DISAGREE (or LAG) whatever is absent. Fee estimates
   * keep the full quorum. Broadcasts go to every server, as ever: one that
   * takes the transaction is enough. */
  uint8_t alone[GZ_MULTI_MAX_SERVERS];
  bool (*accepted)(void *accept_ctx, uint32_t answering, uint32_t absent);
  void (*answered)(void *accept_ctx, uint32_t answering);
  void *accept_ctx;
  bool (*verify_spend)(void *verify_ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount,
                       const uint8_t *script, size_t script_len);
  void *verify_ctx;
} gz_multi_config;

/* quorum 2, tip_slack GZ_MULTI_LAG_MAX_BLOCKS, max_outputs 256, fee ceiling
 * 200,000 sat/kvB (200 sat/vB), fee factor 3, fee slack 1000 sat/kvB
 * (1 sat/vB). No clock: the caller must set now_ms. */
void gz_multi_config_default(gz_multi_config *cfg, gz_network network);

typedef enum gz_chain_call {
  GZ_CALL_NONE = 0,
  GZ_CALL_TIP,
  GZ_CALL_BLOCK_HASH,
  GZ_CALL_BLOCK_HEADER,
  GZ_CALL_BLOCK_SUMMARY,
  GZ_CALL_TX_STATUS,
  GZ_CALL_SCRIPT_OUTPUTS,
  GZ_CALL_OUTSPEND,
  GZ_CALL_RAW_TX,
  GZ_CALL_MERKLE_PROOF,
  GZ_CALL_BROADCAST,
  GZ_CALL_FEE_ESTIMATES,
  GZ_CALL_SCRIPT_HISTORY
} gz_chain_call;

/* One server's reply to the last call. The union member matching the call is
 * valid when result is GZ_CHAIN_OK (broadcast: always). */
typedef struct gz_multi_answer {
  gz_chain_result result;
  union {
    gz_chain_tip tip;
    uint8_t block_hash[GZ_HASH_LEN];
    uint8_t header[GZ_HEADER_LEN];
    gz_block_summary summary;
    gz_tx_status tx_status;
    struct {
      /* Points into memory owned by the comparing backend; valid until the
       * next call on it or its destruction. */
      const gz_chain_output *items;
      size_t count;
    } outputs;
    gz_outspend outspend;
    struct {
      size_t len;
      uint8_t digest[GZ_HASH_LEN]; /* the txid of the bytes returned (every byte but the witness) */
    } raw_tx;
    gz_merkle_proof proof;
    gz_broadcast_result broadcast;
    gz_fee_estimates fees;
    gz_script_history history;
  } u;
  /* A package call only (report.package): this server's whole result. */
  gz_package_result package;
} gz_multi_answer;

typedef struct gz_multi_report {
  gz_chain_call call;
  gz_chain_result verdict; /* what the call returned */
  /* The verdict is an answer, but the servers differ about unconfirmed data. */
  bool unconfirmed_differs;
  /* The call was gz_chain_broadcast_package (call is GZ_CALL_BROADCAST). */
  bool package;
  size_t server_count;
  size_t operator_count; /* distinct operators among the servers */
  gz_multi_answer answers[GZ_MULTI_MAX_SERVERS]; /* in the order given at creation */
  /* The operator each server was counted under. */
  char operators[GZ_MULTI_MAX_SERVERS][GZ_OPERATOR_MAX];
  /* The answer rested on fewer operators than the quorum, the others
   * absent, because `accepted` said so. */
  bool quorum_lowered;
  /* The answer rested on servers believed alone for an inclusion (`alone`). */
  bool proved_alone;
  /* No answer: too few operators answered and every other one was absent
   * (the call returned GZ_CHAIN_NEEDS_OTHER_SOURCE). */
  bool waiting;
  /* outspend: the spenders that passed gz_multi_spender_checks
   * (gz_outspend.seen[]), and for each the index of the server that named
   * it. */
  size_t n_seen;
  size_t seen_server[GZ_OUTSPEND_SEEN_MAX];
  /* The servers not asked in this call (gz_multi_set_fair),
   * one bit each; each one's result is GZ_CHAIN_UNREACHABLE. */
  uint32_t skipped;
} gz_multi_report;

/*
 * Creates the comparing backend over servers[0..count). The gz_chain handles
 * are copied; the backends themselves are borrowed and must outlive it (it
 * does not destroy them). count may be 1 to GZ_MULTI_MAX_SERVERS.
 *
 * Returns GZ_CHAIN_INVALID_ARG, and creates nothing, if any two servers are
 * the same backend, have the same normalised address, or are on the same
 * host, if a server describes itself with a host gz_host_normalise refuses
 * or an operator name not in canonical form, or if the configuration has no
 * clock. Servers that cannot say who they talk to (no describe function) are
 * told apart by handle only and each counts as its own operator; that is for
 * tests and for backends that are not network servers.
 *
 * With fewer operators than the quorum every call returns
 * GZ_CHAIN_NO_QUORUM, and the report still shows what each server said.
 * Creation sends nothing; each server's network is checked on first use.
 */
gz_chain_result gz_multi_create(const gz_multi_config *cfg, const gz_chain *servers, size_t count,
                                gz_chain *out);

/* Every server's reply to the most recent call on `multi`, owned by the
 * backend and overwritten by the next call. NULL if `multi` is not a
 * comparing backend. */
const gz_multi_report *gz_multi_last_report(const gz_chain *multi);

/* Number of distinct operators among the servers; 0 if `multi` is not a
 * comparing backend. Below the quorum, nothing can ever be answered. */
size_t gz_multi_operator_count(const gz_chain *multi);

/*
 * Fairness: one slow or refusing server never holds up the others.
 *
 * Off (the default) every call asks every server and waits out each one's
 * retries. On (the chain worker's client; only between calls):
 *
 *  - a server is asked once a question; its retries and its throttle are
 *    never waited out inside a question;
 *  - one that could not be reached rests GZ_MULTI_REST_FIRST_MS, twice as
 *    long after each further failure, and half as long as it took if that is
 *    more, to GZ_MULTI_REST_FAILED_MAX_MS. It is not asked meanwhile. The
 *    call goes on with the others, and the QUORUM IS NOT LOWERED: it counts
 *    as absent, as it was when it was last asked. This is the only rest: a
 *    SLOW server is asked every question, as with fairness off, so nothing
 *    is ever settled without it and nobody waits for it to come back;
 *  - before EVERY request of a question the caller's `stop` is called
 *    (gz_multi_set_stop): it does there what else is due, over the other
 *    servers (gz_multi_outspend_aside, broadcasts). So nothing waits longer
 *    than one request of a slow server;
 *  - one question may take one server GZ_MULTI_QUESTION_MS over all its
 *    requests (its pace and the stops not counted). Then it counts as not
 *    reached, as after a time-out. That is long enough for the longest
 *    question a server can need at 15 s a reply; what it had checked and
 *    cannot change is kept for the next question (gz_chain_turns);
 *  - a question that takes a server longer than GZ_MULTI_SLOW_MS is WASTE,
 *    all of it. The caller gives the quick servers half as long.
 */
#define GZ_MULTI_REST_FIRST_MS 2000u
#define GZ_MULTI_REST_FAILED_MAX_MS 30000u
#define GZ_MULTI_SLOW_MS 3000u
#define GZ_MULTI_QUESTION_MS 300000u
#define GZ_MULTI_ASIDE_MS 10000u
void gz_multi_set_fair(const gz_chain *multi, bool on);
bool gz_multi_is_fair(const gz_chain *multi);
/* `stop` is called before every request while fairness is on, never from
 * within itself; it may ask questions aside and broadcast, nothing else.
 * `cut` (or NULL) says that the caller is cutting its questions short (an
 * interrupt): what they then meet is no server's failure. */
void gz_multi_set_stop(const gz_chain *multi, void (*stop)(void *ctx), bool (*cut)(void *ctx), void *ctx);
/* Makes such a stop now, between two questions. */
void gz_multi_stop(const gz_chain *multi);
/* The quick servers, one bit each: each took at most GZ_MULTI_SLOW_MS for
 * every request of its last question, does not rest, and is not in the middle
 * of a question. */
uint32_t gz_multi_quick(const gz_chain *multi);
/* In a stop: the server in the middle of a question has taken no longer than
 * GZ_MULTI_SLOW_MS so far. It may be a quick one and cannot be asked aside
 * now, and its question ends soon or is slow from then on: what is due waits
 * for the next stop, so that no server is passed over again and again. */
bool gz_multi_soon(const gz_chain *multi);
/* A quick server rested, and was left out of the last question. */
bool gz_multi_missed(const gz_chain *multi);
/* When the first server that only rests will be quick; UINT64_MAX: every one
 * is slow, and is asked before that can change. */
uint64_t gz_multi_quick_at(const gz_chain *multi);
/* The waste not made good yet: twice the time still due to the quick servers. */
uint64_t gz_multi_waste_ms(const gz_chain *multi);
void gz_multi_forgive_waste(const gz_chain *multi);
/* In a stop: who spends the output, asked of the quick servers alone, at most
 * GZ_MULTI_ASIDE_MS a request. It settles nothing: only `out->seen` is ever
 * set. A server that takes longer is left, and is not quick before its next
 * question outside a stop has ended in time. The time it takes makes good
 * waste. */
void gz_multi_outspend_aside(const gz_chain *multi, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                             gz_outspend *out);
/* While on, a resting server is asked all the same: for a lookup made once. */
void gz_multi_ask_all(const gz_chain *multi, bool on);
/* While on, only the quick servers are asked: for a broadcast. */
void gz_multi_ask_quick(const gz_chain *multi, bool on);
/* When, by the backend's clock, the first of `servers` (all: the last of
 * them) may be asked again. In the past, or 0: now. */
uint64_t gz_multi_free_at(const gz_chain *multi, uint32_t servers, bool all);
/* Gives a transaction (or a pair; `parent` NULL: a single one) to those of
 * `servers` that do not rest. Returns those that still have not had it. */
uint32_t gz_multi_send_left(const gz_chain *multi, uint32_t servers, const uint8_t *parent, size_t parent_len,
                            const uint8_t *tx, size_t len);
/* gz_chain_outspend, with every named spender that passes the checks below
 * in `out->seen`, also when the servers agree on the spend: for a caller that
 * cannot tell an agreed spend as such (no tip stands, its block is not
 * checked yet). On another backend: gz_chain_outspend. */
gz_chain_result gz_multi_outspend_evidence(const gz_chain *multi, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                                           gz_outspend *out);

typedef bool (*gz_multi_verify_spend_fn)(void *verify_ctx, const uint8_t *raw, size_t len, uint32_t vin,
                                         uint64_t amount, const uint8_t *script, size_t script_len);

/* The checks a lone server's spender passes before it is reported in
 * gz_outspend.seen[] (fix round 3, D-chainwire-17): `raw` hashes to
 * `spender_txid`; its input `vin` spends `txid`:`vout`; `prev` (the bytes of
 * the transaction `txid`) is given, hashes to `txid` and has output `vout`;
 * and `verify` (non-NULL) accepts input `vin` against that output's amount
 * and script. A NULL `prev` (the server withheld it) or `verify` fails. */
bool gz_multi_spender_checks(const uint8_t *raw, size_t len, const uint8_t spender_txid[GZ_HASH_LEN],
                             uint32_t vin, const uint8_t txid[GZ_HASH_LEN], uint32_t vout,
                             const uint8_t *prev, size_t prev_len, gz_multi_verify_spend_fn verify,
                             void *verify_ctx);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_CHAIN_MULTI_H */
