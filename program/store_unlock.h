/* SPDX-License-Identifier: MIT */
/* The wallet's encrypted storage, as the program holds it: program/unlock.h
 * (the passphrase layer the local API drives) implemented over the key file,
 * the attempts file and the sealed journal of ports/storage/crypto (S6), and
 * the keys the rest of the program takes from an unlocked wallet.
 *
 * States (storage-encryption.md 8.1): NONE (no key file), LOCKED, UNLOCKED.
 * The program comes up LOCKED (or NONE) after taking the folder lock; only an
 * unlock (or a create or a restore) that finishes opens storage, and only
 * then does the program start the node and connect (program.md 2, "Start
 * order once storage is encrypted").
 *
 * The passphrase reaches this layer only through a gzp_unlock_job_t: from the
 * local API (P5/P6), or in gazpacho-test from --test-passphrase-file. It is
 * never copied but into the derivation (the helper process, storage 8.4),
 * never logged and never on a command line.
 *
 * finish(UNLOCK) opens the journal (gz_journal_open_sealed: the fence, the
 * start rule, the incarnation) and keeps it for the executor's first
 * incarnation (gzp_wallet_take_store). A journal behind its mark file or
 * guard, or possibly old, is FILES_BEHIND: every key is dropped and the
 * wallet stays LOCKED; GZP_UNLOCK_OP_START_AS_RESTORE (below) is storage 6.3
 * step 4's way out, for the API to wire (it is not in unlock.h). */
#ifndef GZP_STORE_UNLOCK_H
#define GZP_STORE_UNLOCK_H

#include <stddef.h>
#include <stdint.h>

#include "gz_storage_files.h"

#include "store.h"
#include "unlock.h"

/* storage-encryption.md 6.3 step 4 and local-api.md start-as-restore: after
 * FILES_BEHIND, with the passphrase again. begin derives as for UNLOCK;
 * finish marks the journal as a restore (restore.gzr, floor the start
 * counter), starts the mark file again with the restore marker at the open,
 * and opens storage: the node starts as a restore under a new epoch. */
#define GZP_UNLOCK_OP_START_AS_RESTORE 100
/* REVEAL and WORDS_CHECK (unlock.h) derive the words' entropy from the key
 * file with the passphrase (storage 9.2): they need no unlocked wallet, write
 * nothing but the attempts file, and never log or store the words. */

typedef struct gzp_wallet gzp_wallet_t;

/* `dir` is the data folder (its lock held), `chain` this network's genesis
 * hash (32 bytes, kept by reference), `helper` the path of this program for
 * the KDF helper (`helper --gz-kdf-helper`, storage 8.4). The key file's
 * parameters at set-up are the default (storage 4.2); gazpacho-test may lower
 * them to the floor (gzp_wallet_test_kdf_floor). Refuses (GZP_EXIT_DATA, the
 * reason on stderr) a key file that others can read. */
int gzp_wallet_open(gzp_wallet_t **out, const char *dir, const uint8_t chain[32], const char *helper);
void gzp_wallet_free(gzp_wallet_t *w);

/* The unlock.h table over this wallet. */
gzp_unlock_t gzp_wallet_unlock_api(gzp_wallet_t *w);

/* The calls of the table, directly. */
gzp_wallet_state_t gzp_wallet_state(gzp_wallet_t *w);
/* The unlocked wallet's vault, or NULL while locked. Loop thread; for the
 * diagnostic trace's reading calls only. */
const gz_sc_vault_t *gzp_wallet_vault_now(void);
void gzp_wallet_attempts(gzp_wallet_t *w, int64_t now_ms, gzp_unlock_result_t *out);
void gzp_wallet_begin(gzp_wallet_t *w, gzp_unlock_job_t *job);
void gzp_wallet_finish(gzp_wallet_t *w, gzp_unlock_job_t *job, int64_t now_ms);
void gzp_wallet_discard(gzp_wallet_t *w, gzp_unlock_job_t *job, int64_t now_ms);
void gzp_wallet_lock(gzp_wallet_t *w);

/* A result's status as a word for output lines ("ok", "wrong", ...). */
const char *gzp_unlock_status_name(int status);

/* --- while UNLOCKED ---------------------------------------------------------- */

/* The store finish opened (begun: its incarnation is durable), moved to the
 * caller; 0, or -1 if there is none (a later incarnation opens its own). */
int gzp_wallet_take_store(gzp_wallet_t *w, gzp_store_t *out);
/* A new store over the unlocked wallet, not begun (gzp_journal_store_open). */
int gzp_wallet_open_store(gzp_wallet_t *w, gzp_store_t *out, char *err, size_t errlen);
/* unlock.h's seed(): the 64-byte BIP 39 seed (the caller wipes it). 0; -1
 * not unlocked (seed untouched); -2 storage could not give it (seed wiped).
 * Never logs. */
int gzp_wallet_seed(gzp_wallet_t *w, uint8_t seed[64]);
/* 1 if this unlock found the set-up marker (setup.gzp) and no journal: a
 * missing start counter is then told in softer words, never hidden. It changes
 * nothing that is done: the start is 6.3 step 0's restore (storage 7.4). */
int gzp_wallet_setup_interrupted(const gzp_wallet_t *w);
/* The wallet port's change mark (wport.h, M-3 of the review of PR 91): the
 * lowest change index never handed out, sealed with the vault in change.gzm
 * (the start counter's seal), replaced atomically and synced. read: 0 and the
 * mark (0 when there is none) and whether the change chain is read wide
 * (no file, or this start is a restore: the mark may be behind);
 * -1 if it cannot be read or does not open.
 * write: 0 once it is on disk with its folder synced; -1 otherwise. */
int gzp_wallet_change_mark_read(gzp_wallet_t *w, uint32_t *mark, int *wide);
int gzp_wallet_change_mark_write(gzp_wallet_t *w, uint32_t mark, int wide);
/* The wallet port's receive mark, receive.gzm (storage 10.5), sealed beside it:
 * read gives the mark and `missing`: 0 kept; 1 no file (lost, or a restore into
 * a new folder); 2 the file did not open (read as missing, and told). -1 if it
 * cannot be read. write: 0 once it is on disk with its folder synced; -1 otherwise. */
int gzp_wallet_receive_mark_read(gzp_wallet_t *w, uint32_t *mark, int *missing);
int gzp_wallet_receive_mark_write(gzp_wallet_t *w, uint32_t mark);
#define GZP_RECEIVE_MARK_FIRST 1   /* set-up's receive mark: index 0 is the program's own */
/* For store_journal.c: the storage layer's folder and the unlocked keys
 * (NULL while locked). */
const gz_sc_store_t *gzp_wallet_sc_store(gzp_wallet_t *w);
gz_sc_unlocked_t *gzp_wallet_sc_unlocked(gzp_wallet_t *w);

#ifdef GZP_TEST_BUILD
/* gazpacho-test: set-up at the storage library's test floor (1 pass,
 * 8 KiB, the vectors' parameters) instead of the default, so the tests can
 * start many wallets, also under the slow sanitizers. */
void gzp_wallet_test_kdf_floor(gzp_wallet_t *w);
/* gazpacho-test (--test-restore-from): the next finish that opens storage
 * imports this backup of the journal first, as a restore. */
void gzp_wallet_test_restore_from(gzp_wallet_t *w, const char *backup);
/* gazpacho-test (--test-dump-journal): an unlock that only derives the keys:
 * no attempts file, no journal open, no clean-up; nothing is written. */
void gzp_wallet_test_keys_only(gzp_wallet_t *w);
/* gazpacho-test: seed() answers -2 (storage failed) while on. */
void gzp_wallet_test_seed_fault(gzp_wallet_t *w, int on);
/* gazpacho-test --test-entropy-hex: a new wallet's entropy (64 hex digits). */
int gzp_wallet_test_entropy(gzp_wallet_t *w, const char *hex);
/* gazpacho-test: when the derivation says wrong, a power cut (the power-cut
 * model of store.h) and SIGKILL, before finish writes anything. */
void gzp_wallet_test_cut_after_derive(gzp_wallet_t *w);
/* Tests: each passphrase derivation answers ms later (0: at once), so its
 * answer can land in a later second than its begin (12.3's rearm). */
void gzp_wallet_test_derive_delay(gzp_wallet_t *w, int ms);
/* Tests (--test-manual-clock): the wall clock begin, precount and the
 * derivation's answer read, in ms, set by the test and moved only by it (a
 * held derivation moves it by its delay instead of sleeping); 0 gives back
 * the real clock. gzp_wallet_test_clock() reads it (0: not injected). */
void gzp_wallet_test_clock_set(gzp_wallet_t *w, int64_t ms);
int64_t gzp_wallet_test_clock(const gzp_wallet_t *w);
/* gazpacho-test: keys.gzk forged with this wallet's ids over passphrase pw. */
int gzp_wallet_test_forge_keyfile(gzp_wallet_t *w, const uint8_t *pw, size_t len);
#endif

#endif
