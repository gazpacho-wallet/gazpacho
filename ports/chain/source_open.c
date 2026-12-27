/* Opening an Electrum or own-node source from its spec (chain_source.h), with a transport of its own. libcurl
 * builds only. */
#define _POSIX_C_SOURCE 200809L
#include "gazpacho/chain_source.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/crypto.h>

#include "gazpacho/chain_electrum.h"
#include "gazpacho/chain_ownnode.h"

#define PASSWORD_MAX (GZ_SOURCE_PASSWORD_MAX + 3)

static gz_chain_result say(char *why, size_t cap, gz_chain_result r, const char *msg) {
  if (why && cap) snprintf(why, cap, "%s", msg);
  return r;
}

/* An own node's cookie: its path and the folders, copied, for every read (the backend's read_cookie). */
typedef struct {
  char path[GZ_SOURCE_PATH_MAX];
  char roots[GZ_SOURCE_MAX_CRED_ROOTS][4096];
  const char *root_ptr[GZ_SOURCE_MAX_CRED_ROOTS];
  size_t n_roots;
} cookie_ctx;

/* Every read of the cookie, the first and each one after the node refused it, under every rule
 * (gz_source_read_credential): never by its path alone (fix round 2, review c M2). */
static bool read_cookie(void *ctx, char *out, size_t cap, size_t *len) {
  const cookie_ctx *k = ctx;
  return gz_source_read_credential(k->path, true, k->root_ptr, k->n_roots, out, cap, len, NULL, 0) == GZ_CHAIN_OK;
}

gz_chain_result gz_source_open(const gz_source_spec *s, gz_network network, const gz_source_options *o,
                               gz_source_link *link, gz_chain *out, char *why, size_t cap) {
  gz_source_options none;
  gz_chain_result r;
  if (why && cap) why[0] = 0;
  if (!s || !link || !out) return say(why, cap, GZ_CHAIN_INVALID_ARG, "nothing to open");
  memset(out, 0, sizeof *out);
  memset(link, 0, sizeof *link);
  if (!o) {
    memset(&none, 0, sizeof none);
    o = &none;
  }
  /* mainnet is refused for every kind, whatever the backend would do (the program runs on test networks only) */
  if (!gz_network_is_test(network) && network != GZ_NET_REGTEST)
    return say(why, cap, GZ_CHAIN_WRONG_NETWORK, "refused on mainnet: chain sources are for test networks only");
  if (s->kind == GZ_SOURCE_ELECTRUM) {
    gz_electrum_config cfg;
    gz_stream_curl_config sc;
    gz_stream *st = calloc(1, sizeof *st);
    if (!st) return say(why, cap, GZ_CHAIN_NO_MEMORY, "out of memory");
    memset(&sc, 0, sizeof sc);
    sc.proxy = o->proxy;
    if (!gz_stream_curl_create(st, &sc)) {
      free(st);
      return say(why, cap, GZ_CHAIN_INVALID_ARG, "cannot set up the connection (libcurl or the proxy setting)");
    }
    link->kind = GZ_SOURCE_ELECTRUM;
    link->have_stream = true;
    link->transport = st;
    gz_electrum_config_default(&cfg);
    cfg.host = s->host;
    cfg.port = s->port;
    cfg.tls = s->tls;
    cfg.cert_pinned = s->pinned;
    memcpy(cfg.cert_pin, s->pin, GZ_HASH_LEN);
    cfg.operator_id = s->operator_id[0] ? s->operator_id : NULL;
    cfg.network = network;
    if (o->timeout_ms) cfg.timeout_ms = o->timeout_ms;
    if (o->min_interval_ms) cfg.min_interval_ms = o->min_interval_ms;
    r = gz_electrum_create(&cfg, st, out);
    if (r != GZ_CHAIN_OK) {
      gz_source_close(link);
      return say(why, cap, r, "the Electrum source was refused (plain TCP is for this machine only; check the "
                              "address)");
    }
    return GZ_CHAIN_OK;
  }
  if (s->kind == GZ_SOURCE_OWN_NODE) {
    gz_ownnode_config cfg;
    gz_rpc_curl_config rc;
    char password[PASSWORD_MAX];
    gz_rpc_transport *t;
    /* where the credentials go, and what the file is, before anything else (H2) */
    r = gz_source_check_credentials(s, o->cred_roots, o->n_cred_roots, why, cap);
    if (r != GZ_CHAIN_OK) return r;
    t = calloc(1, sizeof *t);
    if (!t) return say(why, cap, GZ_CHAIN_NO_MEMORY, "out of memory");
    memset(&rc, 0, sizeof rc);
    if (!gz_rpc_curl_create(t, &rc)) {
      free(t);
      return say(why, cap, GZ_CHAIN_INVALID_ARG, "cannot set up the connection (libcurl)");
    }
    link->kind = GZ_SOURCE_OWN_NODE;
    link->have_rpc = true;
    link->transport = t;
    gz_ownnode_config_default(&cfg);
    cfg.host = s->unix_path[0] ? NULL : s->host;
    cfg.port = s->port;
    cfg.unix_path = s->unix_path[0] ? s->unix_path : NULL;
    cfg.allow_remote = s->allow_remote;
    cfg.tls = s->tls;
    cfg.operator_id = s->operator_id[0] ? s->operator_id : NULL;
    cfg.network = network;
    cfg.history_floor = o->history_floor;
    if (o->max_fee_rate_sat_per_kvb) cfg.max_fee_rate_sat_per_kvb = o->max_fee_rate_sat_per_kvb;
    if (o->timeout_ms) cfg.timeout_ms = o->timeout_ms;
    memset(password, 0, sizeof password);
    if (s->cookie_path[0]) {
      cookie_ctx *k = calloc(1, sizeof *k);
      if (k == NULL || o->n_cred_roots > GZ_SOURCE_MAX_CRED_ROOTS) {
        free(k);
        gz_source_close(link);
        return say(why, cap, k == NULL ? GZ_CHAIN_NO_MEMORY : GZ_CHAIN_INVALID_ARG, "too many credential folders");
      }
      snprintf(k->path, sizeof k->path, "%s", s->cookie_path);
      for (size_t i = 0; i < o->n_cred_roots; i++) {
        if (o->cred_roots[i] == NULL) continue;
        snprintf(k->roots[k->n_roots], sizeof k->roots[k->n_roots], "%s", o->cred_roots[i]);
        k->root_ptr[k->n_roots] = k->roots[k->n_roots];
        k->n_roots++;
      }
      link->cred = k;
      cfg.cookie_path = s->cookie_path;
      cfg.read_cookie = read_cookie;
      cfg.read_cookie_ctx = k;
    } else {
      size_t plen = 0;
      /* the password file, under every rule, read once from the descriptor checked */
      if (gz_source_read_credential(s->password_file, false, o->cred_roots, o->n_cred_roots, password,
                                    sizeof password, &plen, why, cap) != GZ_CHAIN_OK) {
        OPENSSL_cleanse(password, sizeof password);
        gz_source_close(link);
        return GZ_CHAIN_INVALID_ARG;
      }
      cfg.rpc_user = s->rpc_user;
      cfg.rpc_password = password;
    }
    r = gz_ownnode_create(&cfg, t, out);
    OPENSSL_cleanse(password, sizeof password); /* the backend keeps its own copy, wiped when it is destroyed */
    if (r != GZ_CHAIN_OK) {
      gz_source_close(link);
      return say(why, cap, r, r == GZ_CHAIN_WRONG_NETWORK ? "refused: the own node is for test networks only"
                                                         : "the own node's settings were refused (a remote node "
                                                           "needs remote=yes; check the address)");
    }
    return GZ_CHAIN_OK;
  }
  return say(why, cap, GZ_CHAIN_INVALID_ARG, "only Electrum and own-node sources are opened here");
}

void gz_source_interrupt(gz_source_link *link, bool on) {
  if (link && link->have_stream && link->transport) gz_stream_curl_interrupt((gz_stream *)link->transport, on);
}

void gz_source_close(gz_source_link *link) {
  if (!link) return;
  if (link->have_stream && link->transport) gz_stream_curl_destroy((gz_stream *)link->transport);
  if (link->have_rpc && link->transport) gz_rpc_curl_destroy((gz_rpc_transport *)link->transport);
  free(link->transport);
  if (link->cred) {
    OPENSSL_cleanse(link->cred, sizeof(cookie_ctx));
    free(link->cred);
  }
  memset(link, 0, sizeof *link);
}
