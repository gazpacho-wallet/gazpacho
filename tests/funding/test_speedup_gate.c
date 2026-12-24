/* The speed-up gate (spec/safety-rule.md H16; spec/local-api.md 15.7,
 * D-speedup-1): gz_fund_speedup_check passes only a child of the funding's
 * handle. A replacement of the funding (its input spent again, at a higher
 * fee, as an RBF bump would) is refused in the core, whatever else it does:
 * the members' trees spend the funding's fixed txid. */
#include <stdio.h>
#include <string.h>

#include "gazpacho/funding.h"
#include "gazpacho/tree.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); fails++; } } while (0)

typedef struct { uint8_t txid[32]; uint32_t vout; } in_t;
typedef struct { uint64_t value; uint8_t script[34]; } out_t;

static int g_ss;   /* bytes of scriptSig on every input (0: none, as a segwit spend has) */

static size_t put_le(uint8_t *p, uint64_t v, int n)
{
    for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i));
    return (size_t)n;
}

/* A version-2 transaction; with `witness`, each input carries one 64-byte item. */
static size_t tx(uint8_t *b, const in_t *in, size_t n_in, const out_t *out, size_t n_out, int witness)
{
    size_t at = put_le(b, 2, 4);
    if (witness) {
        b[at++] = 0;
        b[at++] = 1;
    }
    b[at++] = (uint8_t)n_in;
    for (size_t i = 0; i < n_in; i++) {
        memcpy(b + at, in[i].txid, 32);
        at += 32;
        at += put_le(b + at, in[i].vout, 4);
        b[at++] = (uint8_t)g_ss;
        memset(b + at, 0x51, (size_t)g_ss);
        at += (size_t)g_ss;
        at += put_le(b + at, 0xfffffffdu, 4);
    }
    b[at++] = (uint8_t)n_out;
    for (size_t i = 0; i < n_out; i++) {
        at += put_le(b + at, out[i].value, 8);
        b[at++] = 34;
        memcpy(b + at, out[i].script, 34);
        at += 34;
    }
    if (witness)
        for (size_t i = 0; i < n_in; i++) {
            b[at++] = 1;
            b[at++] = 64;
            memset(b + at, 0x5a, 64);
            at += 64;
        }
    at += put_le(b + at, 0, 4);
    return at;
}

static out_t p2tr(uint64_t v, uint8_t fill)
{
    out_t o;
    o.value = v;
    o.script[0] = 0x51;
    o.script[1] = 0x20;
    memset(o.script + 2, fill, 32);
    return o;
}

int main(void)
{
    uint8_t f[1024], fs[1024], c[1024], fid[32];
    size_t fl, fsl, cl;
    in_t coin = {{0}, 3}, other = {{0}, 0};
    out_t fout[2] = {p2tr(500000, 0xfa), p2tr(17173, 0xcc)};
    memset(coin.txid, 0x11, 32);
    memset(other.txid, 0x22, 32);
    /* the funding: the host's coin to the factory's output 0 and its change at 1 */
    fl = tx(f, &coin, 1, fout, 2, 0);
    fsl = tx(fs, &coin, 1, fout, 2, 1);
    gz_tx_txid(f, fl, fid);

    /* The child of the handle passes, signed or not, with the funding signed or not. */
    {
        in_t h;
        out_t o = p2tr(17173 - 249, 0xcc);
        memcpy(h.txid, fid, 32);
        h.vout = 1;
        cl = tx(c, &h, 1, &o, 1, 1);
        /* Kills su-child-is-other. */
        CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_CHILD);
        CHECK(gz_fund_speedup_check(fs, fsl, 0, 1, c, cl) == GZ_FUND_SU_CHILD);
        cl = tx(c, &h, 1, &o, 1, 0);
        CHECK(gz_fund_speedup_check(fs, fsl, 0, 1, c, cl) == GZ_FUND_SU_CHILD);
        /* ... but not as a handle that is the factory's output, or no output at all */
        CHECK(gz_fund_speedup_check(f, fl, 0, 0, c, cl) == GZ_FUND_SU_NOT_HANDLE);
        CHECK(gz_fund_speedup_check(f, fl, 0, 2, c, cl) == GZ_FUND_SU_NOT_HANDLE);
        /* Kills su-shape-factory-vout. */
        CHECK(gz_fund_speedup_check(f, fl, 2, 1, c, cl) == GZ_FUND_SU_SHAPE);
        /* two outputs: not the one child Gazpacho builds */
        {
            out_t two[2] = {p2tr(8000, 0xcc), p2tr(8000, 0xdd)};
            /* Kills su-handle-two-out. */
            cl = tx(c, &h, 1, two, 2, 1);
            CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_NOT_HANDLE);
        }
        /* the handle and another coin */
        {
            in_t two[2];
            two[0] = h;
            two[1] = other;
            /* Kills su-handle-two-in. */
            cl = tx(c, two, 2, &o, 1, 1);
            CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_NOT_HANDLE);
        }
    }

    /* A replacement by fee after the members signed: the funding's own input,
     * the same outputs paying less change (so a higher fee), signed. Refused in
     * the core, and named a replacement however it is dressed. */
    {
        out_t bumped[2] = {p2tr(500000, 0xfa), p2tr(17173 - 5000, 0xcc)};
        cl = tx(c, &coin, 1, bumped, 2, 1);
        /* Kills su-no-replace-check, su-replace-txid-only. */
        CHECK(gz_fund_speedup_check(fs, fsl, 0, 1, c, cl) == GZ_FUND_SU_REPLACES);
        CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_REPLACES);
        /* a one-output spend-back of the input: also a replacement */
        cl = tx(c, &coin, 1, &bumped[1], 1, 1);
        CHECK(gz_fund_speedup_check(fs, fsl, 0, 1, c, cl) == GZ_FUND_SU_REPLACES);
        /* hidden behind the handle as a second input: still a replacement */
        {
            in_t two[2];
            memcpy(two[0].txid, fid, 32);
            two[0].vout = 1;
            two[1] = coin;
            /* Kills su-replace-first-input. */
            cl = tx(c, two, 2, &bumped[1], 1, 1);
            CHECK(gz_fund_speedup_check(fs, fsl, 0, 1, c, cl) == GZ_FUND_SU_REPLACES);
        }
    }

    /* A funding of two coins: spending its second input again is a replacement too. */
    {
        uint8_t f2[1024];
        size_t f2l;
        in_t two[2], h2;
        out_t o = p2tr(17173 - 249, 0xcc);
        two[0] = coin;
        two[1] = other;
        f2l = tx(f2, two, 2, fout, 2, 0);
        /* Kills su-replace-first-funding-input. */
        cl = tx(c, &other, 1, &o, 1, 1);
        CHECK(gz_fund_speedup_check(f2, f2l, 0, 1, c, cl) == GZ_FUND_SU_REPLACES);
        gz_tx_txid(f2, f2l, h2.txid);
        h2.vout = 1;
        cl = tx(c, &h2, 1, &o, 1, 1);
        CHECK(gz_fund_speedup_check(f2, f2l, 0, 1, c, cl) == GZ_FUND_SU_CHILD);
    }

    /* Not the handle: output 1 of another transaction; output 2 of a funding with three
     * outputs; the handle spent with a scriptSig (a P2TR key-path child has none). */
    {
        uint8_t f3[1024];
        size_t f3l;
        in_t h;
        out_t o = p2tr(17173 - 249, 0xcc), three[3] = {p2tr(500000, 0xfa), p2tr(17173, 0xcc), p2tr(9000, 0xbb)};
        /* Kills su-handle-other-tx. */
        memcpy(h.txid, other.txid, 32);
        h.vout = 1;
        cl = tx(c, &h, 1, &o, 1, 1);
        CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_NOT_HANDLE);
        /* Kills su-handle-other-vout. */
        f3l = tx(f3, &coin, 1, three, 3, 0);
        gz_tx_txid(f3, f3l, h.txid);
        h.vout = 2;
        cl = tx(c, &h, 1, &o, 1, 1);
        CHECK(gz_fund_speedup_check(f3, f3l, 0, 1, c, cl) == GZ_FUND_SU_NOT_HANDLE);
        CHECK(gz_fund_speedup_check(f3, f3l, 0, 2, c, cl) == GZ_FUND_SU_CHILD);
        memcpy(h.txid, fid, 32);
        h.vout = 1;
        /* Kills su-handle-scriptsig. */
        g_ss = 1;
        cl = tx(c, &h, 1, &o, 1, 0);
        g_ss = 0;
        CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_NOT_HANDLE);
    }

    /* A transaction with no input at all spends nothing: not a speed-up of anything. */
    {
        uint8_t z[64];
        size_t zl = put_le(z, 2, 4);
        z[zl++] = 0;   /* no inputs (the parser may read this as a segwit marker: refused either way) */
        z[zl++] = 1;
        zl += put_le(z + zl, 1000, 8);
        z[zl++] = 0;
        zl += put_le(z + zl, 0, 4);
        CHECK(gz_fund_speedup_check(f, fl, 0, 1, z, zl) == GZ_FUND_SU_SHAPE);
    }

    /* The factory's output: what every member's tree spends. */
    {
        in_t fo;
        out_t o = p2tr(400000, 0xee);
        memcpy(fo.txid, fid, 32);
        fo.vout = 0;
        cl = tx(c, &fo, 1, &o, 1, 1);
        /* Kills su-no-factory-check, su-factory-any-vout. */
        CHECK(gz_fund_speedup_check(f, fl, 0, 1, c, cl) == GZ_FUND_SU_FACTORY_OUTPUT);
    }

    /* Not transactions. */
    CHECK(gz_fund_speedup_check(f, fl, 0, 1, f, 10) == GZ_FUND_SU_SHAPE);
    CHECK(gz_fund_speedup_check(f, 10, 0, 1, f, fl) == GZ_FUND_SU_SHAPE);
    CHECK(gz_fund_speedup_check(NULL, 0, 0, 1, f, fl) == GZ_FUND_SU_SHAPE);
    CHECK(gz_fund_speedup_check(f, fl, 0, 1, NULL, 0) == GZ_FUND_SU_SHAPE);
    /* Kills su-name-replaces. */
    CHECK(!strcmp(gz_fund_su_name(GZ_FUND_SU_REPLACES), "replaces_funding"));
    CHECK(!strcmp(gz_fund_su_name(GZ_FUND_SU_CHILD), "child"));

    if (fails) {
        fprintf(stderr, "test_speedup_gate: %d failure(s)\n", fails);
        return 1;
    }
    printf("test_speedup_gate: ok\n");
    return 0;
}
