/* The tower's durable store and key file (docs/design-2026-12/TOWER-BUILD.md
 * TB-P2 and TB-P3's key rule, WTB-2, WTB-26; spec/watchtower.md 5).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * One append-only log per tower, in its state folder:
 *   tower.log   header: "GZTWLOG1", SHA256 of the tower's static key (33
 *               bytes), the network (u8); then entries, each
 *               u32 magic | u32 body length | body | SHA256(magic..body)
 *   tower.key   the static secret, 32 bytes, mode 0600, created only when
 *               no store exists
 * Every entry is synced before the engine acknowledges anything. At start the
 * log is read in order. A bad entry (short, or failing its check) with no
 * checked entry after it is a torn write, and the file is cut there. A bad
 * entry with a checked entry after it is damage: it is skipped and counted,
 * and reading goes on from the next checked entry, so no acknowledged blob
 * after it is lost. Expired blobs are left out when the log is rewritten
 * (compaction); an armed blob is kept while it is armed.
 *
 * Every system call goes through a table, so a test can fail any write or
 * sync and check what survives. */
#ifndef GZ_TWSTORE_H
#define GZ_TWSTORE_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "gazpacho/tower.h"

typedef struct gz_tws_os {
    int (*open)(const char *path, int flags, mode_t mode);
    ssize_t (*write)(int fd, const void *buf, size_t n);
    ssize_t (*read)(int fd, void *buf, size_t n);
    int (*fsync)(int fd);
    int (*ftruncate)(int fd, off_t len);
    int (*rename)(const char *from, const char *to);
    int (*close)(int fd);
    int (*unlink)(const char *path);
    off_t (*lseek)(int fd, off_t off, int whence);
} gz_tws_os;

extern const gz_tws_os GZ_TWS_POSIX;

typedef struct gz_tws gz_tws;

typedef enum gz_tws_status {
    GZ_TWS_OK = 0,
    GZ_TWS_IO = 1,               /* a system call failed */
    GZ_TWS_KEY_MISSING = 2,      /* the store exists, the key file does not: refuse to start */
    GZ_TWS_KEY_MISMATCH = 3,     /* the key file is not the store's key */
    GZ_TWS_STORE_MISSING = 4,    /* the key file exists, the store does not */
    GZ_TWS_BAD_HEADER = 5,
    GZ_TWS_WRONG_NETWORK = 6
} gz_tws_status;

/* Opens or creates the store in dir. A new key is created (random, from
 * the OS) only when neither tower.log nor tower.key exists. secret gets the
 * static key. */
gz_tws_status gz_tws_open(const gz_tws_os *os, const char *dir, uint8_t network, gz_tws **out, uint8_t secret[32]);

/* Replays every entry into the engine (sessions, stores, extends, deletes,
 * arms), skipping damaged entries and cutting a torn tail. *entries gets the
 * count replayed. */
gz_tws_status gz_tws_load(gz_tws *s, gz_tw_engine *e, size_t *entries);
/* The damaged entries the last load skipped (0 for a clean log). */
size_t gz_tws_damaged(const gz_tws *s);

/* The engine's persist callback: appends the record and syncs. 0 only when
 * the entry is on disk. */
int gz_tws_persist(void *store, const gz_tw_persist_rec *rec);

/* Rewrites the log with the engine's live state only, then renames it into
 * place. */
gz_tws_status gz_tws_compact(gz_tws *s, const gz_tw_engine *e);

uint64_t gz_tws_size(const gz_tws *s);
void gz_tws_close(gz_tws *s);

#endif
