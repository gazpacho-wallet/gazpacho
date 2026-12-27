/*
 * A chain source as a person names it: its kind (an Esplora server, an
 * Electrum-protocol server, the person's own Bitcoin node), where it is, and
 * how it proves who it is. One form for the command line, the program's
 * settings store and the local API (D-chainwire-5), and the opening of an
 * Electrum or own-node backend from it with its own transport.
 *
 * A source spec never holds a secret. The own node's credential is a file
 * the program reads when it connects: the node's cookie file, or a file
 * holding the rpcauth password (closed to other users), never the password
 * itself: no password on a command line, in the environment, in the
 * settings store, in an API answer or in a log line.
 *
 * The text form: an address, then options, each `key=value`, separated by
 * commas (no spaces, no commas inside a value; paths absolute):
 *
 *   esplora   URL[,operator=NAME]
 *   electrum  HOST:PORT[,tls=on|off][,pin=64HEX][,operator=NAME]
 *   own-node  HOST:PORT|unix:/PATH,cookie=/PATH|user=NAME,password-file=/PATH
 *             [,remote=yes][,tls=on][,operator=NAME]
 */
#ifndef GAZPACHO_CHAIN_SOURCE_H
#define GAZPACHO_CHAIN_SOURCE_H

#include "gazpacho/chain.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum gz_source_kind {
  GZ_SOURCE_NONE = 0,
  GZ_SOURCE_ESPLORA = 1,
  GZ_SOURCE_ELECTRUM = 2,
  GZ_SOURCE_OWN_NODE = 3
} gz_source_kind;

#define GZ_SOURCE_URL_MAX 200   /* GZ_ESPLORA_URL_MAX */
#define GZ_SOURCE_PATH_MAX 256
#define GZ_SOURCE_USER_MAX 64
#define GZ_SOURCE_TEXT_MAX 1024 /* the longest text form */
#define GZ_SOURCE_PASSWORD_MAX 200 /* the longest line a password file may hold */

typedef struct gz_source_spec {
  gz_source_kind kind;
  char url[GZ_SOURCE_URL_MAX + 1];      /* esplora */
  char host[GZ_HOST_MAX];               /* electrum, own node (empty with unix_path) */
  uint16_t port;
  char unix_path[108];                  /* own node */
  bool tls;                             /* electrum: default on; own node: default off */
  bool pinned;                          /* electrum: the confirmed key */
  uint8_t pin[GZ_HASH_LEN];
  char cookie_path[GZ_SOURCE_PATH_MAX]; /* own node: one of cookie_path, rpc_user */
  char rpc_user[GZ_SOURCE_USER_MAX];
  char password_file[GZ_SOURCE_PATH_MAX];
  bool allow_remote;                    /* own node */
  char operator_id[GZ_OPERATOR_MAX];    /* empty: from the host */
} gz_source_spec;

/* "esplora", "electrum", "own-node"; "none" otherwise. */
const char *gz_source_kind_name(gz_source_kind k);
/* Parses the three names above. */
bool gz_source_kind_from_name(const char *name, gz_source_kind *out);

/* Parses `text` (the form above) as a source of `kind`. On failure returns
 * false and writes why, in plain words, to why[0..why_cap). Checks the form
 * only: a host is put in canonical form and the rules the backends hold
 * (plain TCP only on this machine, a remote node only with remote=yes) are
 * checked again when it is opened. */
bool gz_source_parse(gz_source_kind kind, const char *text, gz_source_spec *out, char *why, size_t why_cap);
/* The text form of `s` (parsed back by gz_source_parse to the same spec).
 * False if it does not fit. */
bool gz_source_format(const gz_source_spec *s, char *out, size_t cap);
/* Where it is, for people and logs: the URL, HOST:PORT or unix:/PATH. Never
 * a credential. */
void gz_source_address(const gz_source_spec *s, char *out, size_t cap);
/* True if both name the same server (kind and address). */
bool gz_source_same_server(const gz_source_spec *a, const gz_source_spec *b);

/* ---- opening an Electrum or own-node source (libcurl builds only) ------- */

typedef struct gz_source_options {
  /* Own node: the lowest height whose history may be asked about (the
   * wallet's birthday; gz_ownnode_config.history_floor). */
  uint32_t history_floor;
  /* Own node: the highest fee rate a broadcast may pay, sat/kvB (0: the
   * backend's default). */
  uint64_t max_fee_rate_sat_per_kvb;
  /* Limit for each request; 0: the backend's default. */
  uint32_t timeout_ms;
  /* Electrum: a socks5h:// proxy (an onion host needs one); NULL: none. */
  const char *proxy;
  /* Least time between two requests (Electrum); 0: the backend's default. */
  uint32_t min_interval_ms;
  /* Own node: the folders its credential file may be in
   * (gz_source_check_credentials). None: every credential file is refused. */
  const char *const *cred_roots;
  size_t n_cred_roots;
} gz_source_options;

/*
 * The own node's credentials, checked before anything is sent (fix round 1,
 * H2). Other kinds: GZ_CHAIN_OK. Refused, with GZ_CHAIN_INVALID_ARG and the
 * rule in why[0..cap) (never anything read from the file):
 *  - a node on another machine without remote=yes, or without tls=on: no
 *    credential goes over plain HTTP to another machine;
 *  - a credential file that is not an absolute path; whose last name is a
 *    link; that is not a regular file; that does not belong to the user the
 *    program runs as; that others may read, write or run (any of 077:
 *    0600 or 0400, as Bitcoin Core writes its cookie); that is empty or
 *    larger than a cookie or one password line; that, with every link of
 *    the folders above it followed, is not inside one of `roots` (each also
 *    with its links followed; "/" never counts);
 *  - a cookie file whose content is not "__cookie__:" and 64 lowercase hex
 *    digits (one line end allowed), or a password file that is not one
 *    line of 1 to GZ_SOURCE_PASSWORD_MAX printable characters.
 * The program's roots: --bitcoind-datadir, ~/.bitcoin and the wallet's
 * chain-credentials folder (spec/local-api.md 20.3.1).
 */
gz_chain_result gz_source_check_credentials(const gz_source_spec *s, const char *const *roots, size_t n_roots,
                                            char *why, size_t why_cap);

/*
 * Reads one credential file under every rule above (fix round 2, review c
 * M2): the folder rule on the path (every link followed) BEFORE anything is
 * opened, so a path outside the folders is never opened and always gets
 * the same answer; then open with O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK |
 * O_NOCTTY; every other rule on that descriptor (fstat: a regular file,
 * the owner, the mode, the size); the folder rule again on the file opened
 * (/proc/self/fd, where there is one); the bytes read from that same
 * descriptor; the format. On GZ_CHAIN_OK out[0..*len) holds the line (no
 * line end) and out[*len] is 0; on a refusal out is empty and why says
 * which rule, never anything read. This is the ONLY way the program reads
 * a credential: at the check, at the first use and at every read again
 * after the node refuses the credential (a node writes a new cookie each
 * time it starts).
 */
gz_chain_result gz_source_read_credential(const char *path, bool cookie, const char *const *roots, size_t n_roots,
                                          char *out, size_t cap, size_t *len, char *why, size_t why_cap);

#define GZ_SOURCE_MAX_CRED_ROOTS 4

/* One opened source's transport, owned. Zero it before the first use. */
typedef struct gz_source_link {
  gz_source_kind kind;
  bool have_stream, have_rpc;
  /* opaque storage for the transport (a gz_stream or a gz_rpc_transport) */
  void *transport;
  /* an own node with a cookie: its path and the folders, for every read of it (gz_source_read_credential) */
  void *cred;
} gz_source_link;

/* Opens an Electrum or own-node source: its transport into *link and its
 * backend into *out (free the backend with gz_chain_destroy, then the link
 * with gz_source_close). An Esplora spec answers GZ_CHAIN_INVALID_ARG: the
 * caller makes those with its own pacing (gz_esplora_create). Mainnet is
 * refused for every kind. The own node's credentials are checked first
 * (gz_source_check_credentials, with o->cred_roots); its password file is
 * read here and wiped from memory once the backend has its copy. Sends nothing. On failure writes why to why[0..why_cap), never with a
 * secret in it. */
gz_chain_result gz_source_open(const gz_source_spec *s, gz_network network, const gz_source_options *o,
                               gz_source_link *link, gz_chain *out, char *why, size_t why_cap);
/* From another thread: ends the wait in progress (Electrum; an own node's
 * request runs to its time limit) and makes later calls fail at once until
 * called again with `on` false. */
void gz_source_interrupt(gz_source_link *link, bool on);
void gz_source_close(gz_source_link *link);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_CHAIN_SOURCE_H */
