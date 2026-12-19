/* hostpath_regtest: the host's own defence against replacement cycling
 * (core/exit/exit_hostpath.h; REPLACEMENT-CYCLING.md 6.2, 7.3), driven against
 * a real regtest node by tests/regtest/hostpath_regtest.py (CYC-6b: the
 * classic attack on the host's HTLC-timeout). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * One command a line on stdin, the answer lines then "end" on stdout. Txids
 * are in display order (as bitcoind shows them).
 *   begin STAKE DEADLINE A EARLY_BP LATE_BP MAX_SAT INCR HASH LEVEL_TXID VSIZE FEE ANCHOR_VOUT
 *         ANCHOR_VALUE CONTESTED_TXID CONTESTED_VOUT LOCK DUE EST FEE_CAP
 *       one level: the HTLC-timeout (a keyed anchor; its commitment already
 *       confirmed), contested on CONTESTED_TXID:CONTESTED_VOUT; both shares
 *       0: no climb; MAX_SAT the path's ceiling; FEE_CAP the host's fee cap
 *   tip H EST                          -> "push LEVEL KIND FEE LOCK", "alert N"
 *   pushed LEVEL CHILD FEE             -> "fresh 1|0"
 *   spent TXID VOUT SPENDER CONF SERVERS HEX|-  -> "push ...", "settle SECRET", "alert N"
 *   gone TXID VOUT SPENDER             -> "push ...", "alert N"
 *   confirmed LEVEL H SPENDER|-
 *   state                              -> "state PAID CONFLICTS SUSPECTED L HELD"
 *   quit */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/exit_hostpath.h"

void tr_sha256(const uint8_t *data, size_t len, uint8_t out[32]);

static gz_xh_t H;
static uint8_t TXB[400000];

static int hexbyte(const char *s, uint8_t *b)
{
    unsigned v;
    if (sscanf(s, "%2x", &v) != 1) return 0;
    *b = (uint8_t)v;
    return 1;
}

static int hex_in(const char *s, uint8_t *out, size_t n)
{
    if (strlen(s) != 2 * n) return 0;
    for (size_t i = 0; i < n; i++)
        if (!hexbyte(s + 2 * i, &out[i])) return 0;
    return 1;
}

/* A txid in display order to internal order. */
static int txid_in(const char *s, uint8_t t[32])
{
    uint8_t d[32];
    if (!hex_in(s, d, 32)) return 0;
    for (size_t i = 0; i < 32; i++) t[i] = d[31 - i];
    return 1;
}

static void put_hex(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) printf("%02x", p[i]);
}

static void put_push(const gz_xh_push_t *p)
{
    if (p->kind == GZ_XH_PUSH_NONE) return;
    printf("push %u %u %llu %u\n", p->level, p->kind, (unsigned long long)p->fee, p->lock);
}

int main(void)
{
    static char line[2 * sizeof TXB + 512], a[80], b[80], c[80], hexbuf[2 * sizeof TXB + 2];
    unsigned long long u[20];
    while (fgets(line, sizeof line, stdin)) {
        if (strncmp(line, "quit", 4) == 0) break;
        if (strncmp(line, "begin ", 6) == 0) {
            gz_xh_cfg_t cfg;
            char hash[80], lt[80], ct[80];
            memset(&cfg, 0, sizeof cfg);
            if (sscanf(line, "begin %llu %llu %llu %llu %llu %llu %llu %79s %79s %llu %llu %llu %llu %79s %llu %llu %llu %llu %llu",
                       &u[0], &u[1], &u[2], &u[3], &u[4], &u[5], &u[6], hash, lt, &u[7], &u[8], &u[9], &u[10], ct, &u[11],
                       &u[12], &u[13], &u[14], &u[15]) != 19
                || !hex_in(hash, cfg.hash, 32) || !txid_in(lt, cfg.level[0].txid) || !txid_in(ct, cfg.level[0].contested_txid)) {
                fprintf(stderr, "bad begin\n");
                return 2;
            }
            cfg.stake = u[0];
            cfg.deadline = (uint32_t)u[1];
            cfg.A = (uint32_t)u[2];
            cfg.budget.early_bp = (uint16_t)u[3];
            cfg.budget.late_bp = (uint16_t)u[4];
            cfg.budget.max_sat = u[5];
            cfg.incr_relay = (uint32_t)u[6];
            cfg.fee_cap = u[15];
            cfg.has_hash = 1;
            cfg.sha256 = tr_sha256;
            cfg.n_levels = 1;
            cfg.level[0].vsize = (uint32_t)u[7];
            cfg.level[0].fee = u[8];
            cfg.level[0].anchor_vout = (uint32_t)u[9];
            cfg.level[0].anchor_value = u[10];
            cfg.level[0].keyless = 0;
            cfg.level[0].handle_vout = GZ_XH_NONE;
            cfg.level[0].contested = 1;
            cfg.level[0].contested_vout = (uint32_t)u[11];
            cfg.level[0].lock = (uint32_t)u[12];
            if (!gz_xh_begin(&H, &cfg, (uint32_t)u[13], (uint32_t)u[14])) {
                fprintf(stderr, "begin refused\n");
                return 2;
            }
        } else if (sscanf(line, "tip %llu %llu", &u[0], &u[1]) == 2) {
            gz_xh_push_t p;
            uint8_t alert = 0;
            (void)gz_xh_tip(&H, (uint32_t)u[0], (uint32_t)u[1], &p, &alert);
            put_push(&p);
            if (alert) printf("alert %u\n", alert);
        } else if (sscanf(line, "pushed %llu %79s %llu", &u[0], a, &u[1]) == 3) {
            uint8_t t[32];
            if (!txid_in(a, t)) return 2;
            printf("fresh %d\n", gz_xh_pushed(&H, (uint32_t)u[0], t, u[1]));
        } else if (sscanf(line, "spent %79s %llu %79s %llu %llu %s", a, &u[0], b, &u[1], &u[2], hexbuf) == 6) {
            uint8_t t[32], sp[32];
            size_t n = 0;
            gz_xh_seen_t s;
            if (!txid_in(a, t) || !txid_in(b, sp)) return 2;
            if (strcmp(hexbuf, "-") != 0) {
                n = strlen(hexbuf) / 2;
                if (n > sizeof TXB || !hex_in(hexbuf, TXB, n)) return 2;
            }
            gz_xh_spend_seen(&H, t, (uint32_t)u[0], sp, (uint32_t)u[1], (uint32_t)u[2], n ? TXB : NULL, n, 0, &s);
            put_push(&s.push);
            if (s.settle) {
                printf("settle ");
                put_hex(s.secret, 32);
                printf("\n");
            }
            if (s.alert) printf("alert %u\n", s.alert);
        } else if (sscanf(line, "gone %79s %llu %79s", a, &u[0], b) == 3) {
            uint8_t t[32], sp[32];
            gz_xh_seen_t s;
            if (!txid_in(a, t) || !txid_in(b, sp)) return 2;
            gz_xh_spend_gone(&H, t, (uint32_t)u[0], sp, &s);
            put_push(&s.push);
            if (s.alert) printf("alert %u\n", s.alert);
        } else if (sscanf(line, "confirmed %llu %llu %79s", &u[0], &u[1], c) == 3) {
            uint8_t t[32];
            if (strcmp(c, "-") != 0 && !txid_in(c, t)) return 2;
            gz_xh_confirmed(&H, (uint32_t)u[0], (uint32_t)u[1], strcmp(c, "-") != 0 ? t : NULL);
        } else if (strncmp(line, "state", 5) == 0) {
            printf("state %llu %u %u %u %u\n", (unsigned long long)gz_xh_paid(&H), H.conflicts, H.cycling_suspected, H.path.L,
                   H.held);
        } else {
            fprintf(stderr, "unknown command: %s", line);
            return 2;
        }
        printf("end\n");
        fflush(stdout);
    }
    return 0;
}
