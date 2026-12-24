/*
 * The libcurl implementation of gz_stream (chain_electrum.h): libcurl makes
 * the connection (through a socks5h proxy if one is set) and the TLS
 * handshake with the certificate and host name verified, then stops
 * (CURLOPT_CONNECT_ONLY); bytes go through curl_easy_send and curl_easy_recv.
 * The same TLS library and the same settings as the HTTPS transport
 * (http_curl.c): no new dependency. POSIX only.
 *
 * A pinned server (gz_stream_target.pinned) is checked by its public key
 * alone: libcurl's own pin (CURLOPT_PINNEDPUBLICKEY) and, decisively, the
 * key read back from the handshake and hashed here, before any byte is
 * sent. A refused certificate is reported with the key the server showed,
 * read over a second handshake that sends nothing and is closed at once.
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
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <openssl/x509.h>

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

static bool host_is_onion(const char *host) {
  size_t n = strlen(host);
  return n > 6 && strcmp(host + n - 6, ".onion") == 0;
}

/* SHA-256 of the leaf certificate's SubjectPublicKeyInfo (DER), read from
 * libcurl's certificate information of a finished handshake. */
static bool leaf_key_hash(CURL *e, uint8_t out[GZ_HASH_LEN]) {
  struct curl_certinfo *ci = NULL;
  if (curl_easy_getinfo(e, CURLINFO_CERTINFO, &ci) != CURLE_OK || ci == NULL || ci->num_of_certs < 1)
    return false;
  const char *pem = NULL;
  for (struct curl_slist *l = ci->certinfo[0]; l != NULL; l = l->next)
    if (strncmp(l->data, "Cert:", 5) == 0) pem = l->data + 5;
  if (pem == NULL) return false;
  BIO *bio = BIO_new_mem_buf(pem, -1);
  if (bio == NULL) return false;
  X509 *x = PEM_read_bio_X509(bio, NULL, NULL, NULL);
  BIO_free(bio);
  if (x == NULL) return false;
  unsigned char *der = NULL;
  int n = i2d_X509_PUBKEY(X509_get_X509_PUBKEY(x), &der);
  X509_free(x);
  if (n <= 0 || der == NULL) return false;
  SHA256(der, (size_t)n, out);
  OPENSSL_free(der);
  return true;
}

/* The common options of a connection; `verify`: the trust store and the name
 * decide (no pin), else the key alone. */
static bool set_common(stream_ctx *c, CURL *e, const char *url, bool tls, bool verify,
                       uint32_t timeout_ms) {
  bool ok = curl_easy_setopt(e, CURLOPT_URL, url) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_PROTOCOLS_STR, tls ? "https" : "http") == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_CONNECT_ONLY, 1L) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_NOSIGNAL, 1L) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_SSL_VERIFYPEER, verify ? 1L : 0L) == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_SSL_VERIFYHOST, verify ? 2L : 0L) == CURLE_OK;
  if (tls) ok = ok && curl_easy_setopt(e, CURLOPT_CERTINFO, 1L) == CURLE_OK;
  if (verify && c->ca_file != NULL) {
    ok = ok && curl_easy_setopt(e, CURLOPT_CAINFO, c->ca_file) == CURLE_OK;
    ok = ok && curl_easy_setopt(e, CURLOPT_CAPATH, NULL) == CURLE_OK;
  }
  /* set explicitly, so the proxy environment variables are never read;
   * this machine is reached directly */
  ok = ok && curl_easy_setopt(e, CURLOPT_PROXY, c->proxy != NULL ? c->proxy : "") == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_NOPROXY, "localhost,127.0.0.1,::1") == CURLE_OK;
  ok = ok && curl_easy_setopt(e, CURLOPT_SOCKS5_AUTH, (long)CURLAUTH_NONE) == CURLE_OK;
  return ok;
}

/* A handshake that only reads the server's key, for the person to see:
 * nothing is sent, and the connection is closed at once. */
static bool probe_key(stream_ctx *c, const char *url, uint32_t timeout_ms, uint8_t out[GZ_HASH_LEN]) {
  CURL *e = curl_easy_init();
  if (e == NULL) return false;
  bool ok = set_common(c, e, url, true, false, timeout_ms) && curl_easy_perform(e) == CURLE_OK &&
            leaf_key_hash(e, out);
  curl_easy_cleanup(e);
  return ok;
}

static bool cert_refusal(CURLcode rc) {
  return rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_PINNEDPUBKEYNOTMATCH ||
         rc == CURLE_SSL_CACERT_BADFILE || rc == CURLE_SSL_ISSUER_ERROR;
}

static void pin_text(const uint8_t pin[GZ_HASH_LEN], char *out, size_t cap) {
  unsigned char b64[64];
  int n = EVP_EncodeBlock(b64, pin, GZ_HASH_LEN);
  snprintf(out, cap, "sha256//%.*s", n, (const char *)b64);
}

static gz_stream_result sc_open(void *ctx, const gz_stream_target *to, uint32_t timeout_ms, void **conn,
                                uint8_t seen_key[GZ_HASH_LEN], bool *seen) {
  stream_ctx *c = ctx;
  char url[GZ_HOST_MAX + 32];
  *conn = NULL;
  if (seen != NULL) *seen = false;
  if (c == NULL || to == NULL || to->host == NULL || to->port == 0 || timeout_ms == 0)
    return GZ_STREAM_E_FAILED;
  const char *host = to->host;
  bool tls = to->tls;
  if (atomic_load(&c->interrupted)) return GZ_STREAM_E_FAILED;
  /* the host must already be in its one canonical form (letters, digits,
   * '-' and '.', or "[::1]"), so nothing in it can change the URL's meaning */
  char canon[GZ_HOST_MAX];
  if (!gz_host_normalise(host, strlen(host), canon) || strcmp(canon, host) != 0)
    return GZ_STREAM_E_FAILED;
  if (!tls && !gz_host_is_loopback(host)) return GZ_STREAM_E_FAILED; /* plain TCP: this machine only */
  if (to->pinned && !tls) return GZ_STREAM_E_FAILED;
  /* an onion name is never looked up here: only a proxy can reach it */
  if (host_is_onion(host) && c->proxy == NULL) return GZ_STREAM_E_CONNECT;
  int w = snprintf(url, sizeof url, "%s://%s:%u/", tls ? "https" : "http", host, (unsigned)to->port);
  if (w < 0 || (size_t)w >= sizeof url) return GZ_STREAM_E_FAILED;

  CURL *e = curl_easy_init();
  if (e == NULL) return GZ_STREAM_E_FAILED;
  bool ok = set_common(c, e, url, tls, !to->pinned, timeout_ms);
  if (to->pinned) {
    char pin[80];
    pin_text(to->pin, pin, sizeof pin);
    ok = ok && curl_easy_setopt(e, CURLOPT_PINNEDPUBLICKEY, pin) == CURLE_OK;
  }
  if (!ok) {
    curl_easy_cleanup(e);
    return GZ_STREAM_E_FAILED;
  }
  CURLcode rc = curl_easy_perform(e);
  if (rc != CURLE_OK) {
    curl_easy_cleanup(e);
    if (tls && cert_refusal(rc)) {
      if (seen != NULL && seen_key != NULL) *seen = probe_key(c, url, timeout_ms, seen_key);
      return GZ_STREAM_E_CERT;
    }
    return rc == CURLE_OPERATION_TIMEDOUT ? GZ_STREAM_E_TIMEOUT : GZ_STREAM_E_CONNECT;
  }
  uint8_t got[GZ_HASH_LEN];
  bool have = tls && leaf_key_hash(e, got);
  if (to->pinned) {
    /* the key read back from this very handshake decides */
    if (!have || memcmp(got, to->pin, GZ_HASH_LEN) != 0) {
      curl_easy_cleanup(e);
      if (have && seen != NULL && seen_key != NULL) {
        memcpy(seen_key, got, GZ_HASH_LEN);
        *seen = true;
      }
      return GZ_STREAM_E_CERT;
    }
  }
  if (have && seen != NULL && seen_key != NULL) {
    memcpy(seen_key, got, GZ_HASH_LEN);
    *seen = true;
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
