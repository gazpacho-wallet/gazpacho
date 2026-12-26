/* SPDX-License-Identifier: MIT */
/* The diagnostic trace: builder, ring, writer thread, segments, reader
 * (spec/diagnostics.md 4, 9, 10). See diag.h. */
#define _GNU_SOURCE
#include "diag.h"

#include "gz_storage_crypto.h"
#include "gzp.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SCHEMA 1
#define MARKER_LEN 33 /* "GZDIAGR1", run (16), start ms (8), unlocked (1) */
#define BIG_NUMBER (1ull << 53)

/* ---- clocks ------------------------------------------------------------------ */
static uint64_t now_wall_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}
static uint64_t now_mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}
static void nap_ms(long ms)
{
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}

/* ---- the ring (a bounded queue, D. Vyukov's: one CAS per record) ------------- */
/* A cell starts on a cache line, so its seq and the record's header share
 * the first line and a typical record takes four (DG-T6). */
typedef struct {
    _Alignas(64) _Atomic uint64_t seq;
    gzd_entry_t e;
} cell_t;

/* The ring's state, in three cache lines by who writes them (DG-T6): what
 * every entry reads and nobody writes while the run lasts; the ticket, which
 * the producers take; and the writer thread's position and the drop counts.
 * In one line, each record the writer took moved the line the producers read
 * to the writer's core, and the next entry waited for it. */
static struct {
    _Alignas(64) _Atomic int on; /* entries are made */
    _Atomic int failed;      /* the writer failed: nothing more this run */
    cell_t *cells;
    uint64_t mask;
    uint64_t base; /* the producers' position when the ring was made (lap0) */
    uint64_t mono0;
    uint8_t run[16];
    int have_run;
    /* The ticket: the ring's producer position (low 40 bits) and the number
     * of seqs given without a slot (drops, the writer's own entries; high 24
     * bits). One CAS takes both a slot and seq = position + drops + 1, so seq
     * order is ring order: the writer places entries in rising seq (9.7)
     * whatever the threads. Past 2^24 drops a drop takes no seq (no gap). */
    _Alignas(64) _Atomic uint64_t enq;
    _Alignas(64) uint64_t deq; /* the consumer's (writer thread only) */
    uint64_t faulted;          /* first lap: the cells below it are mapped (writer thread only) */
    _Atomic uint64_t dropped, drop_first, drop_last, dropped_total;
} R;

/* ---- the writer's state (writer thread, and under W.mu for requests) --------- */
static struct {
    pthread_t th;
    int running;
    pthread_mutex_t mu;
    /* requests, under mu */
    int req_key, req_new_segment, req_discard, req_stop;
    uint8_t key_vault[16], key_dpk[32];
    _Atomic int stall, fail_writes;
    _Atomic uint64_t flush_req, flush_done;
    /* the writer thread's own */
    char dir[PATH_MAX];
    gzd_config_t cfg;
    int have_key;
    uint8_t vault_id[16], dpk[32];
    int seg_fd;
    uint64_t seg_off, seg_number, next_number, frame_no;
    gz_sc_framekey_t *kt;
    char *frame;
    size_t frame_len;
    char *held;
    size_t held_len;
    uint64_t held_lost;
    uint64_t last_flush, last_sync;
    int unsynced;
    _Atomic int state;
} W = {.mu = PTHREAD_MUTEX_INITIALIZER, .seg_fd = -1};

/* R.on's copy for gzd_on() (diag.h), on a line of its own; set with it. */
_Alignas(64) _Atomic int gzd_live;
uint64_t gzd_dropped(void) { return atomic_load(&R.dropped_total); }
gzd_state_t gzd_state(void) { return (gzd_state_t)atomic_load(&W.state); }
const uint8_t *gzd_run_id(void) { return R.run; }

/* ---- making entries ------------------------------------------------------------ */
#ifndef GZD_OFF_CONSTANT_
int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)
{
    if (!atomic_load_explicit(&R.on, memory_order_acquire) || (unsigned)type >= GZD_T__COUNT)
        return 0;
    e->type = (uint16_t)type;
    e->nf = e->ns = e->cut = e->bad = 0;
    e->present = 0;
    e->cause = cause.seq;
    e->corr = cause.corr;
    e->ids[0] = e->ids[1] = e->ids[2] = -1;
    return 1;
}
#endif

void gzd_ids(gzd_entry_t *e, int64_t factory, int64_t lobby, int64_t channel)
{
    e->ids[0] = factory;
    e->ids[1] = lobby;
    e->ids[2] = channel;
}

/* The number kinds: GZD_K_U64's builder fills any of them. */
static int is_number_kind(int k)
{
    return k == GZD_K_U64 || k == GZD_K_ENUM || k == GZD_K_SAT || k == GZD_K_MSAT || k == GZD_K_HEIGHT ||
           k == GZD_K_WALL_MS || k == GZD_K_MS || k == GZD_K_US || k == GZD_K_SIZE || k == GZD_K_FEE ||
           k == GZD_K_LOCAL_ID;
}

/* The builders' copy of the table (DG-T6): per type, one word per field,
 * made once from gzd_types: its kind, whether it may be left out, whether it
 * is a number kind, and for an enumeration how many names it has. The same
 * checks as against gzd_types, but a type's fields are one or two cache lines
 * instead of a line per few fields and the names list walked per value, and
 * between two steps all of it has left the cache. */
#define FD_KIND 0xffu
#define FD_OPT 0x100u
#define FD_NUM 0x200u
#define FD_NONE 0x400u /* in f[0]: a type the copy cannot hold, never made */
#define FD_NAMES_SHIFT 16
typedef struct {
    _Alignas(64) uint32_t f[GZD_MAX_FIELDS];
} fdesc_t;
static fdesc_t FD[GZD_T__COUNT];
static uint8_t FDN[GZD_T__COUNT]; /* fields per type; 0 for a type the copy cannot hold */
static pthread_once_t fd_once = PTHREAD_ONCE_INIT;
static _Atomic int fd_ready;

static void fd_build(void)
{
    for (unsigned t = 0; t < GZD_T__COUNT; t++) {
        const gzd_type_info_t *ti = &gzd_types[t];
        if (ti->n > GZD_MAX_FIELDS) {
            FD[t].f[0] = FD_NONE; /* off[] holds GZD_MAX_FIELDS: never made */
            continue;
        }
        for (unsigned f = 0; f < ti->n; f++) {
            const gzd_field_t *fi = &ti->fields[f];
            uint32_t w = fi->kind;
            if (fi->optional)
                w |= FD_OPT;
            if (is_number_kind(fi->kind))
                w |= FD_NUM;
            if (fi->kind == GZD_K_ENUM) {
                uint32_t n = 0;
                while (fi->names[n] && n < 0xffffu)
                    n++;
                w |= n << FD_NAMES_SHIFT;
            }
            FD[t].f[f] = w;
        }
        FDN[t] = ti->n;
    }
    atomic_store_explicit(&fd_ready, 1, memory_order_release);
}

/* The next field's word; *more is 0 past the type's last field. */
static inline uint32_t next_field(const gzd_entry_t *e, int *more)
{
    if (!atomic_load_explicit(&fd_ready, memory_order_acquire))
        pthread_once(&fd_once, fd_build);
    *more = e->nf < FDN[e->type];
    return *more ? FD[e->type].f[e->nf] : 0;
}

/* The next field, if it is of kind k (or any of the number kinds for
 * GZD_K_U64), with `slots` slots free; NULL marks the entry bad or cut. */
static uint64_t *field(gzd_entry_t *e, int kind, unsigned slots)
{
    int more;
    uint32_t w = next_field(e, &more);
    if (!more) {
        e->bad = 1;
        return NULL;
    }
    int ok = kind == GZD_K_U64 ? (w & FD_NUM) != 0 : (int)(w & FD_KIND) == kind;
    if (!ok) {
        e->bad = 1;
        return NULL;
    }
    unsigned f = e->nf++;
    if (e->cut || e->ns + slots > GZD_SLOTS) {
        e->cut = 1; /* cut at a field boundary (8.2) */
        return NULL;
    }
    e->off[f] = e->ns;
    e->ns = (uint8_t)(e->ns + slots);
    e->present |= 1ull << f;
    return &e->v[e->off[f]];
}

void gzd_skip(gzd_entry_t *e)
{
    int more;
    uint32_t w = next_field(e, &more);
    if (!more || !(w & FD_OPT)) {
        e->bad = 1;
        return;
    }
    e->nf++;
}

void gzd_skip_n(gzd_entry_t *e, unsigned n)
{
    while (n-- && !e->bad)
        gzd_skip(e);
}

void gzd_u64(gzd_entry_t *e, uint64_t v)
{
    int more;
    uint32_t w = next_field(e, &more);
    if (more && (w & FD_KIND) == GZD_K_ENUM && v >= (w >> FD_NAMES_SHIFT)) {
        e->bad = 1;
        return;
    }
    uint64_t *p = field(e, GZD_K_U64, 1);
    if (p)
        *p = v;
}

void gzd_i64(gzd_entry_t *e, int64_t v)
{
    uint64_t *p = field(e, GZD_K_I64, 1);
    if (p)
        *p = (uint64_t)v;
}

void gzd_bool(gzd_entry_t *e, int v)
{
    uint64_t *p = field(e, GZD_K_BOOL, 1);
    if (p)
        *p = v ? 1 : 0;
}

void gzd_hash(gzd_entry_t *e, const uint8_t internal[32])
{
    int more;
    uint32_t w = next_field(e, &more);
    int k = more && (w & FD_KIND) == GZD_K_BLOCK_HASH ? GZD_K_BLOCK_HASH : GZD_K_TXID;
    uint64_t *p = field(e, k, 4);
    if (!p)
        return;
    uint8_t *b = (uint8_t *)p;
    for (int i = 0; i < 32; i++)
        b[i] = internal[31 - i];
}

void gzd_outpoint(gzd_entry_t *e, const uint8_t txid_internal[32], uint32_t index)
{
    uint64_t *p = field(e, GZD_K_OUTPOINT, 5);
    if (!p)
        return;
    uint8_t *b = (uint8_t *)p;
    for (int i = 0; i < 32; i++)
        b[i] = txid_internal[31 - i];
    p[4] = index;
}

void gzd_script(gzd_entry_t *e, const uint8_t *s, size_t len)
{
    if (len > 80) {
        e->bad = 1;
        return;
    }
    uint64_t *p = field(e, GZD_K_SCRIPT, 1 + (unsigned)((len + 7) / 8));
    if (!p)
        return;
    p[0] = len;
    if (len)
        memcpy(p + 1, s, len);
}

void gzd_id8(gzd_entry_t *e, const uint8_t b[8])
{
    int more;
    uint32_t w = next_field(e, &more);
    int k = more && (w & FD_KIND) == GZD_K_PEER_ID ? GZD_K_PEER_ID : GZD_K_DIGEST8;
    uint64_t *p = field(e, k, 1);
    if (p)
        memcpy(p, b, 8);
}

void gzd_list_id8(gzd_entry_t *e, const uint8_t (*b)[8], size_t n)
{
    if (n > GZD_LIST_MAX) {
        e->bad = 1;
        return;
    }
    uint64_t *p = field(e, GZD_K_LIST_DIGEST8, 1 + (unsigned)n);
    if (!p)
        return;
    p[0] = n;
    for (size_t i = 0; i < n; i++)
        memcpy(p + 1 + i, b[i], 8);
}

void gzd_list_u32(gzd_entry_t *e, const uint32_t *v, size_t n)
{
    if (n > GZD_LIST_MAX) {
        e->bad = 1;
        return;
    }
    uint64_t *p = field(e, GZD_K_LIST_U32, 1 + (unsigned)((n + 1) / 2));
    if (!p)
        return;
    p[0] = n;
    if (n)
        memcpy(p + 1, v, n * sizeof *v);
}

#define POS_BITS 40
#define POS_MASK ((1ull << POS_BITS) - 1)
#define DROPS_MAX ((1ull << (64 - POS_BITS)) - 1)

/* A seq with no slot (a drop, the writer's own entry): 0 once the drop part
 * of the ticket is full. */
static uint64_t ticket_noslot(void)
{
    uint64_t t = atomic_load(&R.enq);
    for (;;) {
        uint64_t d = t >> POS_BITS;
        if (d >= DROPS_MAX)
            return 0;
        if (atomic_compare_exchange_weak(&R.enq, &t, t + (1ull << POS_BITS)))
            return (t & POS_MASK) + d + 1;
    }
}

/* The cell a few entries ahead of the producers' position is fetched for
 * writing as each entry is placed: the cells are cold (last touched a lap
 * ago), and an entry otherwise waited on memory for its cell (DG-T6). A
 * hint only: it changes no state. */
#define PREFETCH_AHEAD 8
static void prefetch_cell(uint64_t pos)
{
    const char *p = (const char *)&R.cells[pos & R.mask];
    __builtin_prefetch(p, 1, 3);
    __builtin_prefetch(p + 64, 1, 3);
    __builtin_prefetch(p + 128, 1, 3);
    __builtin_prefetch(p + 192, 1, 3);
}

/* A cell holds its seq less lap0 of its position: the seq it held when the
 * ring was made. A cell no entry has reached so reads 0, as a fresh anonymous
 * page does, and the ring needs no pass at its start: a pass over every cell
 * made all of it resident (16,384 cells, 11 MB) in every process, used or
 * not, and an idle node held what it could use rather than what it used
 * (program_idle_memory, program_big_factory's per-process bound). */
static inline uint64_t lap0(uint64_t pos)
{
    return R.base + ((pos - R.base) & R.mask);
}

/* The bytes of a record in use: everything before the value slots, and the
 * slots its fields took. Only these are copied into and out of the ring: a
 * whole record is 648 bytes, a typical one under 200, and the ring's cells
 * are cold memory, so each line written costs (DG-T6). Every reader goes
 * through off[] for a field in present, which never points past ns. */
static size_t entry_used(const gzd_entry_t *e)
{
    unsigned ns = e->ns <= GZD_SLOTS ? e->ns : GZD_SLOTS;
    return offsetof(gzd_entry_t, v) + (size_t)ns * sizeof e->v[0];
}

gzd_ref_t gzd_end(gzd_entry_t *e)
{
    gzd_ref_t none = {0, 0};
    int more;
    (void)next_field(e, &more); /* the type's field count, from the builders' copy */
    if (e->bad || more || (FD[e->type].f[0] & FD_NONE))
        return none; /* a misuse: never written half-made */
    if (!atomic_load_explicit(&R.on, memory_order_acquire) || !R.cells)
        return none;
    e->t_ms = now_wall_ms();
    e->mono_ms = now_mono_ms() - R.mono0;
    memcpy(e->run, R.run, 16);
    uint64_t t = atomic_load_explicit(&R.enq, memory_order_relaxed);
    for (;;) {
        uint64_t pos = t & POS_MASK, d = t >> POS_BITS;
        cell_t *c = &R.cells[pos & R.mask];
        uint64_t b = lap0(pos);
        uint64_t cs = atomic_load_explicit(&c->seq, memory_order_acquire) + b;
        int64_t dif = (int64_t)(cs - pos);
        if (dif == 0) {
            if (atomic_compare_exchange_weak_explicit(&R.enq, &t, t + 1, memory_order_relaxed,
                                                      memory_order_relaxed)) {
                e->seq = pos + d + 1;
                if (!e->cause)
                    e->corr = e->seq;
                memcpy(&c->e, e, entry_used(e));
                atomic_store_explicit(&c->seq, pos + 1 - b, memory_order_release);
                prefetch_cell(pos + PREFETCH_AHEAD);
                return (gzd_ref_t){e->seq, e->corr};
            }
        } else if (dif < 0) {
            /* Full: dropped and counted (10.2); its seq is a gap. */
            uint64_t seq = ticket_noslot();
            atomic_fetch_add(&R.dropped, 1);
            atomic_fetch_add(&R.dropped_total, 1);
            if (seq) {
                uint64_t zero = 0;
                atomic_compare_exchange_strong(&R.drop_first, &zero, seq);
                atomic_store(&R.drop_last, seq);
            }
            return (gzd_ref_t){seq, e->cause ? e->corr : seq};
        } else {
            t = atomic_load_explicit(&R.enq, memory_order_relaxed);
        }
    }
}

/* The writer thread's take: 1 and the next record, or 0. */
static int ring_take(gzd_entry_t *out)
{
    cell_t *c = &R.cells[R.deq & R.mask];
    uint64_t b = lap0(R.deq);
    uint64_t cs = atomic_load_explicit(&c->seq, memory_order_acquire) + b;
    if (cs != R.deq + 1)
        return 0;
    memcpy(out, &c->e, entry_used(&c->e));
    atomic_store_explicit(&c->seq, R.deq + R.mask + 1 - b, memory_order_release);
    R.deq++;
    return 1;
}

/* ---- formatting ------------------------------------------------------------------- */
typedef struct {
    char *p;
    size_t n, cap;
    int over;
} buf_t;

static void put(buf_t *b, const char *s, size_t n)
{
    if (b->over || b->n + n > b->cap) {
        b->over = 1;
        return;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
}
static void puts_(buf_t *b, const char *s) { put(b, s, strlen(s)); }
static void put_u64(buf_t *b, uint64_t v)
{
    char t[32];
    int n = v >= BIG_NUMBER ? snprintf(t, sizeof t, "\"%llu\"", (unsigned long long)v)
                            : snprintf(t, sizeof t, "%llu", (unsigned long long)v);
    put(b, t, (size_t)n);
}
static void put_i64(buf_t *b, int64_t v)
{
    char t[32];
    int n;
    if (v >= (int64_t)BIG_NUMBER || v <= -(int64_t)BIG_NUMBER)
        n = snprintf(t, sizeof t, "\"%lld\"", (long long)v);
    else
        n = snprintf(t, sizeof t, "%lld", (long long)v);
    put(b, t, (size_t)n);
}
static void put_hex(buf_t *b, const uint8_t *p, size_t n)
{
    static const char hx[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        char t[2] = {hx[p[i] >> 4], hx[p[i] & 15]};
        put(b, t, 2);
    }
}

/* A pseudonym: "<kind>:" and 16 hex digits of HMAC-SHA256(key, kind || value). */
static void put_pseudonym(buf_t *b, const gzd_redact_t *r, const char *kind, const uint8_t *v, size_t n)
{
    uint8_t mac[32];
    unsigned ml = 0;
    uint8_t msg[64];
    size_t kl = strlen(kind);
    memcpy(msg, kind, kl);
    memcpy(msg + kl, v, n);
    HMAC(EVP_sha256(), r->key, 32, msg, kl + n, mac, &ml);
    puts_(b, "\"");
    puts_(b, kind);
    puts_(b, ":");
    put_hex(b, mac, 8);
    puts_(b, "\"");
    OPENSSL_cleanse(msg, sizeof msg);
}

static uint64_t bucket(uint64_t v)
{
    /* two significant digits, rounded down (182,400 -> 180,000) */
    uint64_t p = 1;
    while (v / p >= 100)
        p *= 10;
    return v / p * p;
}

static const char *const KIND_PSEUDO[GZD_K__COUNT] = {
    [GZD_K_TXID] = "txid", [GZD_K_OUTPOINT] = "outpoint", [GZD_K_BLOCK_HASH] = "block",
    [GZD_K_SCRIPT] = "script", [GZD_K_PEER_ID] = "peer", [GZD_K_DIGEST8] = "digest",
    [GZD_K_LIST_DIGEST8] = "digest",
};

static void put_value(buf_t *b, const gzd_field_t *f, const uint64_t *p, const gzd_redact_t *r)
{
    const uint8_t *bytes = (const uint8_t *)p;
    switch ((gzd_kind_t)f->kind) {
    case GZD_K_U64:
    case GZD_K_MS:
    case GZD_K_US:
    case GZD_K_LOCAL_ID:
    case GZD_K_SIZE:
    case GZD_K_FEE:
        put_u64(b, p[0]);
        break;
    case GZD_K_SAT:
    case GZD_K_MSAT:
        put_u64(b, r ? bucket(p[0]) : p[0]);
        break;
    case GZD_K_HEIGHT:
        if (r) {
            char t[32];
            int n = snprintf(t, sizeof t, "\"h+%llu\"",
                             (unsigned long long)(p[0] >= r->first_height ? p[0] - r->first_height : 0));
            put(b, t, (size_t)n);
        } else {
            put_u64(b, p[0]);
        }
        break;
    case GZD_K_WALL_MS:
        if (r)
            put_i64(b, ((int64_t)p[0] - (int64_t)r->first_t_ms) / 1000 * 1000);
        else
            put_u64(b, p[0]);
        break;
    case GZD_K_I64:
        put_i64(b, (int64_t)p[0]);
        break;
    case GZD_K_BOOL:
        puts_(b, p[0] ? "true" : "false");
        break;
    case GZD_K_ENUM:
        puts_(b, "\"");
        puts_(b, f->names[p[0]]);
        puts_(b, "\"");
        break;
    case GZD_K_TXID:
    case GZD_K_BLOCK_HASH:
        if (r) {
            put_pseudonym(b, r, KIND_PSEUDO[f->kind], bytes, 32);
        } else {
            puts_(b, "\"");
            put_hex(b, bytes, 32);
            puts_(b, "\"");
        }
        break;
    case GZD_K_OUTPOINT:
        if (r) {
            uint8_t v[36];
            memcpy(v, bytes, 32);
            v[32] = (uint8_t)(p[4] >> 24); v[33] = (uint8_t)(p[4] >> 16);
            v[34] = (uint8_t)(p[4] >> 8); v[35] = (uint8_t)p[4];
            put_pseudonym(b, r, "outpoint", v, 36);
        } else {
            char t[16];
            puts_(b, "\"");
            put_hex(b, bytes, 32);
            int n = snprintf(t, sizeof t, ":%u\"", (unsigned)p[4]);
            put(b, t, (size_t)n);
        }
        break;
    case GZD_K_SCRIPT:
        if (r) {
            put_pseudonym(b, r, "script", (const uint8_t *)(p + 1), (size_t)p[0]);
        } else {
            puts_(b, "\"");
            put_hex(b, (const uint8_t *)(p + 1), (size_t)p[0]);
            puts_(b, "\"");
        }
        break;
    case GZD_K_PEER_ID:
    case GZD_K_DIGEST8:
        if (r) {
            put_pseudonym(b, r, KIND_PSEUDO[f->kind], bytes, 8);
        } else {
            puts_(b, "\"");
            put_hex(b, bytes, 8);
            puts_(b, "\"");
        }
        break;
    case GZD_K_LIST_DIGEST8:
        puts_(b, "[");
        for (uint64_t i = 0; i < p[0]; i++) {
            if (i)
                puts_(b, ",");
            if (r) {
                put_pseudonym(b, r, "digest", (const uint8_t *)(p + 1 + i), 8);
            } else {
                puts_(b, "\"");
                put_hex(b, (const uint8_t *)(p + 1 + i), 8);
                puts_(b, "\"");
            }
        }
        puts_(b, "]");
        break;
    case GZD_K_LIST_U32: {
        const uint32_t *u = (const uint32_t *)(p + 1);
        puts_(b, "[");
        for (uint64_t i = 0; i < p[0]; i++) {
            if (i)
                puts_(b, ",");
            put_u64(b, u[i]);
        }
        puts_(b, "]");
        break;
    }
    case GZD_K__COUNT:
        b->over = 1;
        break;
    }
}

static void put_id(buf_t *b, int64_t v)
{
    if (v < 0)
        puts_(b, "null");
    else
        put_u64(b, (uint64_t)v);
}

size_t gzd_format(const gzd_entry_t *e, const gzd_redact_t *r, char *out, size_t cap)
{
    if (e->type >= GZD_T__COUNT)
        return 0;
    const gzd_type_info_t *t = &gzd_types[e->type];
    size_t lim = cap < GZD_ENTRY_MAX ? cap : GZD_ENTRY_MAX;
    buf_t b = {out, 0, lim, 0};
    puts_(&b, "{\"v\":1,\"run\":\"");
    put_hex(&b, e->run, 16);
    puts_(&b, "\",\"seq\":");
    put_u64(&b, e->seq);
    puts_(&b, ",\"t_ms\":");
    if (r)
        put_i64(&b, ((int64_t)e->t_ms - (int64_t)r->first_t_ms) / 1000 * 1000);
    else
        put_u64(&b, e->t_ms);
    puts_(&b, ",\"mono_ms\":");
    put_u64(&b, e->mono_ms);
    puts_(&b, ",\"c\":\"");
    puts_(&b, gzd_component_names[t->component]);
    puts_(&b, "\",\"type\":\"");
    puts_(&b, t->name);
    puts_(&b, "\",\"corr\":");
    put_u64(&b, e->corr);
    if (e->cause) {
        puts_(&b, ",\"cause\":");
        put_u64(&b, e->cause);
    }
    puts_(&b, ",\"factory\":");
    put_id(&b, e->ids[0]);
    puts_(&b, ",\"lobby\":");
    put_id(&b, e->ids[1]);
    puts_(&b, ",\"channel\":");
    put_id(&b, e->ids[2]);
    if (b.over)
        return 0;
    int cut = e->cut;
    for (unsigned f = 0; f < t->n; f++) {
        if (!(e->present >> f & 1))
            continue;
        const gzd_field_t *fd = &t->fields[f];
        if (r && (fd->kind == GZD_K_SIZE || fd->kind == GZD_K_FEE))
            continue; /* dropped when redacted (B-M8) */
        size_t mark = b.n;
        puts_(&b, ",\"");
        puts_(&b, fd->name);
        puts_(&b, "\":");
        put_value(&b, fd, &e->v[e->off[f]], r);
        /* room for ,"cut":true} */
        if (b.over || b.n + 12 > lim) {
            b.n = mark;
            b.over = 0;
            cut = 1;
            break;
        }
    }
    if (cut)
        puts_(&b, ",\"cut\":true");
    puts_(&b, "}");
    return b.over ? 0 : b.n;
}

/* ---- parsing and validation (9.7) ---------------------------------------------- */
typedef struct {
    const char *p, *end;
} rd_t;

static int lit(rd_t *r, const char *s)
{
    size_t n = strlen(s);
    if ((size_t)(r->end - r->p) < n || memcmp(r->p, s, n) != 0)
        return 0;
    r->p += n;
    return 1;
}

/* A JSON number as written by put_u64: no sign, no leading zero, below 2^53;
 * or a decimal string at or above 2^53. */
static int rd_u64(rd_t *r, uint64_t *v)
{
    int quoted = lit(r, "\"");
    const char *s = r->p;
    uint64_t x = 0;
    while (r->p < r->end && *r->p >= '0' && *r->p <= '9') {
        unsigned d = (unsigned)(*r->p - '0');
        if (x > (UINT64_MAX - d) / 10)
            return 0;
        x = x * 10 + d;
        r->p++;
    }
    size_t n = (size_t)(r->p - s);
    if (n == 0 || (n > 1 && *s == '0'))
        return 0;
    if (quoted ? (!lit(r, "\"") || x < BIG_NUMBER) : x >= BIG_NUMBER)
        return 0;
    *v = x;
    return 1;
}

static int rd_i64(rd_t *r, int64_t *v)
{
    int quoted = lit(r, "\"");
    int neg = lit(r, "-");
    rd_t q = *r;
    uint64_t x;
    /* the magnitude, unquoted for the digit rule */
    const char *s = q.p;
    uint64_t m = 0;
    while (q.p < q.end && *q.p >= '0' && *q.p <= '9') {
        unsigned d = (unsigned)(*q.p - '0');
        if (m > ((uint64_t)INT64_MAX - d) / 10)
            return 0;
        m = m * 10 + d;
        q.p++;
    }
    size_t n = (size_t)(q.p - s);
    if (n == 0 || (n > 1 && *s == '0') || (neg && m == 0))
        return 0;
    r->p = q.p;
    if (quoted ? (!lit(r, "\"") || m < BIG_NUMBER) : m >= BIG_NUMBER)
        return 0;
    x = m;
    *v = neg ? -(int64_t)x : (int64_t)x;
    return 1;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1; /* lowercase only */
}

static int rd_hex(rd_t *r, uint8_t *out, size_t n)
{
    if ((size_t)(r->end - r->p) < 2 * n)
        return 0;
    for (size_t i = 0; i < n; i++) {
        int a = hexval(r->p[2 * i]), b = hexval(r->p[2 * i + 1]);
        if (a < 0 || b < 0)
            return 0;
        out[i] = (uint8_t)(a << 4 | b);
    }
    r->p += 2 * n;
    return 1;
}

static int rd_qhex(rd_t *r, uint8_t *out, size_t n)
{
    return lit(r, "\"") && rd_hex(r, out, n) && lit(r, "\"");
}

static int rd_enum(rd_t *r, const char *const *names, uint64_t *v)
{
    if (!lit(r, "\""))
        return 0;
    const char *s = r->p;
    while (r->p < r->end && *r->p != '"')
        r->p++;
    int i = gzd_enum_index(names, s, (size_t)(r->p - s));
    if (i < 0 || !lit(r, "\""))
        return 0;
    *v = (uint64_t)i;
    return 1;
}

static int rd_id(rd_t *r, int64_t *v)
{
    if (lit(r, "null")) {
        *v = -1;
        return 1;
    }
    uint64_t x;
    if (!rd_u64(r, &x) || x > (uint64_t)INT64_MAX)
        return 0;
    *v = (int64_t)x;
    return 1;
}

static int rd_value(rd_t *r, const gzd_field_t *f, uint64_t *p, unsigned room, unsigned *used)
{
    switch ((gzd_kind_t)f->kind) {
    case GZD_K_U64:
    case GZD_K_SAT:
    case GZD_K_MSAT:
    case GZD_K_HEIGHT:
    case GZD_K_WALL_MS:
    case GZD_K_MS:
    case GZD_K_US:
    case GZD_K_SIZE:
    case GZD_K_FEE:
    case GZD_K_LOCAL_ID:
        *used = 1;
        return room >= 1 && rd_u64(r, p);
    case GZD_K_I64: {
        int64_t v;
        *used = 1;
        if (room < 1 || !rd_i64(r, &v))
            return 0;
        p[0] = (uint64_t)v;
        return 1;
    }
    case GZD_K_BOOL:
        *used = 1;
        if (room < 1)
            return 0;
        if (lit(r, "true"))
            p[0] = 1;
        else if (lit(r, "false"))
            p[0] = 0;
        else
            return 0;
        return 1;
    case GZD_K_ENUM:
        *used = 1;
        return room >= 1 && rd_enum(r, f->names, p);
    case GZD_K_TXID:
    case GZD_K_BLOCK_HASH:
        *used = 4;
        return room >= 4 && rd_qhex(r, (uint8_t *)p, 32);
    case GZD_K_OUTPOINT: {
        *used = 5;
        uint64_t idx;
        if (room < 5 || !lit(r, "\"") || !rd_hex(r, (uint8_t *)p, 32) || !lit(r, ":") || !rd_u64(r, &idx) ||
            idx > UINT32_MAX || !lit(r, "\""))
            return 0;
        p[4] = idx;
        return 1;
    }
    case GZD_K_SCRIPT: {
        if (!lit(r, "\""))
            return 0;
        const char *s = r->p;
        while (r->p < r->end && *r->p != '"')
            r->p++;
        size_t hl = (size_t)(r->p - s);
        if (hl % 2 || hl / 2 > 80)
            return 0;
        size_t n = hl / 2;
        *used = 1 + (unsigned)((n + 7) / 8);
        if (room < *used)
            return 0;
        memset(p, 0, *used * 8);
        rd_t q = {s, r->p};
        if (!rd_hex(&q, (uint8_t *)(p + 1), n))
            return 0;
        p[0] = n;
        return lit(r, "\"");
    }
    case GZD_K_PEER_ID:
    case GZD_K_DIGEST8:
        *used = 1;
        return room >= 1 && rd_qhex(r, (uint8_t *)p, 8);
    case GZD_K_LIST_DIGEST8: {
        if (!lit(r, "["))
            return 0;
        uint64_t n = 0;
        while (!lit(r, "]")) {
            if (n && !lit(r, ","))
                return 0;
            if (n >= GZD_LIST_MAX || 1 + n + 1 > room || !rd_qhex(r, (uint8_t *)(p + 1 + n), 8))
                return 0;
            n++;
        }
        p[0] = n;
        *used = 1 + (unsigned)n;
        return 1;
    }
    case GZD_K_LIST_U32: {
        if (!lit(r, "["))
            return 0;
        uint64_t n = 0;
        uint32_t *u = (uint32_t *)(p + 1);
        while (!lit(r, "]")) {
            uint64_t x;
            if (n && !lit(r, ","))
                return 0;
            if (n >= GZD_LIST_MAX || 1 + (n + 2) / 2 > room || !rd_u64(r, &x) || x > UINT32_MAX)
                return 0;
            u[n++] = (uint32_t)x;
        }
        p[0] = n;
        *used = 1 + (unsigned)((n + 1) / 2);
        return 1;
    }
    case GZD_K__COUNT:
        return 0;
    }
    return 0;
}

int gzd_parse(const char *line, size_t len, gzd_entry_t *e)
{
    if (len > GZD_ENTRY_MAX)
        return -1;
    rd_t r = {line, line + len};
    memset(e, 0, offsetof(gzd_entry_t, v));
    uint64_t v;
    if (!lit(&r, "{\"v\":1,\"run\":") || !rd_qhex(&r, e->run, 16) || !lit(&r, ",\"seq\":") ||
        !rd_u64(&r, &e->seq) || e->seq == 0 || !lit(&r, ",\"t_ms\":") || !rd_u64(&r, &e->t_ms) ||
        !lit(&r, ",\"mono_ms\":") || !rd_u64(&r, &e->mono_ms) || !lit(&r, ",\"c\":") ||
        !rd_enum(&r, gzd_component_names, &v))
        return -1;
    unsigned comp = (unsigned)v;
    if (!lit(&r, ",\"type\":\""))
        return -1;
    const char *s = r.p;
    while (r.p < r.end && *r.p != '"')
        r.p++;
    int type = -1;
    for (int i = 0; i < GZD_T__COUNT; i++)
        if (strlen(gzd_types[i].name) == (size_t)(r.p - s) && memcmp(gzd_types[i].name, s, (size_t)(r.p - s)) == 0)
            type = i;
    if (type < 0 || gzd_types[type].component != comp || !lit(&r, "\""))
        return -1;
    e->type = (uint16_t)type;
    if (!lit(&r, ",\"corr\":") || !rd_u64(&r, &e->corr) || e->corr == 0 || e->corr > e->seq)
        return -1;
    if (lit(&r, ",\"cause\":")) {
        if (!rd_u64(&r, &e->cause) || e->cause == 0 || e->cause >= e->seq || e->corr == e->seq)
            return -1;
    } else if (e->corr != e->seq) {
        return -1; /* a root is its own chain */
    }
    if (!lit(&r, ",\"factory\":") || !rd_id(&r, &e->ids[0]) || !lit(&r, ",\"lobby\":") ||
        !rd_id(&r, &e->ids[1]) || !lit(&r, ",\"channel\":") || !rd_id(&r, &e->ids[2]))
        return -1;
    const gzd_type_info_t *t = &gzd_types[type];
    for (unsigned f = 0; f < t->n; f++) {
        const gzd_field_t *fd = &t->fields[f];
        char key[64];
        int kn = snprintf(key, sizeof key, ",\"%s\":", fd->name);
        if (kn <= 0 || (size_t)kn >= sizeof key)
            return -1;
        if (!lit(&r, key)) {
            if (fd->optional)
                continue;
            if (lit(&r, ",\"cut\":true}") && r.p == r.end) {
                e->cut = 1;
                return 0;
            }
            return -1;
        }
        unsigned used = 0;
        if (!rd_value(&r, fd, &e->v[e->ns], (unsigned)(GZD_SLOTS - e->ns), &used))
            return -1;
        e->off[f] = e->ns;
        e->ns = (uint8_t)(e->ns + used);
        e->present |= 1ull << f;
    }
    e->nf = t->n;
    if (lit(&r, ",\"cut\":true"))
        e->cut = 1;
    if (!lit(&r, "}") || r.p != r.end)
        return -1;
    return 0;
}

/* ---- files -------------------------------------------------------------------------- */
static int join(char *out, size_t cap, const char *a, const char *b)
{
    int n = snprintf(out, cap, "%s/%s", a, b);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

static int write_all(int fd, const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        b += w;
        n -= (size_t)w;
    }
    return 0;
}

static int sync_dir(const char *dir)
{
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    int rc = fsync(fd);
    close(fd);
    return rc;
}

static int replace_file(const char *dir, const char *name, const uint8_t *p, size_t n)
{
    char path[PATH_MAX], tmp[PATH_MAX];
    char tname[64];
    snprintf(tname, sizeof tname, "%s.tmp", name);
    if (join(path, sizeof path, dir, name) || join(tmp, sizeof tmp, dir, tname))
        return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return -1;
    int rc = write_all(fd, p, n) || fsync(fd);
    close(fd);
    if (rc || rename(tmp, path))
        return -1;
    return sync_dir(dir);
}

static ssize_t read_small(const char *path, uint8_t *out, size_t cap)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return -1;
    size_t got = 0;
    while (got < cap) {
        ssize_t r = read(fd, out + got, cap - got);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    close(fd);
    return (ssize_t)got;
}

static int diag_dir(const char *data_dir, char *out, size_t cap)
{
    return join(out, cap, data_dir, "diag");
}

/* folder_key: 32 random bytes made once (5.9), owner-only, plain. */
static int folder_key(const char *dir, uint8_t key[32])
{
    char path[PATH_MAX];
    if (join(path, sizeof path, dir, "run.key"))
        return -1;
    if (read_small(path, key, 32) == 32)
        return 0;
    if (gz_sc_random(key, 32) != GZ_SC_OK)
        return -1;
    return replace_file(dir, "run.key", key, 32);
}

static char g_data_dir[PATH_MAX];

int gzd_data_folder_id(uint8_t out[8])
{
    char dir[PATH_MAX], real[PATH_MAX];
    uint8_t key[32], mac[32];
    unsigned ml = 0;
    if (diag_dir(g_data_dir, dir, sizeof dir) || !realpath(g_data_dir, real) || folder_key(dir, key))
        return -1;
    HMAC(EVP_sha256(), key, 32, (const uint8_t *)real, strlen(real), mac, &ml);
    memcpy(out, mac, 8);
    OPENSSL_cleanse(key, sizeof key);
    return 0;
}

/* Segment file names: 16 lowercase hex digits and ".gzt". */
static int seg_number(const char *name, uint64_t *n)
{
    if (strlen(name) != 20 || strcmp(name + 16, ".gzt") != 0)
        return 0;
    uint64_t x = 0;
    for (int i = 0; i < 16; i++) {
        int h = hexval(name[i]);
        if (h < 0)
            return 0;
        x = x << 4 | (uint64_t)h;
    }
    *n = x;
    return 1;
}

typedef struct {
    uint64_t number, size;
    int64_t mtime;
} seg_t;

static int seg_cmp(const void *a, const void *b)
{
    const seg_t *x = a, *y = b;
    return x->number < y->number ? -1 : x->number > y->number;
}

/* The segments in diag/, oldest first. *out malloc'd. */
static int list_segments(const char *dir, seg_t **out, size_t *n)
{
    *out = NULL;
    *n = 0;
    DIR *d = opendir(dir);
    if (!d)
        return errno == ENOENT ? 0 : -1;
    size_t cap = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        uint64_t num;
        struct stat st;
        if (!seg_number(de->d_name, &num) || fstatat(dirfd(d), de->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
            !S_ISREG(st.st_mode))
            continue;
        if (*n == cap) {
            cap = cap ? cap * 2 : 64;
            seg_t *t = realloc(*out, cap * sizeof *t);
            if (!t) {
                closedir(d);
                free(*out);
                *out = NULL;
                return -1;
            }
            *out = t;
        }
        (*out)[(*n)++] = (seg_t){num, (uint64_t)st.st_size, (int64_t)st.st_mtime};
    }
    closedir(d);
    if (*n)
        qsort(*out, *n, sizeof **out, seg_cmp);
    return 0;
}

static void seg_name(uint64_t number, char out[24])
{
    snprintf(out, 24, "%016llx.gzt", (unsigned long long)number);
}

/* Rotation (9.3): total under cap, nothing older than keep_days; oldest first;
 * never the open segment. */
static void rotate(void)
{
    seg_t *s;
    size_t n;
    if (list_segments(W.dir, &s, &n))
        return;
    uint64_t total = 0;
    for (size_t i = 0; i < n; i++)
        total += s[i].size;
    int64_t oldest_ok = (int64_t)(now_wall_ms() / 1000) - (int64_t)W.cfg.keep_days * 86400;
    for (size_t i = 0; i < n; i++) {
        if (W.seg_fd >= 0 && s[i].number == W.seg_number)
            continue;
        if (total <= W.cfg.cap_bytes && s[i].mtime >= oldest_ok)
            continue;
        char name[24], path[PATH_MAX];
        seg_name(s[i].number, name);
        if (!join(path, sizeof path, W.dir, name) && unlink(path) == 0)
            total -= s[i].size;
    }
    free(s);
}

/* ---- the writer thread ----------------------------------------------------------- */
static void writer_fail(const char *what)
{
    if (atomic_exchange(&R.failed, 1))
        return;
    atomic_store(&R.on, 0);
    atomic_store(&gzd_live, 0);
    atomic_store(&W.state, GZD_STATE_FAILED);
    gzp_log("diag writer_failed what=%s", what); /* one line; never retried (10.2) */
}

static void seg_close(void)
{
    if (W.seg_fd >= 0) {
        if (fdatasync(W.seg_fd))
            writer_fail("sync");
        close(W.seg_fd);
        W.seg_fd = -1;
    }
    gz_sc_framekey_free(W.kt);
    W.kt = NULL;
    W.unsynced = 0;
}

static int seg_open(void)
{
    uint8_t sid[16], hdr[GZ_SC_DIAG_HEADER_LEN];
    if (gz_sc_random(sid, 16) != GZ_SC_OK) {
        writer_fail("random");
        return -1;
    }
    uint64_t number = W.next_number++;
    if (gz_sc_diag_segment_new(W.cfg.chain, W.vault_id, W.dpk, sid, number, R.run,
                               SCHEMA, hdr, &W.kt) != GZ_SC_OK) {
        writer_fail("seal");
        return -1;
    }
    char name[24], path[PATH_MAX];
    seg_name(number, name);
    if (join(path, sizeof path, W.dir, name)) {
        writer_fail("path");
        return -1;
    }
    /* Crash-safe (9.5, DG-T3): the header is written and synced under a
     * temporary name, then linked to the segment's name, so a segment is
     * never seen without its whole header. link() fails if the name exists:
     * a segment is never reopened or replaced. A temporary file a crash left
     * is not a segment name, and the next run's segment of the same number
     * truncates and reuses it. */
    char tpath[PATH_MAX + 8];
    if ((size_t)snprintf(tpath, sizeof tpath, "%s.tmp", path) >= sizeof tpath) {
        writer_fail("path");
        return -1;
    }
    int fd = open(tpath, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0 || atomic_load(&W.fail_writes) || write_all(fd, hdr, sizeof hdr) || fdatasync(fd) ||
        link(tpath, path) || unlink(tpath) || sync_dir(W.dir)) {
        if (fd >= 0)
            close(fd);
        writer_fail("write");
        return -1;
    }
    W.seg_fd = fd;
    W.seg_number = number;
    W.seg_off = sizeof hdr;
    W.frame_no = 0;
    W.unsynced = 1;
    rotate();
    return 0;
}

static void frame_flush(void)
{
    if (!W.frame_len || atomic_load(&R.failed))
        return;
    if (W.seg_fd < 0 && seg_open())
        return;
    size_t padded = (W.frame_len + GZD_FRAME_PAD - 1) / GZD_FRAME_PAD * GZD_FRAME_PAD;
    memset(W.frame + W.frame_len, ' ', padded - W.frame_len);
    size_t cap = padded + GZ_SC_FRAME_OVERHEAD, out_len = 0;
    uint8_t *out = malloc(cap);
    if (!out) {
        writer_fail("memory");
        return;
    }
    if (gz_sc_frame_seal(W.kt, W.seg_off, 2, 0, W.frame_no + 1, (const uint8_t *)W.frame, padded, out, cap,
                         &out_len) != GZ_SC_OK) {
        free(out);
        writer_fail("seal");
        return;
    }
    /* One write at the end of the open segment (9.5). */
    if (atomic_load(&W.fail_writes) || write_all(W.seg_fd, out, out_len)) {
        free(out);
        writer_fail("write");
        return;
    }
    free(out);
    OPENSSL_cleanse(W.frame, padded);
    W.frame_no++;
    W.seg_off += out_len;
    W.frame_len = 0;
    W.unsynced = 1;
    W.last_flush = now_mono_ms();
    if (W.seg_off >= W.cfg.segment_max)
        seg_close();
}

static void place_line(const char *line, size_t n)
{
    if (atomic_load(&R.failed))
        return;
    if (!W.have_key) {
        if (W.held_len + n + 1 > GZD_HELD_MAX) {
            W.held_lost++;
            return;
        }
        memcpy(W.held + W.held_len, line, n);
        W.held[W.held_len + n] = '\n';
        W.held_len += n + 1;
        return;
    }
    if (W.frame_len + n + 1 > GZD_FRAME_MAX)
        frame_flush();
    memcpy(W.frame + W.frame_len, line, n);
    W.frame[W.frame_len + n] = '\n';
    W.frame_len += n + 1;
}

static void place_entry(const gzd_entry_t *e)
{
    char line[GZD_ENTRY_MAX];
    size_t n = gzd_format(e, NULL, line, sizeof line);
    if (n)
        place_line(line, n);
}

/* The writer's own entries (diag.dropped): made here, not through the ring. */
static void own_dropped(void)
{
    uint64_t n = atomic_exchange(&R.dropped, 0);
    uint64_t lost = W.held_lost;
    if (!n && !lost)
        return;
    W.held_lost = 0;
    uint64_t first = atomic_exchange(&R.drop_first, 0), last = atomic_exchange(&R.drop_last, 0);
    gzd_entry_t e;
    memset(&e, 0, offsetof(gzd_entry_t, v));
    e.type = GZD_T_DIAG_DROPPED;
    e.ids[0] = e.ids[1] = e.ids[2] = -1;
    gzd_u64(&e, n);
    gzd_u64(&e, first);
    gzd_u64(&e, last);
    gzd_u64(&e, lost);
    e.seq = ticket_noslot();
    if (!e.seq)
        return;
    e.corr = e.seq;
    e.t_ms = now_wall_ms();
    e.mono_ms = now_mono_ms() - R.mono0;
    memcpy(e.run, R.run, 16);
    place_entry(&e);
}

static void write_marker(int unlocked)
{
    uint8_t m[MARKER_LEN];
    memcpy(m, "GZDIAGR1", 8);
    memcpy(m + 8, R.run, 16);
    uint64_t t = now_wall_ms();
    for (int i = 0; i < 8; i++)
        m[24 + i] = (uint8_t)(t >> (56 - 8 * i));
    m[32] = (uint8_t)unlocked;
    if (replace_file(W.dir, "run", m, sizeof m))
        writer_fail("marker");
}

static void handle_requests(int *stop)
{
    pthread_mutex_lock(&W.mu);
    int key = W.req_key, ns = W.req_new_segment, disc = W.req_discard;
    *stop = W.req_stop;
    uint8_t vault[16], dpk[32];
    memcpy(vault, W.key_vault, 16);
    memcpy(dpk, W.key_dpk, 32);
    W.req_key = W.req_new_segment = W.req_discard = 0;
    pthread_mutex_unlock(&W.mu);
    if (disc) {
        OPENSSL_cleanse(W.held, W.held_len);
        W.held_len = 0;
    }
    if (key) {
        frame_flush();
        seg_close();
        int first = !W.have_key;
        memcpy(W.vault_id, vault, 16);
        memcpy(W.dpk, dpk, 32);
        W.have_key = 1;
        atomic_store(&W.state, GZD_STATE_WRITING);
        if (first)
            write_marker(1);
        /* Held entries keep their seq (9.4). */
        size_t i = 0;
        while (i < W.held_len) {
            char *nl = memchr(W.held + i, '\n', W.held_len - i);
            if (!nl)
                break;
            place_line(W.held + i, (size_t)(nl - (W.held + i)));
            i = (size_t)(nl - W.held) + 1;
        }
        OPENSSL_cleanse(W.held, W.held_len);
        W.held_len = 0;
    } else if (ns) {
        frame_flush();
        seg_close();
    }
}

/* The cells the next entries will take, read by the writer on each pass, a
 * cache line each: an entry otherwise found its cell's memory as cold as a
 * lap ago (or as the ring's start left it), and on a virtual machine waited
 * for the host as well (DG-T6). Only the seq is read (atomically) and the
 * rest of the first lines prefetched: it changes no state. */
#define WARM_AHEAD 64
/* On the ring's first lap the cells ahead are also mapped here, on the
 * writer's thread: the ring starts as untouched pages (lap0), and the first
 * entry written to each page otherwise took the page fault on the engine's
 * thread, about one entry in six (9.7 us a step against 2.3 with the ring
 * mapped in full at its start, the ping workload, 2026-12-21). A
 * compare-exchange of 0 with 0 writes the page and changes no cell: a cell
 * reads 0 only until its first entry. Each cell once, FAULT_AHEAD cells
 * (0.7 MB) ahead of the producers at most, so an idle node maps that much. */
#define FAULT_AHEAD 1024
static void fault_ahead(uint64_t pos)
{
    uint64_t end = pos + FAULT_AHEAD, lap_end = R.base + R.mask + 1;
    if (end > lap_end)
        end = lap_end;
    for (uint64_t q = R.faulted > pos ? R.faulted : pos; q < end; q++) {
        uint64_t zero = 0;
        atomic_compare_exchange_strong_explicit(&R.cells[q & R.mask].seq, &zero, 0, memory_order_relaxed,
                                                memory_order_relaxed);
    }
    if (end > R.faulted)
        R.faulted = end;
}

static void warm_ahead(void)
{
    if (!R.cells)
        return;
    uint64_t pos = atomic_load_explicit(&R.enq, memory_order_relaxed) & POS_MASK;
    if (R.faulted < R.base + R.mask + 1)
        fault_ahead(pos);
    uint64_t n = WARM_AHEAD < R.mask ? WARM_AHEAD : R.mask;
    for (uint64_t i = 0; i < n; i++) {
        cell_t *c = &R.cells[(pos + i) & R.mask];
        (void)atomic_load_explicit(&c->seq, memory_order_relaxed);
        for (size_t o = 64; o < 256; o += 64)
            __builtin_prefetch((const char *)c + o, 0, 2);
    }
}

static void *writer_main(void *arg)
{
    (void)arg;
    for (;;) {
        int stop = 0;
        /* A test flush (gzd_test_flush) covers every entry made and every key
         * given before it was asked: both are read here, before this pass's
         * requests and take, and the flush is answered only once the take has
         * passed the ring position read with it. Read after the take, a flush
         * asked while this pass was between its take and that read was
         * answered with the caller's entries still in the ring, and an export
         * made next found none of them on disk. */
        uint64_t fr = atomic_load(&W.flush_req);
        uint64_t fr_pos = atomic_load(&R.enq) & POS_MASK;
        handle_requests(&stop);
        int took = 0;
        if (!atomic_load(&W.stall)) {
            gzd_entry_t e;
            while (took < 4096 && ring_take(&e)) {
                if (!atomic_load(&R.failed))
                    place_entry(&e);
                took++;
            }
            /* Only with nothing in flight, so its seq is above every entry
             * placed and below every entry still to come. Only when there is
             * something to say: the count is not taken (a write to the
             * producers' drop line) on every pass (DG-T6). */
            if ((atomic_load(&R.dropped) || W.held_lost) && (atomic_load(&R.enq) & POS_MASK) == R.deq)
                own_dropped();
        }
        warm_ahead();
        uint64_t now = now_mono_ms();
        if (W.have_key && W.frame_len && now - W.last_flush >= W.cfg.flush_ms)
            frame_flush();
        if (W.seg_fd >= 0 && W.unsynced && now - W.last_sync >= 1000) {
            if (fdatasync(W.seg_fd))
                writer_fail("sync");
            W.unsynced = 0;
            W.last_sync = now;
        }
        if (fr != atomic_load(&W.flush_done) && R.deq >= fr_pos) {
            frame_flush();
            if (W.seg_fd >= 0 && fdatasync(W.seg_fd))
                writer_fail("sync");
            W.unsynced = 0;
            atomic_store(&W.flush_done, fr);
        }
        if (stop && !took) {
            frame_flush();
            seg_close();
            char path[PATH_MAX];
            if (!join(path, sizeof path, W.dir, "run"))
                unlink(path); /* a clean stop (9.6) */
            sync_dir(W.dir);
            break;
        }
        if (!took)
            nap_ms(5);
    }
    return NULL;
}

/* The ring's memory, zeroed, never freed (it lives for the run). Where the
 * system allows it, a child process does not inherit it (MADV_DONTFORK): a
 * fork (the passphrase helper's, at each unlock) otherwise marks every page
 * of the parent copy-on-write, and the first entry written to each page after
 * it took a page fault, about one entry in six over the ring's first lap:
 * most of a step's time with the mode on (DG-T6). A child has no use for the
 * trace either. */
#if defined(MADV_DONTFORK)
/* In a forked child the ring is not mapped: it makes no entries (gzd_end
 * sees no ring) until its own gzd_start makes a new one. */
static void ring_forget_in_child(void)
{
    R.cells = NULL;
}
#endif

/* Zeroed cells on a cache line each (cell_t's alignment; calloc promises
 * less). sizeof(cell_t) is a multiple of 64. */
static cell_t *cells_calloc(uint64_t n)
{
    size_t len = (size_t)n * sizeof(cell_t);
    void *p = aligned_alloc(_Alignof(cell_t), len);
    if (p)
        memset(p, 0, len);
    return p;
}

static cell_t *ring_alloc(uint64_t n)
{
#if defined(MADV_DONTFORK)
    static int registered;
    size_t len = (size_t)n * sizeof(cell_t);
    if (!registered) {
        if (pthread_atfork(NULL, NULL, ring_forget_in_child) != 0)
            return cells_calloc(n);
        registered = 1;
    }
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return NULL;
    if (madvise(p, len, MADV_DONTFORK) != 0) {
        munmap(p, len);
        return cells_calloc(n);
    }
    return p;
#else
    return cells_calloc(n);
#endif
}

int gzd_start(const gzd_config_t *cfg, gzd_previous_t *previous)
{
    if (previous)
        memset(previous, 0, sizeof *previous);
    if (W.running || !cfg || !cfg->data_dir)
        return -1;
    W.cfg = *cfg;
    if (!W.cfg.cap_bytes)
        W.cfg.cap_bytes = 500ull << 20;
    if (!W.cfg.keep_days)
        W.cfg.keep_days = 30;
    if (!W.cfg.segment_max)
        W.cfg.segment_max = 16ull << 20;
    if (!W.cfg.ring)
        W.cfg.ring = 16384;
    if (!W.cfg.flush_ms)
        W.cfg.flush_ms = 1000;
    if (W.cfg.ring & (W.cfg.ring - 1))
        return -1;
    snprintf(g_data_dir, sizeof g_data_dir, "%s", cfg->data_dir);
    if (diag_dir(cfg->data_dir, W.dir, sizeof W.dir))
        return -1;
    if (mkdir(W.dir, 0700) && errno != EEXIST) {
        gzp_log("diag start_failed what=folder");
        return -1;
    }
    if (!R.have_run) {
        if (gz_sc_random(R.run, 16) != GZ_SC_OK)
            return -1;
        R.have_run = 1;
        R.mono0 = now_mono_ms();
    }
    /* An earlier run that did not stop cleanly (9.6). */
    char path[PATH_MAX];
    uint8_t m[MARKER_LEN];
    if (!join(path, sizeof path, W.dir, "run") && read_small(path, m, sizeof m) == MARKER_LEN &&
        memcmp(m, "GZDIAGR1", 8) == 0 && previous) {
        previous->found = 1;
        previous->unlocked = m[32] != 0;
        memcpy(previous->run, m + 8, 16);
    }
    seg_t *s;
    size_t n;
    W.next_number = 1;
    if (list_segments(W.dir, &s, &n) == 0) {
        if (n)
            W.next_number = s[n - 1].number + 1;
        free(s);
    }
    if (!R.cells) {
        R.cells = ring_alloc(W.cfg.ring);
        if (!R.cells)
            return -1;
        R.mask = W.cfg.ring - 1;
        /* From the producers' position: 0 in a new process, or where a
         * forked child's inherited ticket stands (its ring is new). The
         * cells are zero (fresh pages, or cells_calloc): each holds its seq
         * less lap0, 0 at the start, so nothing is written to them here. */
        R.deq = atomic_load(&R.enq) & POS_MASK;
        R.base = R.faulted = R.deq;
    }
    if (!W.frame)
        W.frame = malloc(GZD_FRAME_MAX + GZD_FRAME_PAD);
    if (!W.held)
        W.held = malloc(GZD_HELD_MAX);
    if (!W.frame || !W.held)
        return -1;
    W.frame_len = W.held_len = 0;
    W.held_lost = 0;
    W.req_key = W.req_new_segment = W.req_discard = W.req_stop = 0;
    W.have_key = 0;
    W.last_flush = W.last_sync = now_mono_ms();
    atomic_store(&R.failed, 0);
    atomic_store(&W.state, GZD_STATE_HOLDING);
    {
        uint8_t mk[MARKER_LEN];
        memcpy(mk, "GZDIAGR1", 8);
        memcpy(mk + 8, R.run, 16);
        uint64_t t = now_wall_ms();
        for (int i = 0; i < 8; i++)
            mk[24 + i] = (uint8_t)(t >> (56 - 8 * i));
        mk[32] = 0;
        if (replace_file(W.dir, "run", mk, sizeof mk)) {
            gzp_log("diag start_failed what=marker");
            return -1;
        }
    }
    if (pthread_create(&W.th, NULL, writer_main, NULL))
        return -1;
    W.running = 1;
    atomic_store(&R.on, 1);
    atomic_store(&gzd_live, 1);
    return 0;
}

void gzd_set_key(const uint8_t vault_id[16], const uint8_t dpk[32])
{
    pthread_mutex_lock(&W.mu);
    memcpy(W.key_vault, vault_id, 16);
    memcpy(W.key_dpk, dpk, 32);
    W.req_key = 1;
    pthread_mutex_unlock(&W.mu);
}

void gzd_new_segment(void)
{
    pthread_mutex_lock(&W.mu);
    W.req_new_segment = 1;
    pthread_mutex_unlock(&W.mu);
}

void gzd_discard_held(void)
{
    pthread_mutex_lock(&W.mu);
    W.req_discard = 1;
    pthread_mutex_unlock(&W.mu);
}

void gzd_stop(void)
{
    if (!W.running)
        return;
    atomic_store(&R.on, 0);
    atomic_store(&gzd_live, 0);
    pthread_mutex_lock(&W.mu);
    W.req_stop = 1;
    pthread_mutex_unlock(&W.mu);
    atomic_store(&W.stall, 0);
    pthread_join(W.th, NULL);
    W.running = 0;
    W.have_key = 0;
    if (W.held_len)
        OPENSSL_cleanse(W.held, W.held_len);
    W.held_len = 0;
    if (!atomic_load(&R.failed))
        atomic_store(&W.state, GZD_STATE_OFF);
}

#ifdef GZP_TEST_BUILD
void gzd_test_stall(int on) { atomic_store(&W.stall, on); }
void gzd_test_fail_writes(int on) { atomic_store(&W.fail_writes, on); }
uint64_t gzd_test_made(void) { return atomic_load_explicit(&R.enq, memory_order_relaxed) & POS_MASK; }
void gzd_test_flush(void)
{
    if (!W.running)
        return;
    uint64_t want = atomic_fetch_add(&W.flush_req, 1) + 1;
    while (atomic_load(&W.flush_done) < want && !atomic_load(&R.failed))
        nap_ms(2);
}
#endif

/* ---- reading -------------------------------------------------------------------- */
static uint8_t *read_whole(const char *path, size_t max, size_t *len)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return NULL;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (uint64_t)st.st_size > max) {
        close(fd);
        return NULL;
    }
    size_t n = (size_t)st.st_size;
    uint8_t *b = malloc(n ? n : 1);
    size_t got = 0;
    while (b && got < n) {
        ssize_t r = read(fd, b + got, n - got);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    close(fd);
    *len = got;
    return b;
}

int gzd_read(const char *data_dir, const uint8_t chain[32], const uint8_t vault_id[16], const uint8_t *dsk,
             gzd_entry_cb cb, void *ctx, gzd_read_stats_t *st)
{
    gzd_read_stats_t z = {0};
    if (!st)
        st = &z;
    memset(st, 0, sizeof *st);
    char dir[PATH_MAX];
    seg_t *s;
    size_t n;
    if (diag_dir(data_dir, dir, sizeof dir) || list_segments(dir, &s, &n))
        return -1;
    uint8_t *pt = malloc(GZD_FRAME_MAX + GZD_FRAME_PAD);
    int stopped = 0;
    for (size_t i = 0; pt && i < n && !stopped; i++) {
        char name[24], path[PATH_MAX];
        seg_name(s[i].number, name);
        st->segments++;
        st->bytes += s[i].size;
        size_t len = 0;
        uint8_t *b = join(path, sizeof path, dir, name) ? NULL : read_whole(path, 1ull << 32, &len);
        gz_sc_framekey_t *kt = NULL;
        gz_sc_diag_segment_t info;
        if (!b || gz_sc_diag_segment_open(b, len, chain, vault_id, dsk, &info, &kt) != GZ_SC_OK ||
            info.number != s[i].number) {
            st->segments_unreadable++;
            gz_sc_framekey_free(kt);
            free(b);
            continue;
        }
        size_t off = GZ_SC_DIAG_HEADER_LEN;
        uint64_t want = 1, last_seq = 0;
        while (off < len && !stopped) {
            gz_sc_frame_t f;
            /* The first frame that does not verify ends the segment: a torn tail (9.5). */
            if (gz_sc_frame_open(kt, b + off, len - off, off, &f, pt, GZD_FRAME_MAX + GZD_FRAME_PAD) != GZ_SC_OK ||
                f.kind != 2 || f.incarnation != 0 || f.sequence != want || f.payload_len % GZD_FRAME_PAD ||
                f.payload_len > GZD_FRAME_MAX)
                break;
            want++;
            off += f.entry_len;
            size_t p = 0, end = f.payload_len;
            while (end > 0 && pt[end - 1] == ' ')
                end--;
            while (p < end && !stopped) {
                uint8_t *nl = memchr(pt + p, '\n', end - p);
                size_t ll = nl ? (size_t)(nl - (pt + p)) : end - p;
                gzd_entry_t e;
                if (gzd_parse((const char *)pt + p, ll, &e) || e.seq <= last_seq) {
                    st->entries_invalid++;
                } else {
                    last_seq = e.seq;
                    st->entries++;
                    if (!st->oldest_t_ms || e.t_ms < st->oldest_t_ms)
                        st->oldest_t_ms = e.t_ms;
                    if (cb && cb(ctx, &e))
                        stopped = 1;
                }
                p += ll + 1;
            }
            OPENSSL_cleanse(pt, f.payload_len);
        }
        gz_sc_framekey_free(kt);
        free(b);
    }
    free(pt);
    free(s);
    return pt ? 0 : -1;
}

uint64_t gzd_space_used(const char *data_dir, uint64_t *segments)
{
    char dir[PATH_MAX];
    seg_t *s;
    size_t n;
    uint64_t t = 0;
    if (segments)
        *segments = 0;
    if (diag_dir(data_dir, dir, sizeof dir) || list_segments(dir, &s, &n))
        return 0;
    for (size_t i = 0; i < n; i++)
        t += s[i].size;
    if (segments)
        *segments = n;
    free(s);
    return t;
}

int gzd_erase(const char *data_dir)
{
    char dir[PATH_MAX];
    seg_t *s;
    size_t n;
    if (diag_dir(data_dir, dir, sizeof dir) || list_segments(dir, &s, &n))
        return -1;
    if (W.running)
        gzd_new_segment(); /* the open one too: the next entry starts anew */
    int rc = 0;
    for (size_t i = 0; i < n; i++) {
        char name[24], path[PATH_MAX];
        seg_name(s[i].number, name);
        if (join(path, sizeof path, dir, name) || (unlink(path) && errno != ENOENT))
            rc = -1;
    }
    free(s);
    return rc;
}

/* ---- the build default (3.2) ------------------------------------------------- */
#ifndef GZ_DIAG_DEFAULT_ON
#error "GZ_DIAG_DEFAULT_ON must be set by the build (CMake option GZ_DIAG_DEFAULT_ON)"
#endif
int gzp_diag_build_default(void)
{
    GZD_HOOK_SCOPE(); /* the same compiled out */
    return GZ_DIAG_DEFAULT_ON ? 1 : 0;
}
int gzp_diag_default_on(const char *network)
{
    /* Never on mainnet, whatever the option (B-L8): only the test networks
     * are named; anything else, mainnet included, is off. */
    if (!network || (strcmp(network, "signet") != 0 && strcmp(network, "testnet4") != 0 &&
                     strcmp(network, "regtest") != 0))
        return 0;
    return GZ_DIAG_DEFAULT_ON ? 1 : 0;
}
