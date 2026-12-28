/* The second build of design 2's payouts: upstream draft #508's factory
 * library at 6e79b537 (tests/oracle/upstream/, IMPORT.md), driven the way
 * core/tree/import/tree_import.c drives the pinned import, except that the
 * builder is given the end height E (#508 builds no payout at 0,
 * factory_payout.c factory_build_payouts). DESIGN-2-BUILD.md 2.4 (c), piece B5.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * A separate program because #508's factory.c defines the same symbols as
 * the pinned one that gazpacho_tree_import links: the two cannot share an
 * executable. test_oracle_payout runs this program and compares its output
 * with core/tree/payout.c.
 *
 * usage: oracle_508 <request file>
 *
 * Request, one item per line:
 *   levels <n> <a1> ... <an>
 *   fixed <D>
 *   csv <spare delay>
 *   rate <tree fee rate, sat/kvB>
 *   end <E>
 *   funding <txid hex, internal order> <vout> <amount> <script hex>
 *   host <33-byte key hex>
 *   member <33-byte key hex>          (one per member, in order)
 *   capacity <sat> <stock sat>        (optional: every member's channel and every
 *                                      leaf's host stock, #508's capacity mode;
 *                                      absent: the funding split by tree shape)
 *
 * Output (stdout), every transaction unsigned and without witness:
 *   node <i> <parent> <parent_vout> <tx hex>
 *   payout <node> <vout> <kind 1 tree | 2 channel | 3 stock> <members, comma-separated participants>
 *          <spent amount> <spent script hex> <tx hex> <sighash hex>
 *   dist <tx hex> <sighash hex>
 *   end
 * Or "refused <where>" and exit status 2 when #508's builder refuses.
 *
 * THE KEYS IT IS GIVEN ARE TEST KEYS; it holds no secret. */
#include "superscalar/factory.h"

#include <secp256k1.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXM 256

static int unhex(const char *s, unsigned char *out, size_t want)
{
    size_t i;
    if (strlen(s) != 2 * want) return 0;
    for (i = 0; i < want; i++) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return 0;
        out[i] = (unsigned char)v;
    }
    return 1;
}

static void hex(const unsigned char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) printf("%02x", b[i]);
}

static int refuse(const char *where)
{
    printf("refused %s\n", where);
    return 2;
}

int main(int argc, char **argv)
{
    static unsigned char member[MAXM][33];
    static secp256k1_pubkey pks[MAXM + 1];
    static tx_output_t douts[FACTORY_MAX_SIGNERS + 1];
    unsigned char host[33], ftxid[32], fscript[34];
    uint8_t levels[16];
    size_t n_levels = 0, n = 0, i;
    unsigned D = 0, csv = 0, fvout = 0, E = 0;
    unsigned long long rate = 0, famount = 0;
    unsigned long long capacity = 0, stock = 0;
    int have_host = 0, have_funding = 0;
    char line[1024], a[8][300];
    FILE *in;
    factory_t *f;
    secp256k1_context *ctx;

    if (argc != 2 || !(in = fopen(argv[1], "r"))) {
        fprintf(stderr, "usage: oracle_508 <request file>\n");
        return 1;
    }
    while (fgets(line, sizeof line, in)) {
        int k = sscanf(line, "%299s %299s %299s %299s %299s %299s %299s %299s", a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
        if (k < 1) continue;
        if (!strcmp(a[0], "levels") && k >= 2) {
            n_levels = (size_t)strtoul(a[1], NULL, 10);
            if (n_levels < 1 || n_levels > 6 || (size_t)k != n_levels + 2) return 1;
            for (i = 0; i < n_levels; i++) levels[i] = (uint8_t)strtoul(a[2 + i], NULL, 10);
        } else if (!strcmp(a[0], "fixed") && k == 2) D = (unsigned)strtoul(a[1], NULL, 10);
        else if (!strcmp(a[0], "csv") && k == 2) csv = (unsigned)strtoul(a[1], NULL, 10);
        else if (!strcmp(a[0], "rate") && k == 2) rate = strtoull(a[1], NULL, 10);
        else if (!strcmp(a[0], "end") && k == 2) E = (unsigned)strtoul(a[1], NULL, 10);
        else if (!strcmp(a[0], "funding") && k == 5) {
            if (!unhex(a[1], ftxid, 32) || !unhex(a[4], fscript, 34)) return 1;
            fvout = (unsigned)strtoul(a[2], NULL, 10);
            famount = strtoull(a[3], NULL, 10);
            have_funding = 1;
        } else if (!strcmp(a[0], "host") && k == 2) {
            if (!unhex(a[1], host, 33)) return 1;
            have_host = 1;
        } else if (!strcmp(a[0], "capacity") && k == 3) {
            capacity = strtoull(a[1], NULL, 10);
            stock = strtoull(a[2], NULL, 10);
        } else if (!strcmp(a[0], "member") && k == 2) {
            if (n >= MAXM || !unhex(a[1], member[n], 33)) return 1;
            n++;
        } else {
            fprintf(stderr, "oracle_508: bad request line: %s", line);
            return 1;
        }
    }
    fclose(in);
    if (!have_host || !have_funding || n < 1 || n_levels < 1 || E == 0) return 1;

    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!secp256k1_ec_pubkey_parse(ctx, &pks[0], host, 33)) return 1;
    for (i = 0; i < n; i++)
        if (!secp256k1_ec_pubkey_parse(ctx, &pks[i + 1], member[i], 33)) return 1;

    /* tree_import.c's order (signing-round.md section 13), with E given to
     * the builder as #508 expects. */
    f = calloc(1, sizeof *f);
    if (!f) return 1;
    factory_init_from_pubkeys(f, ctx, pks, n + 1, 144, 4);
    if (!f->nodes || !f->pubkeys) return 1;
    if (!factory_set_level_arity(f, levels, n_levels)) return refuse("factory_set_level_arity");
    factory_set_static_near_root(f, D);
    factory_set_ps_subfactory_arity(f, 1);
    factory_set_l_stock_csv(f, csv);
    if (!factory_set_placement_mode(f, PLACEMENT_SEQUENTIAL)) return refuse("factory_set_placement_mode");
    f->use_tree_anchor = 1;
    f->use_hashlock_poison = 0;
    f->tree_fee_rate = rate;
    f->build_quiet = 1;
    f->cltv_timeout = E;
    if (capacity) {
        static uint64_t cap[MAXM];
        for (i = 0; i < n; i++) cap[i] = capacity;
        if (!factory_set_member_capacities(f, cap, n)) return refuse("factory_set_member_capacities");
        if (!factory_set_leaf_stock(f, stock)) return refuse("factory_set_leaf_stock");
    }
    if (!factory_set_funding(f, ftxid, fvout, famount, fscript, 34)) return refuse("factory_set_funding");
    /* Builds the tree and, at E > 0, every payout (factory_build_payouts). */
    if (!factory_build_tree(f)) return refuse("factory_build_tree");
    if (!factory_check_tree_fees(f, NULL, 0)) return refuse("factory_check_tree_fees");

    for (i = 0; i < f->n_nodes; i++) {
        const factory_node_t *nd = &f->nodes[i];
        printf("node %zu %d %u ", i, nd->parent_index, (unsigned)nd->parent_vout);
        hex(nd->unsigned_tx.data, nd->unsigned_tx.len);
        printf("\n");
    }
    for (i = 0; i < f->n_payouts; i++) {
        const factory_payout_t *p = &f->payouts[i];
        const tx_output_t *o = &f->nodes[p->node_idx].outputs[p->vout];
        uint32_t m;
        printf("payout %u %u %d ", p->node_idx, p->vout, p->kind);
        for (m = 0; m < p->n_members; m++) printf("%s%u", m ? "," : "", p->members[m]);
        printf(" %llu ", (unsigned long long)o->amount_sats);
        hex(o->script_pubkey, o->script_pubkey_len);
        printf(" ");
        hex(p->unsigned_tx.data, p->unsigned_tx.len);
        printf(" ");
        hex(p->sighash, 32);
        printf("\n");
    }

    /* The distribution transaction as #508's daemons build it (lsp.c and
     * client.c at 6e79b537): the balanced outputs with no client amounts,
     * the tree rate's fee for n members, lock time cltv_timeout. */
    {
        size_t nd = factory_compute_distribution_outputs_balanced(f, douts, FACTORY_MAX_SIGNERS + 1,
                                                                  factory_distribution_fee(f, n), NULL, 0);
        if (nd == 0 || !factory_build_distribution_tx_unsigned(f, douts, nd, f->cltv_timeout))
            return refuse("distribution");
        printf("dist ");
        hex(f->dist_unsigned_tx.data, f->dist_unsigned_tx.len);
        printf(" ");
        hex(f->dist_sighash, 32);
        printf("\n");
    }
    printf("end\n");
    factory_free(f);
    free(f);
    secp256k1_context_destroy(ctx);
    return 0;
}
