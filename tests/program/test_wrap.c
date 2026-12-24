/* SPDX-License-Identifier: MIT */
/* DG-T6a's work counters (program/test_work.h): link-time wrappers for the
 * test executables gazpacho-test and gazpacho-test-diagout only
 * (program/CMakeLists.txt links them with -Wl,--wrap=NAME for every NAME
 * here). Each counts one call, on the calling thread, then calls the real
 * function: log output and formatting, hashes and other crypto, heap
 * allocations, and system calls. Only the program's own code is counted (the
 * calls its objects make), which is where a trace hook's work would be.
 *
 * A signal handler's own work is not the interrupted code's: the program's
 * handlers are installed through trampolines that put the thread's counts
 * back as they were when the handler returns (main.c's SIGTERM handler
 * writes to the stop pipe, and the signal may land inside a hook). */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "test_work.h"

/* Only the outermost wrapped call is counted. A library linked statically has
 * its own calls wrapped too (the MemorySanitizer build links OpenSSL
 * statically: SHA256 there allocates through the wrapped malloc); those are
 * the library's work inside the call the program made, which is counted
 * once, in its own kind, whichever way the library is linked. */
static _Thread_local unsigned wrap_depth;
#define COUNTED_(cat, name, r, call)                                                                                  \
    do {                                                                                                              \
        if (wrap_depth == 0) gzp_test_count_at(cat, name);                                                            \
        wrap_depth++;                                                                                                 \
        r = call;                                                                                                     \
        wrap_depth--;                                                                                                 \
    } while (0)

#define W(cat, ret, name, params, args)                                                                               \
    ret __real_##name params;                                                                                         \
    ret __wrap_##name params;                                                                                         \
    ret __wrap_##name params                                                                                          \
    {                                                                                                                 \
        ret r;                                                                                                        \
        COUNTED_(cat, #name, r, __real_##name args);                                                                  \
        return r;                                                                                                     \
    }

/* ---- log output and formatting ----------------------------------------------------- */
#define L GZP_TW_LOG
W(L, int, vprintf, (const char *f, va_list ap), (f, ap))
W(L, int, vfprintf, (FILE *s, const char *f, va_list ap), (s, f, ap))
W(L, int, vsnprintf, (char *b, size_t n, const char *f, va_list ap), (b, n, f, ap))
W(L, int, putchar, (int c), (c))
W(L, int, puts, (const char *s), (s))
W(L, int, fputc, (int c, FILE *s), (c, s))
W(L, int, fputs, (const char *b, FILE *s), (b, s))
W(L, size_t, fwrite, (const void *p, size_t n, size_t m, FILE *s), (p, n, m, s))
W(L, int, fflush, (FILE *s), (s))
int __real___vprintf_chk(int flag, const char *f, va_list ap);
int __real___vfprintf_chk(FILE *s, int flag, const char *f, va_list ap);
int __real___vsnprintf_chk(char *b, size_t n, int flag, size_t len, const char *f, va_list ap);
W(L, int, __vprintf_chk, (int flag, const char *f, va_list ap), (flag, f, ap))
W(L, int, __vfprintf_chk, (FILE *s, int flag, const char *f, va_list ap), (s, flag, f, ap))
W(L, int, __vsnprintf_chk, (char *b, size_t n, int flag, size_t len, const char *f, va_list ap), (b, n, flag, len, f, ap))

/* The variadic ones go through their va_list forms (not counted twice: the
 * real va_list form is called). */
#define V(ret, name, params, last, call)                                                                              \
    ret __wrap_##name params;                                                                                         \
    ret __wrap_##name params                                                                                          \
    {                                                                                                                 \
        va_list ap;                                                                                                   \
        ret r;                                                                                                        \
        va_start(ap, last);                                                                                           \
        COUNTED_(GZP_TW_LOG, #name, r, call);                                                                         \
        va_end(ap);                                                                                                   \
        return r;                                                                                                     \
    }
V(int, printf, (const char *f, ...), f, __real_vprintf(f, ap))
V(int, fprintf, (FILE *s, const char *f, ...), f, __real_vfprintf(s, f, ap))
V(int, snprintf, (char *b, size_t n, const char *f, ...), f, __real_vsnprintf(b, n, f, ap))
V(int, __printf_chk, (int flag, const char *f, ...), f, __real___vprintf_chk(flag, f, ap))
V(int, __fprintf_chk, (FILE *s, int flag, const char *f, ...), f, __real___vfprintf_chk(s, flag, f, ap))
V(int, __snprintf_chk, (char *b, size_t n, int flag, size_t len, const char *f, ...), f,
  __real___vsnprintf_chk(b, n, flag, len, f, ap))
#undef L

/* ---- hashes and other crypto -------------------------------------------------------- */
#define H GZP_TW_HASH
W(H, unsigned char *, SHA256, (const unsigned char *d, size_t n, unsigned char *md), (d, n, md))
W(H, int, EVP_Digest, (const void *d, size_t n, unsigned char *md, unsigned int *s, const EVP_MD *t, ENGINE *e),
  (d, n, md, s, t, e))
W(H, int, EVP_DigestInit_ex, (EVP_MD_CTX *c, const EVP_MD *t, ENGINE *e), (c, t, e))
W(H, int, EVP_DigestUpdate, (EVP_MD_CTX *c, const void *d, size_t n), (c, d, n))
W(H, int, EVP_DigestFinal_ex, (EVP_MD_CTX *c, unsigned char *md, unsigned int *s), (c, md, s))
W(H, unsigned char *, HMAC,
  (const EVP_MD *m, const void *k, int kl, const unsigned char *d, size_t n, unsigned char *md, unsigned int *ml),
  (m, k, kl, d, n, md, ml))
W(H, int, PKCS5_PBKDF2_HMAC,
  (const char *p, int pl, const unsigned char *s, int sl, int it, const EVP_MD *m, int kl, unsigned char *o),
  (p, pl, s, sl, it, m, kl, o))
W(H, int, EVP_CipherInit_ex,
  (EVP_CIPHER_CTX *c, const EVP_CIPHER *t, ENGINE *e, const unsigned char *k, const unsigned char *iv, int enc),
  (c, t, e, k, iv, enc))
W(H, int, EVP_CipherUpdate, (EVP_CIPHER_CTX *c, unsigned char *o, int *ol, const unsigned char *i, int il),
  (c, o, ol, i, il))
W(H, int, EVP_CipherFinal_ex, (EVP_CIPHER_CTX *c, unsigned char *o, int *ol), (c, o, ol))
W(H, int, RAND_bytes, (unsigned char *b, int n), (b, n))
#undef H

/* ---- heap allocations ------------------------------------------------------------------ */
#define A GZP_TW_ALLOC
W(A, void *, malloc, (size_t n), (n))
W(A, void *, calloc, (size_t n, size_t m), (n, m))
W(A, void *, realloc, (void *p, size_t n), (p, n))
W(A, void *, aligned_alloc, (size_t a, size_t n), (a, n))
W(A, int, posix_memalign, (void **p, size_t a, size_t n), (p, a, n))
W(A, char *, strdup, (const char *s), (s))
W(A, void *, mmap, (void *a, size_t n, int pr, int fl, int fd, off_t o), (a, n, pr, fl, fd, o))
#undef A

/* ---- system calls ---------------------------------------------------------------------- */
#define S GZP_TW_SYSCALL
W(S, ssize_t, read, (int fd, void *b, size_t n), (fd, b, n))
W(S, ssize_t, write, (int fd, const void *b, size_t n), (fd, b, n))
W(S, ssize_t, pread, (int fd, void *b, size_t n, off_t o), (fd, b, n, o))
W(S, ssize_t, pwrite, (int fd, const void *b, size_t n, off_t o), (fd, b, n, o))
ssize_t __real___read_chk(int fd, void *b, size_t n, size_t bl);
ssize_t __real___pread_chk(int fd, void *b, size_t n, off_t o, size_t bl);
int __real___poll_chk(struct pollfd *f, nfds_t n, int t, size_t fl);
W(S, ssize_t, __read_chk, (int fd, void *b, size_t n, size_t bl), (fd, b, n, bl))
W(S, ssize_t, __pread_chk, (int fd, void *b, size_t n, off_t o, size_t bl), (fd, b, n, o, bl))
W(S, int, __poll_chk, (struct pollfd *f, nfds_t n, int t, size_t fl), (f, n, t, fl))
W(S, int, poll, (struct pollfd *f, nfds_t n, int t), (f, n, t))
W(S, ssize_t, recv, (int fd, void *b, size_t n, int fl), (fd, b, n, fl))
W(S, ssize_t, send, (int fd, const void *b, size_t n, int fl), (fd, b, n, fl))
W(S, ssize_t, sendto, (int fd, const void *b, size_t n, int fl, const struct sockaddr *a, socklen_t l),
  (fd, b, n, fl, a, l))
W(S, int, connect, (int fd, const struct sockaddr *a, socklen_t l), (fd, a, l))
W(S, int, accept4, (int fd, struct sockaddr *a, socklen_t *l, int fl), (fd, a, l, fl))
W(S, int, socket, (int d, int t, int p), (d, t, p))
W(S, int, close, (int fd), (fd))
W(S, int, fsync, (int fd), (fd))
W(S, int, fdatasync, (int fd), (fd))
W(S, int, fstat, (int fd, struct stat *s), (fd, s))
W(S, int, stat, (const char *p, struct stat *s), (p, s))
W(S, int, lstat, (const char *p, struct stat *s), (p, s))
W(S, off_t, lseek, (int fd, off_t o, int w), (fd, o, w))
W(S, int, ftruncate, (int fd, off_t n), (fd, n))
W(S, int, rename, (const char *a, const char *b), (a, b))
W(S, int, unlink, (const char *p), (p))
W(S, int, mkdir, (const char *p, mode_t m), (p, m))
W(S, int, access, (const char *p, int m), (p, m))
W(S, FILE *, fopen, (const char *p, const char *m), (p, m))
W(S, int, fclose, (FILE *s), (s))
W(S, size_t, fread, (void *p, size_t n, size_t m, FILE *s), (p, n, m, s))
W(S, DIR *, opendir, (const char *p), (p))
W(S, struct dirent *, readdir, (DIR *d), (d))
W(S, ssize_t, getrandom, (void *b, size_t n, unsigned int fl), (b, n, fl))
W(S, int, nanosleep, (const struct timespec *a, struct timespec *b), (a, b))
W(S, int, usleep, (useconds_t u), (u))
#undef S

/* open's mode is there only with O_CREAT or O_TMPFILE. */
int __real_open(const char *p, int fl, ...);
int __wrap_open(const char *p, int fl, ...);
int __wrap_open(const char *p, int fl, ...)
{
    mode_t m = 0;
    int r;
    if (fl & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, fl);
        m = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
    }
    COUNTED_(GZP_TW_SYSCALL, "open", r, __real_open(p, fl, m));
    return r;
}

/* ---- signal handlers: their work never counted against what they interrupt ---- */
#define SIG_SLOTS 65
static void (*volatile user_handler[SIG_SLOTS])(int);
static void (*volatile user_action[SIG_SLOTS])(int, siginfo_t *, void *);

static void tramp_handler(int sig)
{
    uint64_t saved[GZP_TW__N];
    memcpy(saved, gzp_test_work, sizeof saved);
    if (sig > 0 && sig < SIG_SLOTS && user_handler[sig]) user_handler[sig](sig);
    memcpy(gzp_test_work, saved, sizeof saved);
}

static void tramp_action(int sig, siginfo_t *info, void *uc)
{
    uint64_t saved[GZP_TW__N];
    memcpy(saved, gzp_test_work, sizeof saved);
    if (sig > 0 && sig < SIG_SLOTS && user_action[sig]) user_action[sig](sig, info, uc);
    memcpy(gzp_test_work, saved, sizeof saved);
}

static int is_function(void (*h)(int)) { return h != SIG_DFL && h != SIG_IGN && h != SIG_ERR; }

int __real_sigaction(int sig, const struct sigaction *act, struct sigaction *old);
int __wrap_sigaction(int sig, const struct sigaction *act, struct sigaction *old);
int __wrap_sigaction(int sig, const struct sigaction *act, struct sigaction *old)
{
    struct sigaction a;
    void (*prev_handler)(int) = NULL;
    void (*prev_action)(int, siginfo_t *, void *) = NULL;
    int r;
    if (sig <= 0 || sig >= SIG_SLOTS) return __real_sigaction(sig, act, old);
    prev_handler = user_handler[sig];
    prev_action = user_action[sig];
    if (act && (act->sa_flags & SA_SIGINFO) && act->sa_sigaction) {
        a = *act;
        user_action[sig] = act->sa_sigaction;
        a.sa_sigaction = tramp_action;
        act = &a;
    } else if (act && !(act->sa_flags & SA_SIGINFO) && is_function(act->sa_handler)) {
        a = *act;
        user_handler[sig] = act->sa_handler;
        a.sa_handler = tramp_handler;
        act = &a;
    }
    r = __real_sigaction(sig, act, old);
    if (r == 0 && old) { /* the caller sees its own handler, never the trampoline */
        if ((old->sa_flags & SA_SIGINFO) && old->sa_sigaction == tramp_action) old->sa_sigaction = prev_action;
        else if (!(old->sa_flags & SA_SIGINFO) && old->sa_handler == tramp_handler) old->sa_handler = prev_handler;
    }
    return r;
}

typedef void (*gzp_sig_t)(int);
/* The handler signal() returns is read with sigaction, not taken from the
 * real signal(): MemorySanitizer's signal() returns the runtime's own
 * internal handler, not the one it was given (its sigaction returns the one
 * given), so the trampoline would never be recognised and the caller would
 * get a handler that is neither its own nor the trampoline. */
static gzp_sig_t install(gzp_sig_t (*real)(int, gzp_sig_t), int sig, gzp_sig_t h)
{
    struct sigaction o;
    gzp_sig_t prev;
    if (sig <= 0 || sig >= SIG_SLOTS) return real(sig, h);
    if (__real_sigaction(sig, NULL, &o) != 0) return SIG_ERR;
    if ((o.sa_flags & SA_SIGINFO) && o.sa_sigaction == tramp_action) {
        o.sa_sigaction = user_action[sig];
        prev = o.sa_handler; /* the union read as the real signal() reads it */
    } else if (!(o.sa_flags & SA_SIGINFO) && o.sa_handler == tramp_handler)
        prev = user_handler[sig];
    else
        prev = o.sa_handler;
    if (is_function(h)) {
        user_handler[sig] = h;
        h = tramp_handler;
    }
    if (real(sig, h) == SIG_ERR) return SIG_ERR;
    return prev; /* the caller sees its own handler, never the trampoline */
}
gzp_sig_t __real_signal(int sig, gzp_sig_t h);
gzp_sig_t __wrap_signal(int sig, gzp_sig_t h);
gzp_sig_t __wrap_signal(int sig, gzp_sig_t h) { return install(__real_signal, sig, h); }
gzp_sig_t __real___sysv_signal(int sig, gzp_sig_t h);
gzp_sig_t __wrap___sysv_signal(int sig, gzp_sig_t h);
gzp_sig_t __wrap___sysv_signal(int sig, gzp_sig_t h) { return install(__real___sysv_signal, sig, h); }
