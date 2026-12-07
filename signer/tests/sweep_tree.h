/* T1's tree for host_sweep's tests (test_signer_sweep.c, test_signer_ctime.c,
 * sweep_regtest.c): core/tree's rules, the members' test keys of terms.md 11,
 * and a host key the caller gives (the signer's own factory key). Test only.
 * Needs tests/tree/tree_test.h and gazpacho/tree_import.h first. */
#ifndef GAZPACHO_SIGNER_SWEEP_TREE_H
#define GAZPACHO_SIGNER_SWEEP_TREE_H

typedef struct {
    gz_tree_params_t p;
    gz_tree_build_in_t in;
    uint8_t members[16][33];
} sweep_tree_in_t;

/* T1's parameters for n members (3 to 16) at the tree fee rate `rate`. */
static inline int sweep_tree_params(uint32_t n, uint64_t rate, gz_tree_params_t *p)
{
    gz_terms_outer_t terms;
    t1_terms(&terms);
    terms.n_shapes = 2;
    terms.target = 16;
    terms.tree_feerate = (uint32_t)rate;
    return n >= 3 && n <= 16 && gz_tree_params(&terms, n, p) == GZ_TREE_P_OK;
}

/* Build T1's tree for n members with `host` as participant 0, end height
 * `end`, on the funding outpoint (txid, vout) (txid NULL: a fixed test
 * value) of exactly R(root). `w` gets the inputs, with the funding script. */
static inline int sweep_tree_build(gz_tree_t *t, const uint8_t host[33], uint32_t n, uint32_t end, const uint8_t *txid,
                                   uint32_t vout, sweep_tree_in_t *w)
{
    gz_tree_crypto_t cr;
    uint8_t internal[32], out_key[32];
    char label[64];
    memset(w, 0, sizeof *w);
    if (!sweep_tree_params(n, 100, &w->p)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, w->members[i]);
    }
    gz_tree_secp_crypto(test_ctx(), &cr);
    if (!cr.agg_tweak(cr.ctx, host, (const uint8_t(*)[33])w->members, n, NULL, internal, out_key)) return 0;
    for (int i = 0; i < 32; i++) w->in.funding_txid[i] = txid ? txid[i] : (uint8_t)(0xa0 + i);
    w->in.funding_vout = vout;
    w->in.funding_amount = w->p.funding_amount;
    w->in.end_height = end;
    w->in.levels = w->p.levels;
    w->in.n_levels = w->p.n_levels;
    w->in.fixed_levels = w->p.D;
    w->in.n_members = n;
    w->in.host_key = host;
    w->in.member_keys = (const uint8_t(*)[33])w->members;
    w->in.tree_feerate = 100;
    w->in.lstock_csv = 144;
    w->in.funding_script[0] = 0x51;
    w->in.funding_script[1] = 0x20;
    memcpy(w->in.funding_script + 2, out_key, 32);
    return gz_tree_build(&w->in, &cr, t) == GZ_TREE_B_OK;
}

#endif
