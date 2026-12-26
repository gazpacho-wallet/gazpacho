/* A chain source as a person names it (chain_source.h): the text form, parsed and written back. */
#include "gazpacho/chain_source.h"

#include <stdio.h>
#include <string.h>

const char *gz_source_kind_name(gz_source_kind k) {
  switch (k) {
    case GZ_SOURCE_ESPLORA: return "esplora";
    case GZ_SOURCE_ELECTRUM: return "electrum";
    case GZ_SOURCE_OWN_NODE: return "own-node";
    case GZ_SOURCE_NONE: break;
  }
  return "none";
}

bool gz_source_kind_from_name(const char *name, gz_source_kind *out) {
  static const gz_source_kind all[] = {GZ_SOURCE_ESPLORA, GZ_SOURCE_ELECTRUM, GZ_SOURCE_OWN_NODE};
  for (size_t i = 0; name && i < sizeof all / sizeof all[0]; i++)
    if (strcmp(name, gz_source_kind_name(all[i])) == 0) {
      *out = all[i];
      return true;
    }
  return false;
}

static bool fail(char *why, size_t cap, const char *msg, const char *what) {
  if (why && cap) snprintf(why, cap, "%s%s%s", msg, what ? ": " : "", what ? what : "");
  return false;
}

/* Printable ASCII with no space, comma or quote. */
static bool plain(const char *s, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (s[i] <= ' ' || s[i] > '~' || s[i] == ',' || s[i] == '"' || s[i] == '\\') return false;
  return true;
}

static bool copy_to(char *dst, size_t cap, const char *src, size_t n) {
  if (n >= cap) return false;
  memcpy(dst, src, n);
  dst[n] = 0;
  return true;
}

static bool port_of(const char *s, size_t n, uint16_t *out) {
  unsigned v = 0;
  if (n == 0 || n > 5) return false;
  for (size_t i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
    v = v * 10 + (unsigned)(s[i] - '0');
  }
  if (v == 0 || v > 65535 || (n > 1 && s[0] == '0')) return false;
  *out = (uint16_t)v;
  return true;
}

/* HOST:PORT, with [v6]:PORT; the host put in canonical form. */
static bool host_port(const char *s, size_t n, gz_source_spec *o) {
  size_t colon = n;
  for (size_t i = n; i > 0; i--)
    if (s[i - 1] == ':') {
      colon = i - 1;
      break;
    }
  if (colon == n || colon == 0) return false;
  if (!port_of(s + colon + 1, n - colon - 1, &o->port)) return false;
  if (memchr(s, ':', colon) && !(s[0] == '[' && s[colon - 1] == ']')) return false; /* a bare v6 needs [] */
  return gz_host_normalise(s, colon, o->host);
}

static bool hex_pin(const char *s, size_t n, uint8_t out[GZ_HASH_LEN]) {
  size_t got = 0;
  if (n != 2 * GZ_HASH_LEN) return false;
  for (size_t i = 0; i < n; i++)
    if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false; /* lowercase only */
  return gz_hex_decode(s, n, out, GZ_HASH_LEN, &got) && got == GZ_HASH_LEN;
}

/* Bytes as they are (a digest, not a block hash): lowercase hex. */
static void hex_of(const uint8_t *b, size_t n, char *out) {
  static const char d[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) {
    out[2 * i] = d[b[i] >> 4];
    out[2 * i + 1] = d[b[i] & 15];
  }
  out[2 * n] = 0;
}

static bool onoff(const char *v, size_t n, bool *out) {
  if (n == 2 && !memcmp(v, "on", 2)) *out = true;
  else if (n == 3 && !memcmp(v, "off", 3)) *out = false;
  else return false;
  return true;
}

bool gz_source_parse(gz_source_kind kind, const char *text, gz_source_spec *o, char *why, size_t why_cap) {
  size_t len, n;
  const char *p, *end;
  bool tls_set = false;
  memset(o, 0, sizeof *o);
  if (why && why_cap) why[0] = 0;
  if (!text) return fail(why, why_cap, "no source given", NULL);
  len = strlen(text);
  if (len == 0 || len >= GZ_SOURCE_TEXT_MAX) return fail(why, why_cap, "a source is 1 to 1023 characters", NULL);
  o->kind = kind;
  o->tls = kind == GZ_SOURCE_ELECTRUM;
  end = text + len;
  n = strcspn(text, ",");
  if (!plain(text, n)) return fail(why, why_cap, "the address has a space, a quote or a control character", NULL);
  switch (kind) {
    case GZ_SOURCE_ESPLORA:
      if (!copy_to(o->url, sizeof o->url, text, n)) return fail(why, why_cap, "the URL is longer than 200", NULL);
      if (strncmp(o->url, "https://", 8) != 0 && strncmp(o->url, "http://", 7) != 0)
        return fail(why, why_cap, "an Esplora source is an https:// address (http:// to this machine only)", NULL);
      {
        /* no name or password in the address, no query or fragment (a key there would be stored and shown) */
        const char *auth = strstr(o->url, "://") + 3;
        if (memchr(auth, '@', strcspn(auth, "/")) != NULL)
          return fail(why, why_cap, "an Esplora address never carries a name or a password", NULL);
        if (strpbrk(o->url, "?#") != NULL)
          return fail(why, why_cap, "an Esplora address has no query or fragment (a key in it would be shown)", NULL);
      }
      break;
    case GZ_SOURCE_ELECTRUM:
      if (!host_port(text, n, o)) return fail(why, why_cap, "an Electrum source is HOST:PORT", NULL);
      break;
    case GZ_SOURCE_OWN_NODE:
      if (n > 5 && !memcmp(text, "unix:", 5)) {
        if (text[5] != '/' || !copy_to(o->unix_path, sizeof o->unix_path, text + 5, n - 5))
          return fail(why, why_cap, "unix: takes an absolute path of at most 107 characters", NULL);
      } else if (!host_port(text, n, o)) {
        return fail(why, why_cap, "an own node is HOST:PORT or unix:/PATH", NULL);
      }
      break;
    case GZ_SOURCE_NONE:
    default: return fail(why, why_cap, "unknown kind of source", NULL);
  }
  for (p = text + n; p < end;) {
    const char *k, *v, *eq;
    size_t kn, vn;
    p++; /* the comma */
    n = (size_t)(end - p);
    {
      const char *c = memchr(p, ',', n);
      if (c) n = (size_t)(c - p);
    }
    k = p;
    eq = memchr(k, '=', n);
    if (!eq) return fail(why, why_cap, "an option is key=value", NULL);
    kn = (size_t)(eq - k);
    v = eq + 1;
    vn = n - kn - 1;
    p += n;
    if (vn == 0 || !plain(v, vn)) return fail(why, why_cap, "an option's value is empty or has a space or a quote", NULL);
#define KEY(s) (kn == sizeof(s) - 1 && !memcmp(k, s, kn))
    if (KEY("operator")) {
      if (!copy_to(o->operator_id, sizeof o->operator_id, v, vn) || !gz_operator_name_valid(o->operator_id))
        return fail(why, why_cap, "operator: lowercase letters, digits, '.' and '-'", NULL);
    } else if (KEY("tls") && kind != GZ_SOURCE_ESPLORA) {
      if (!onoff(v, vn, &o->tls)) return fail(why, why_cap, "tls is on or off", NULL);
      tls_set = true;
    } else if (KEY("pin") && kind == GZ_SOURCE_ELECTRUM) {
      if (!hex_pin(v, vn, o->pin)) return fail(why, why_cap, "pin is the key's SHA-256, 64 lowercase hex digits", NULL);
      o->pinned = true;
    } else if (KEY("cookie") && kind == GZ_SOURCE_OWN_NODE) {
      if (v[0] != '/' || !copy_to(o->cookie_path, sizeof o->cookie_path, v, vn))
        return fail(why, why_cap, "cookie takes an absolute path", NULL);
    } else if (KEY("user") && kind == GZ_SOURCE_OWN_NODE) {
      if (!copy_to(o->rpc_user, sizeof o->rpc_user, v, vn) || memchr(v, ':', vn))
        return fail(why, why_cap, "user is at most 63 characters, with no ':'", NULL);
    } else if (KEY("password-file") && kind == GZ_SOURCE_OWN_NODE) {
      if (v[0] != '/' || !copy_to(o->password_file, sizeof o->password_file, v, vn))
        return fail(why, why_cap, "password-file takes an absolute path", NULL);
    } else if (KEY("password") && kind == GZ_SOURCE_OWN_NODE) {
      /* never taken: a password in a command line or a stored setting can be read by others */
      return fail(why, why_cap, "a password is never given here: put it in a file closed to others and give "
                                "password-file=/PATH", NULL);
    } else if (KEY("remote") && kind == GZ_SOURCE_OWN_NODE) {
      if (vn != 3 || memcmp(v, "yes", 3)) return fail(why, why_cap, "remote is yes", NULL);
      o->allow_remote = true;
    } else {
      return fail(why, why_cap, "unknown option for this kind of source", NULL);
    }
#undef KEY
  }
  (void)tls_set;
  if (kind == GZ_SOURCE_OWN_NODE) {
    bool cookie = o->cookie_path[0] != 0, user = o->rpc_user[0] != 0;
    if (cookie == user) return fail(why, why_cap, "an own node takes cookie=/PATH, or user=NAME with password-file=/PATH", NULL);
    if (user != (o->password_file[0] != 0)) return fail(why, why_cap, "user=NAME goes with password-file=/PATH", NULL);
  }
  if (kind == GZ_SOURCE_ELECTRUM && o->pinned && !o->tls)
    return fail(why, why_cap, "a pin needs tls=on", NULL);
  return true;
}

void gz_source_address(const gz_source_spec *s, char *out, size_t cap) {
  if (!cap) return;
  switch (s->kind) {
    case GZ_SOURCE_ESPLORA: snprintf(out, cap, "%s", s->url); return;
    case GZ_SOURCE_ELECTRUM:
    case GZ_SOURCE_OWN_NODE:
      if (s->unix_path[0]) snprintf(out, cap, "unix:%s", s->unix_path);
      else snprintf(out, cap, "%s:%u", s->host, (unsigned)s->port);
      return;
    case GZ_SOURCE_NONE: break;
  }
  out[0] = 0;
}

bool gz_source_format(const gz_source_spec *s, char *out, size_t cap) {
  char addr[GZ_SOURCE_URL_MAX + 16], hex[2 * GZ_HASH_LEN + 1];
  int n;
  size_t used;
  if (!cap) return false;
  gz_source_address(s, addr, sizeof addr);
  n = snprintf(out, cap, "%s", addr);
  if (n < 0 || (size_t)n >= cap) return false;
  used = (size_t)n;
#define ADD(...)                                                     \
  do {                                                               \
    n = snprintf(out + used, cap - used, __VA_ARGS__);               \
    if (n < 0 || (size_t)n >= cap - used) return false;              \
    used += (size_t)n;                                               \
  } while (0)
  if (s->kind == GZ_SOURCE_ELECTRUM) {
    ADD(",tls=%s", s->tls ? "on" : "off");
    if (s->pinned) {
      hex_of(s->pin, GZ_HASH_LEN, hex);
      ADD(",pin=%s", hex);
    }
  }
  if (s->kind == GZ_SOURCE_OWN_NODE) {
    if (s->cookie_path[0]) ADD(",cookie=%s", s->cookie_path);
    if (s->rpc_user[0]) ADD(",user=%s,password-file=%s", s->rpc_user, s->password_file);
    if (s->allow_remote) ADD(",remote=yes");
    if (s->tls) ADD(",tls=on");
  }
  if (s->operator_id[0]) ADD(",operator=%s", s->operator_id);
#undef ADD
  return true;
}

bool gz_source_same_server(const gz_source_spec *a, const gz_source_spec *b) {
  char x[GZ_SOURCE_URL_MAX + 16], y[GZ_SOURCE_URL_MAX + 16];
  if (a->kind != b->kind) return false;
  gz_source_address(a, x, sizeof x);
  gz_source_address(b, y, sizeof y);
  return strcmp(x, y) == 0;
}
