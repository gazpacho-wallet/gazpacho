/* The plain driver of fuzz_disc_listing (CTest; libFuzzer builds leave it
 * out, docs/notes/ci.md): mutations of the seeds (bit flips, boundary bytes,
 * BigSize prefixes, insertions, deletions, truncation, splicing), each handed
 * to LLVMFuzzerTestOneInput, which aborts on a broken invariant.
 *
 * usage: fuzz_disc_listing ITERATIONS [SEED]   or   fuzz_disc_listing FILE... */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
void disc_fuzz_seeds(void (*add)(const uint8_t *b, size_t n));

#define MAXB 6000
typedef struct { uint8_t b[MAXB]; size_t n; } blob_t;
static blob_t corpus[16];
static int n_corpus;
static uint64_t S = 0x9e3779b97f4a7c15ull;

static uint64_t rnd(void) { S ^= S << 13; S ^= S >> 7; S ^= S << 17; return S; }
static size_t below(size_t n) { return n ? (size_t)(rnd() % n) : 0; }

static void add(const uint8_t *b, size_t n)
{
    if (n <= MAXB && n_corpus < 16) { memcpy(corpus[n_corpus].b, b, n); corpus[n_corpus++].n = n; }
}

static size_t mutate(const blob_t *in, uint8_t *out)
{
    static const uint8_t special[] = {0x00, 0x01, 0x02, 0x04, 0x06, 0x08, 0x0a, 0x0b, 0x0c, 0x20, 0x21, 0x40,
                                      0x7f, 0x80, 0xef, 0xf0, 0xf1, 0xfc, 0xfd, 0xfe, 0xff};
    size_t n = in->n, k, rounds = 1 + below(4), r;
    memcpy(out, in->b, n);
    for (r = 0; r < rounds; r++) {
        switch (below(7)) {
        case 0: if (n > 2) out[2 + below(n - 2)] ^= (uint8_t)(1u << below(8)); break;
        case 1: if (n > 2) out[2 + below(n - 2)] = special[below(sizeof special)]; break;
        case 2: if (n > 3) n = 3 + below(n - 3); break;                       /* truncate */
        case 3: if (n + 4 < MAXB) {                                             /* insert */
                    k = 2 + below(n - 1);
                    memmove(out + k + 3, out + k, n - k);
                    out[k] = special[below(sizeof special)]; out[k + 1] = (uint8_t)rnd(); out[k + 2] = (uint8_t)rnd();
                    n += 3;
                } break;
        case 4: if (n > 6) { k = 2 + below(n - 4); memmove(out + k, out + k + 2, n - k - 2); n -= 2; } break;  /* delete */
        case 5: {                                                               /* splice another seed's tail */
                    const blob_t *o = &corpus[below((size_t)n_corpus)];
                    size_t from = o->n > 2 ? 2 + below(o->n - 2) : o->n, at = n > 2 ? 2 + below(n - 2) : n;
                    size_t len = o->n - from;
                    if (at + len > MAXB) len = MAXB - at;
                    memcpy(out + at, o->b + from, len);
                    n = at + len;
                } break;
        default: out[0] = (uint8_t)below(6); out[1] = (uint8_t)rnd(); break;    /* another mode or chain byte */
        }
    }
    return n;
}

int main(int argc, char **argv)
{
    static uint8_t buf[MAXB];
    char *end;
    long iters, i;
    int f;
    if (argc < 2) return 2;
    iters = strtol(argv[1], &end, 10);
    if (*end) {
        for (f = 1; f < argc; f++) {
            FILE *fp = fopen(argv[f], "rb");
            size_t n;
            if (!fp) return 2;
            n = fread(buf, 1, sizeof buf, fp);
            fclose(fp);
            LLVMFuzzerTestOneInput(buf, n);
        }
        return 0;
    }
    if (argc > 2) S ^= strtoull(argv[2], NULL, 10) * 0x2545f4914f6cdd1dull;
    disc_fuzz_seeds(add);
    for (f = 0; f < n_corpus; f++) LLVMFuzzerTestOneInput(corpus[f].b, corpus[f].n);
    for (i = 0; i < iters; i++) {
        size_t n = mutate(&corpus[below((size_t)n_corpus)], buf);
        LLVMFuzzerTestOneInput(buf, n);
    }
    printf("RESULT: PASS (%ld inputs)\n", iters);
    return 0;
}
