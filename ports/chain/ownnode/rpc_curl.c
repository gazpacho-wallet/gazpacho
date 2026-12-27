/*
 * The libcurl RPC transport for the own-node backend (chain_ownnode.h):
 * HTTP POST to the node over TCP or a Unix socket, https to a TLS front.
 * No proxy, no redirects, the body counted as it arrives, the credential
 * only in the one header and never in a URL.
 */
#include "gazpacho/chain_ownnode.h"

#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/crypto.h>

typedef struct rc_ctx {
  char *ca_file;
} rc_ctx;

typedef struct sink {
  uint8_t *buf;
  size_t cap, len;
  bool over;
} sink;

static size_t on_body(char *p, size_t size, size_t n, void *ud) {
  sink *s = ud;
  size_t k = size * n;
  if (k > s->cap - s->len) {
    s->over = true;
    return 0; /* stops the transfer */
  }
  memcpy(s->buf + s->len, p, k);
  s->len += k;
  return k;
}

static gz_rpc_io_result rc_post(void *ctx, const gz_rpc_target *t, const char *authorization,
                                const uint8_t *body, size_t body_len, uint8_t *buf, size_t cap,
                                size_t *got, long *status, uint32_t timeout_ms) {
  rc_ctx *c = ctx;
  *got = 0;
  *status = 0;
  char url[GZ_HOST_MAX + 32];
  if (t->unix_path != NULL) {
    snprintf(url, sizeof url, "http://localhost/");
  } else {
    if (t->host == NULL || t->port == 0) return GZ_RPC_IO_FAILED;
    snprintf(url, sizeof url, "%s://%s:%u/", t->tls ? "https" : "http", t->host, (unsigned)t->port);
  }
  CURL *h = curl_easy_init();
  if (h == NULL) return GZ_RPC_IO_FAILED;
  char *hdr = NULL;
  size_t hl = strlen(authorization) + 32;
  hdr = malloc(hl);
  if (hdr == NULL) {
    curl_easy_cleanup(h);
    return GZ_RPC_IO_FAILED;
  }
  snprintf(hdr, hl, "Authorization: %s", authorization);
  struct curl_slist *hs = curl_slist_append(NULL, hdr);
  OPENSSL_cleanse(hdr, hl);
  free(hdr);
  struct curl_slist *hs2 = hs != NULL ? curl_slist_append(hs, "Content-Type: application/json") : NULL;
  struct curl_slist *hs3 = hs2 != NULL ? curl_slist_append(hs2, "Expect:") : NULL;
  if (hs3 == NULL) {
    curl_slist_free_all(hs);
    curl_easy_cleanup(h);
    return GZ_RPC_IO_FAILED;
  }
  sink s = {buf, cap, 0, false};
  curl_easy_setopt(h, CURLOPT_URL, url);
  if (t->unix_path != NULL) curl_easy_setopt(h, CURLOPT_UNIX_SOCKET_PATH, t->unix_path);
  curl_easy_setopt(h, CURLOPT_PROXY, "");
  curl_easy_setopt(h, CURLOPT_NOPROXY, "*");
  curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L);
#if LIBCURL_VERSION_NUM >= 0x075500
  curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "http,https");
#endif
  curl_easy_setopt(h, CURLOPT_HTTPHEADER, hs3);
  curl_easy_setopt(h, CURLOPT_POST, 1L);
  curl_easy_setopt(h, CURLOPT_POSTFIELDS, (const char *)body);
  curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body_len);
  curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, (long)timeout_ms);
  curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, (long)(timeout_ms < 10000 ? timeout_ms : 10000));
  curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_body);
  curl_easy_setopt(h, CURLOPT_WRITEDATA, &s);
  curl_easy_setopt(h, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)cap);
  curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
  if (c->ca_file != NULL) curl_easy_setopt(h, CURLOPT_CAINFO, c->ca_file);
  CURLcode rc = curl_easy_perform(h);
  long code = 0;
  curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
  curl_slist_free_all(hs3);
  curl_easy_cleanup(h);
  if (s.over || rc == CURLE_FILESIZE_EXCEEDED) return GZ_RPC_IO_TOO_LARGE;
  switch (rc) {
    case CURLE_OK: break;
    case CURLE_COULDNT_CONNECT:
    case CURLE_COULDNT_RESOLVE_HOST: return GZ_RPC_IO_CONNECT;
    case CURLE_OPERATION_TIMEDOUT: return GZ_RPC_IO_TIMEOUT;
    default: return GZ_RPC_IO_FAILED;
  }
  *got = s.len;
  *status = code;
  return GZ_RPC_IO_OK;
}

static uint64_t rc_now(void *ctx) {
  (void)ctx;
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void rc_sleep(void *ctx, uint32_t ms) {
  (void)ctx;
  struct timespec ts = {(time_t)(ms / 1000u), (long)(ms % 1000u) * 1000000L};
  while (nanosleep(&ts, &ts) != 0) {
  }
}

bool gz_rpc_curl_create(gz_rpc_transport *out, const gz_rpc_curl_config *cfg) {
  if (out == NULL) return false;
  memset(out, 0, sizeof *out);
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return false;
  rc_ctx *c = calloc(1, sizeof *c);
  if (c == NULL) return false;
  if (cfg != NULL && cfg->ca_file != NULL) {
    c->ca_file = strdup(cfg->ca_file);
    if (c->ca_file == NULL) {
      free(c);
      return false;
    }
  }
  out->ctx = c;
  out->post = rc_post;
  out->now_ms = rc_now;
  out->sleep_ms = rc_sleep;
  return true;
}

void gz_rpc_curl_destroy(gz_rpc_transport *t) {
  if (t == NULL || t->post != rc_post) return;
  rc_ctx *c = t->ctx;
  if (c != NULL) free(c->ca_file);
  free(c);
  memset(t, 0, sizeof *t);
}
