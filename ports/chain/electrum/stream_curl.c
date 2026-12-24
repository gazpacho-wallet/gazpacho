/*
 * The libcurl implementation of gz_stream (chain_electrum.h): libcurl makes
 * the connection (through a socks5h proxy if one is set) and the TLS
 * handshake with the certificate and host name verified, then stops
 * (CURLOPT_CONNECT_ONLY); bytes go through curl_easy_send and curl_easy_recv.
 * The same TLS library and the same settings as the HTTPS transport
 * (http_curl.c): no new dependency. POSIX only.
 */
#define _POSIX_C_SOURCE 200809L

#include "gazpacho/chain_electrum.h"
#include "gazpacho/chain_http.h" /* gz_http_proxy_valid */

#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <curl/curl.h>

typedef struct stream_ctx {
  char *ca_file;
  char *proxy;
  atomic_bool interrupted;
  pthread_mutex_t mu;
  pthread_cond_t cv; /* on the monotonic clock */
} stream_ctx;

/* How long one wait for the socket lasts before the interrupt flag is
 * looked at again. */
#define POLL_SLICE_MS 200

static uint64_t sc_now_ms(void *ctx) {
  struct timespec ts;
  (void)ctx;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static char *dup_text(const char *s) {
  size_t n = strlen(s);
  char *d = malloc(n + 1);
  if (d != NULL) memcpy(d, s, n + 1);
  return d;
}

static gz_stream_result sc_open(void *ctx, const char *host, uint16_t port, bool tls,
                                uint32_t timeout_ms, void **conn) {
  stream_ctx *c = ctx;
  char url[GZ_HOST_MAX + 32];
  *conn = NULL;
  if (c == NULL || host == NULL || port == 0 || timeout_ms == 0) return GZ_STREAM_E_FAILED;
  if (atomic_load(&c->interrupted)) return GZ_STREAM_E_FAILED;
  /* the host must already be in its one canonical form (letters, digits,
   * '-' and '.', or "[::1]"), so nothing in it can change the URL's meaning */
  char canon[GZ_HOST_MAX];
  if (!gz_host_normalise(host, strlen(host), canon) || strcmp(canon, host) != 0)
    return GZ_STREAM_E_FAILED;
  if (!tls && !gz_host_is_loopback(host)) return GZ_STREAM_E_FAILED; /* plain TCP: this machine only */
  int w = snprintf(url, sizeof url, "%s://%s:%u/", tls ? "https" : "http", host, (unsigned)port);
  if (w < 0 || (size_t)w >= sizeof url) return GZ_STREAM_E_FAILED;

  CURL *e = curl_easy_init();
  if (e == NULL) return GZ_STREAM_E_FAILED;
  bool ok = curl_easy_setopt(e, CURLOPT_URL, url) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_PROTOCOLS_STR, tls ? "https" : "http") == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_CONNECT_ONLY, 1L) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_SSL_VERIFYPEER, 1L) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_SSL_VERIFYHOST, 2L) == CURLE_OK;
  if (c->ca_file != NULL) {
    ok = ok && curl_easy_setopt(e, CURLOPT_CAINFO, c->ca_file) == CURLE_OK;
    ok = ok && curl_easy_setopt(e, CURLOPT_CAPATH, NULL) == CURLE_OK;
  }
  /* set explicitly, so the proxy environment variables are never read;
   * this machine is reached directly */
  ok = ok && curl_easy_setopt(e, CURLOPT_PROXY, c->proxy != NULL ? c->proxy : "") == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_NOPROXY, "localhost,127.0.0.1,::1") == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_SOCKS5_AUTH, (long)CURLAUTH_NONE) == CURLE_OK;
  if (!ok) {
    curl_easy_cleanup(e);
    return GZ_STREAM_E_FAILED;
  }
  CURLcode rc = curl_easy_perform(e);
  if (rc != CURLE_OK) {
    curl_easy_cleanup(e);
    return rc == CURLE_OPERATION_TIMEDOUT ? GZ_STREAM_E_TIMEOUT : GZ_STREAM_E_CONNECT;
  }
  *conn = e;
  return GZ_STREAM_OK;
}

/* Waits until the connection's socket is ready, the deadline passes or the
 * transport is interrupted. */
static gz_stream_result wait_socket(stream_ctx *c, CURL *e, bool for_read, uint64_t deadline) {
  curl_socket_t fd;
  if (curl_easy_getinfo(e, CURLINFO_ACTIVESOCKET, &fd) != CURLE_OK || fd == CURL_SOCKET_BAD)
    return GZ_STREAM_E_CLOSED;
  for (;;) {
    if (atomic_load(&c->interrupted)) return GZ_STREAM_E_FAILED;
    uint64_t now = sc_now_ms(c);
    if (now >= deadline) return GZ_STREAM_E_TIMEOUT;
    uint64_t left = deadline - now;
    struct pollfd p;
    p.fd = fd;
    p.events = for_read ? POLLIN : POLLOUT;
    p.revents = 0;
    int n = poll(&p, 1, (int)(left < POLL_SLICE_MS ? left : POLL_SLICE_MS));
    if (n > 0) return GZ_STREAM_OK;
    if (n < 0 && errno != EINTR) return GZ_STREAM_E_FAILED;
  }
}

static gz_stream_result sc_write(void *ctx, void *conn, const uint8_t *data, size_t len,
                                 uint32_t timeout_ms) {
  stream_ctx *c = ctx;
  CURL *e = conn;
  uint64_t deadline = sc_now_ms(c) + timeout_ms;
  size_t done = 0;
  while (done < len) {
    if (atomic_load(&c->interrupted)) return GZ_STREAM_E_FAILED;
    size_t n = 0;
    CURLcode rc = curl_easy_send(e, data + done, len - done, &n);
    if (rc == CURLE_OK) {
      done += n;
      continue;
    }
    if (rc != CURLE_AGAIN) return GZ_STREAM_E_CLOSED;
    gz_stream_result w = wait_socket(c, e, false, deadline);
    if (w != GZ_STREAM_OK) return w;
  }
  return GZ_STREAM_OK;
}

static gz_stream_result sc_read(void *ctx, void *conn, uint8_t *buf, size_t cap, size_t *got,
                                uint32_t timeout_ms) {
  stream_ctx *c = ctx;
  CURL *e = conn;
  uint64_t deadline = sc_now_ms(c) + timeout_ms;
  *got = 0;
  if (cap == 0) return GZ_STREAM_E_FAILED;
  for (;;) {
    if (atomic_load(&c->interrupted)) return GZ_STREAM_E_FAILED;
    /* asked first, then waited for: TLS may hold bytes the socket no longer
     * shows as readable */
    size_t n = 0;
    CURLcode rc = curl_easy_recv(e, buf, cap, &n);
    if (rc == CURLE_OK) {
      if (n == 0) return GZ_STREAM_E_CLOSED;
      *got = n;
      return GZ_STREAM_OK;
    }
    if (rc != CURLE_AGAIN) return GZ_STREAM_E_CLOSED;
    gz_stream_result w = wait_socket(c, e, true, deadline);
    if (w != GZ_STREAM_OK) return w;
  }
}

static void sc_close(void *ctx, void *conn) {
  (void)ctx;
  if (conn != NULL) curl_easy_cleanup((CURL *)conn);
}

static void sc_sleep_ms(void *ctx, uint32_t ms) {
  stream_ctx *c = ctx;
  struct timespec until;
  if (c == NULL || clock_gettime(CLOCK_MONOTONIC, &until) != 0) return;
  until.tv_sec += (time_t)(ms / 1000u);
  until.tv_nsec += (long)(ms % 1000u) * 1000000L;
  if (until.tv_nsec >= 1000000000L) {
    until.tv_sec += 1;
    until.tv_nsec -= 1000000000L;
  }
  pthread_mutex_lock(&c->mu);
  while (!atomic_load(&c->interrupted)) {
    if (pthread_cond_timedwait(&c->cv, &c->mu, &until) == ETIMEDOUT) break;
  }
  pthread_mutex_unlock(&c->mu);
}

void gz_stream_curl_interrupt(gz_stream *s, bool on) {
  if (s == NULL || s->ctx == NULL || s->open != sc_open) return;
  stream_ctx *c = s->ctx;
  pthread_mutex_lock(&c->mu);
  atomic_store(&c->interrupted, on);
  if (on) pthread_cond_broadcast(&c->cv);
  pthread_mutex_unlock(&c->mu);
}

bool gz_stream_curl_create(gz_stream *out, const gz_stream_curl_config *cfg) {
  if (out == NULL) return false;
  memset(out, 0, sizeof *out);
  if (cfg != NULL && !gz_http_proxy_valid(cfg->proxy)) return false;
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return false;
  stream_ctx *c = calloc(1, sizeof *c);
  if (c == NULL) {
    curl_global_cleanup();
    return false;
  }
  bool ok = true;
  if (cfg != NULL && cfg->ca_file != NULL) ok = (c->ca_file = dup_text(cfg->ca_file)) != NULL;
  if (ok && cfg != NULL && cfg->proxy != NULL && cfg->proxy[0] != '\0')
    ok = (c->proxy = dup_text(cfg->proxy)) != NULL;
  atomic_init(&c->interrupted, false);
  bool mu_ok = ok && pthread_mutex_init(&c->mu, NULL) == 0;
  bool cv_ok = false;
  if (mu_ok) {
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) == 0) {
      cv_ok = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0 &&
              pthread_cond_init(&c->cv, &attr) == 0;
      pthread_condattr_destroy(&attr);
    }
  }
  if (!cv_ok) {
    if (mu_ok) pthread_mutex_destroy(&c->mu);
    free(c->ca_file);
    free(c->proxy);
    free(c);
    curl_global_cleanup();
    return false;
  }
  out->ctx = c;
  out->open = sc_open;
  out->write = sc_write;
  out->read = sc_read;
  out->close = sc_close;
  out->now_ms = sc_now_ms;
  out->sleep_ms = sc_sleep_ms;
  return true;
}

void gz_stream_curl_destroy(gz_stream *s) {
  if (s == NULL || s->ctx == NULL || s->open != sc_open) return;
  stream_ctx *c = s->ctx;
  pthread_cond_destroy(&c->cv);
  pthread_mutex_destroy(&c->mu);
  free(c->ca_file);
  free(c->proxy);
  free(c);
  curl_global_cleanup();
  memset(s, 0, sizeof *s);
}
