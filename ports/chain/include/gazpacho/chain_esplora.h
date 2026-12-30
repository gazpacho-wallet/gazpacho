/*
 * The Esplora HTTP backend: a gz_chain that asks one chain server speaking
 * the Esplora block-explorer interface (mempool.space, blockstream.info, or
 * the user's own).
 */
#ifndef GAZPACHO_CHAIN_ESPLORA_H
#define GAZPACHO_CHAIN_ESPLORA_H

#include "gazpacho/chain.h"
#include "gazpacho/chain_http.h"

#include <pthread.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_ESPLORA_URL_MAX 200

/* One pace for one server, shared by every client that names it (a program has several:
 * the chain worker's, the loop's lookups, the wallet's scan). Each client keeps its own
 * min_interval_ms; with a pacer, no two requests to the server from any of them start less
 * than interval_ms apart. A public Esplora server stops answering an address that asks too
 * fast: in signet run 2's preparation mempool.space answered nothing at all (timeouts, no
 * status) for minutes after about 33 requests at four a second. Clients that wait are served in
 * the order they asked, so one waits for at most one interval for each before it, and none is
 * passed for ever by the others. A client whose wait is interrupted (gz_http_curl_interrupt)
 * leaves the line and sends nothing. The pacer must outlive every client that uses it. */
struct gz_esplora_waiter {
  struct gz_esplora_waiter *next; /* on the waiting client's own stack */
};
typedef struct gz_esplora_pacer {
  pthread_mutex_t mu;
  uint32_t interval_ms;
  bool has_last;
  uint64_t last_ms; /* when the last request to the server started, on the clients' clock */
  struct gz_esplora_waiter *first; /* the clients waiting for their turn, in order of asking */
} gz_esplora_pacer;
/* 1, or 0 if the mutex cannot be made. */
int gz_esplora_pacer_init(gz_esplora_pacer *p, uint32_t interval_ms);
void gz_esplora_pacer_destroy(gz_esplora_pacer *p);

typedef struct gz_esplora_config {
  /* Base address without a trailing slash, for example
   * "https://mempool.space/signet/api". Must start with https://. Plain
   * http:// is accepted only when the host is this machine (localhost,
   * 127.0.0.1 or [::1]), for a server the user runs. Only letters, digits
   * and . - _ ~ : / characters (and the brackets of [::1]); no user
   * information ("user@"); at most GZ_ESPLORA_URL_MAX characters. The host
   * is put into its one canonical form by gz_host_normalise (case, one
   * trailing dot) and refused if it has none; requests are sent to the
   * canonical address. Copied. */
  const char *base_url;
  /* Optional, but server lists should always give it. Who runs this
   * server, for counting independent operators in the comparing backend.
   * NULL: derived from the host name by gz_operator_from_host, a rule of
   * thumb. Must be in canonical form (gz_operator_name_valid): lowercase
   * letters, digits, dots and dashes, at most GZ_OPERATOR_MAX - 1
   * characters. Copied. */
  const char *operator_id;
  /* Limit for each single request. */
  uint32_t timeout_ms;
  /* Tries per request, counting the first. Retries happen when the server
   * could not be reached or answered 429 or 5xx. A broadcast is not retried
   * after a timeout or a 5xx, because the server may have acted on it. */
  uint32_t max_attempts;
  /* Wait before the second try; doubles for each later try, up to 30 s. */
  uint32_t backoff_ms;
  /* Least time between the starts of two requests to this server. */
  uint32_t min_interval_ms;
  /* How many times a 429 (the server's throttle) is waited out per request: 2 s first, twice
   * as long each time to 30 s, none counted as one of max_attempts, and the client then keeps
   * its requests at least 1 s apart. 0 (the default): a 429 is one of max_attempts, retried
   * after backoff_ms like any failure, for a caller with retries of its own. At most 16. */
  uint32_t throttle_waits;
  /* Optional: the server's pace shared with the program's other clients of it (above).
   * NULL: this client's own min_interval_ms alone. Not copied: it must outlive the client. */
  gz_esplora_pacer *pacer;
  /* Size of the one response buffer, allocated at creation. No response
   * larger than this is ever accepted, and most calls use a much smaller
   * cap of their own. */
  size_t max_response_bytes;
} gz_esplora_config;

/* Fills the defaults: 15 s timeout, 3 attempts, 500 ms first backoff,
 * 250 ms between requests, 512 KiB response buffer. base_url and
 * operator_id are left NULL. */
void gz_esplora_config_default(gz_esplora_config *cfg);

/*
 * Creates the backend. `http` is copied; its ctx must outlive the backend.
 * Returns GZ_CHAIN_INVALID_ARG for a bad configuration, GZ_CHAIN_NO_MEMORY,
 * or GZ_CHAIN_OK with *out ready. Free with gz_chain_destroy.
 *
 * Creating a backend sends nothing. It does not check which network the
 * server is on: gz_chain_check_network, gz_chain_confirm_tx and the
 * comparing backend do.
 */
gz_chain_result gz_esplora_create(const gz_esplora_config *cfg, const gz_http *http,
                                  gz_chain *out);

/*
 * The package-endpoint probe (plan S12, step 1). Sends GZ_ESPLORA_PROBE_BODY,
 * an empty JSON array: valid JSON, but no package (Bitcoin Core takes 2 to
 * 25 transactions), so nothing can be broadcast. First to
 * GZ_ESPLORA_PROBE_CONTROL_PATH, a path no server has, which must answer 404
 * or 405: some web frameworks read a body before they route it and answer
 * 400 on any path, and a 400 at the package path proves nothing from them.
 * Then to the package paths: a server with the endpoint refuses `[]` with
 * 400; one without answers 404 (or 405).
 */
#define GZ_ESPLORA_PROBE_BODY "[]"
#define GZ_ESPLORA_PROBE_CONTROL_PATH "/txs/gazpacho-probe-no-such-path"
#define GZ_ESPLORA_PROBE_PATH_MAX 40

typedef struct gz_package_probe {
  /* GZ_CHAIN_OK: the endpoint is there (400 to the probe), at `path`.
   * GZ_CHAIN_UNSUPPORTED: 404 or 405 at every path tried.
   * GZ_CHAIN_REJECTED: cannot tell: the control path did not answer 404 or
   *   405 (`path` is the control path), or a package path answered another
   *   4xx. The words are in `reason`.
   * GZ_CHAIN_MALFORMED: a 2xx or other status to a body that is no package.
   * GZ_CHAIN_UNREACHABLE, GZ_CHAIN_TOO_LARGE: as for any request. */
  gz_chain_result result;
  long server_status; /* HTTP status of the last answer, or 0 if not reached */
  char path[GZ_ESPLORA_PROBE_PATH_MAX]; /* the path of the last answer, e.g. "/txs/package" */
  /* The server's words, printable ASCII, zero-terminated. */
  char reason[GZ_REASON_MAX];
} gz_package_probe;

/* Probes one Esplora backend made by gz_esplora_create (anything else is
 * GZ_CHAIN_INVALID_ARG and nothing is sent). After the control path, tries
 * the same paths, in the
 * same order and with the same rule against sending twice after a time-out,
 * as gz_chain_broadcast_package. `out` is filled whatever the
 * result and out->result equals the return value. Safe on every network:
 * the body is never a transaction. */
gz_chain_result gz_esplora_probe_package(const gz_chain *c, gz_package_probe *out);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_CHAIN_ESPLORA_H */
