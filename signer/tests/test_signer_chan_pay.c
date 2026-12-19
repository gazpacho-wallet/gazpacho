/* The node key (SL2-E2a; signer/chan_pay.c, docs/notes/keys.md 12.1): the
 * member's node key per channel and the host's long-term key, derived on
 * their paths as an independent BIP 32 walk computes them; BOLT 4's shared
 * secret, and a real two-hop onion (core/onion) peeled by both signers;
 * the member's invoice, decoded by the import's bolt11_decode, naming the
 * node key; and every refusal.
 *
 * Built again as test_signer_chan_pay_off27 with rule 27 (INVOICE) off,
 * where it runs that rule's scenario only and shows the node key signing
 * invoices outside its row. */
#include "gazpacho/channel_rules.h"
#include "gazpacho/onion.h"
#include "gazpacho/signer_channel.h"
#include "gazpacho/wallet_keys.h"
#include "check.h"

#include <secp256k1.h>
#include <secp256k1_ecdh.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static uint8_t g_seed[64];

static int seed_fn(void *c, uint8_t out[64])
{
    (void)c;
    memcpy(out, g_seed, 64);
    return 1;
}

static void fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    static uint8_t n;
    (void)c;
    (void)purpose;
    for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(++n);
}

/* the scope record_all records under: the callers' lobby in every per-c call */
static const uint8_t S_B9[32] = {0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9,
                                 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9,
                                 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9};

/* B9-4 (d2-open.md 4.1): every per-c key needs c recorded for a scope the
 * signer holds. A test signer gets a slot of its own and the indexes the
 * cases use; a frozen one gets none (the epoch is refused first). */
static void record_all(gz_signer_t *sg, uint32_t epoch)
{
    static const uint32_t cs[] = {1, 2, 3, 4, 5, 6, 9, 0x7FFFFFFFu};
    gz_sg_slot_t slot;
    uint8_t cp[33], fp[33];
    size_t i;
    memset(&slot, 0, sizeof slot);
    memset(slot.scope, 0xB9, 32);
    slot.epoch = epoch;
    slot.key_index = 40;
    if (gz_sg_slot_add(sg, &slot, cp, fp) != GZ_SG_OK) {
        printf("slot add failed\n");
        exit(2);
    }
    for (i = 0; i < sizeof cs / sizeof cs[0]; i++)
        if (gz_sg_ch_index(sg, &slot, cs[i]) != GZ_SG_OK) {
            printf("index failed\n");
            exit(2);
        }
}

static gz_signer_t *make(gz_sg_role_t role, gzw_network net, uint32_t epoch, int frozen)
{
    gz_sg_config_t c;
    gz_signer_t *sg = malloc(gz_signer_size());
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = role;
    c.network = net;
    c.epoch = epoch;
    c.frozen = frozen;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.random.fill = fill;
    if (!sg || gz_signer_init(sg, gz_signer_size(), &c) != GZ_SG_OK) {
        printf("signer init failed\n");
        exit(2);
    }
    if (!frozen) record_all(sg, epoch);
    return sg;
}

static void drop(gz_signer_t *sg)
{
    gz_signer_wipe(sg);
    free(sg);
}

static void invoice_of(bolt11_invoice_t *inv, const char *net)
{
    memset(inv, 0, sizeof *inv);
    snprintf(inv->network, sizeof inv->network, "%s", net);
    inv->amount_msat = 25000000;
    inv->has_amount = 1;
    inv->timestamp = 1765000000u;
    inv->expiry = 3600;
    memset(inv->payment_hash, 0x11, 32);
    memset(inv->payment_secret, 0x22, 32);
    inv->has_payment_secret = 1;
    inv->min_final_cltv_expiry = 58;
    inv->features = (1u << BOLT11_FEATURE_VAR_ONION) | (1u << BOLT11_FEATURE_PAYMENT_SECRET);
    inv->n_hints = 1;
    inv->hints[0].n_hops = 1;
    memset(inv->hints[0].hops[0].pubkey, 0x02, 1);
    memset(inv->hints[0].hops[0].pubkey + 1, 0x79, 32);
    inv->hints[0].hops[0].short_channel_id = 0x0000010000020003ull;
    inv->hints[0].hops[0].cltv_expiry_delta = 58;
}

#if GZ_CH_RULE_OFF == 0

/* m/254315617'/2'/tail' (signet), walked here without the signer. */
static int walk(const uint32_t *tail, size_t n, uint8_t key[32], uint8_t pub[33])
{
    uint32_t path[8];
    gzw_xprv m, x;
    gzw_reason r = GZW_REASON_OK;
    secp256k1_pubkey p;
    size_t len = 33, i;
    path[0] = 254315617u | GZW_HARDENED;
    path[1] = 2u | GZW_HARDENED;
    for (i = 0; i < n; i++) path[2 + i] = tail[i] | GZW_HARDENED;
    if (gzw_bip32_master(ctx, g_seed, 64, &m, &r) != 1) return 0;
    if (gzw_bip32_derive_priv(ctx, &m, path, 2 + n, &x, &r) != 1) return 0;
    memcpy(key, x.key, 32);
    return secp256k1_ec_pubkey_create(ctx, &p, key) &&
           secp256k1_ec_pubkey_serialize(ctx, pub, &len, &p, SECP256K1_EC_COMPRESSED);
}


/* The onion's ECDH port over a signer (as the program binds it). */
typedef struct {
    gz_signer_t *sg;
    uint32_t c;
} port_t;
static int ecdh_port(void *p, uint32_t ch, const uint8_t point[33], uint8_t ss[32])
{
    port_t *x = p;
    (void)ch;
    return gz_sg_ch_onion_ecdh(x->sg, S_B9, x->c, point, ss) == GZ_SG_OK ? 0 : -1;   /* 0 on success */
}

/* The member's node key is 4'/epoch'/c'/4', the host's its long-term key. */
static void keys(void)
{
    uint8_t key[32], want[33], got[33], other[33];
    uint32_t tail[4] = {4, 7, 3, 4};
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 7, 0);
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 7, 0);
    CHECK(walk(tail, 4, key, want));
    CHECK(gz_sg_ch_node_id(m, S_B9, 3, got) == GZ_SG_OK);
    CHECK(memcmp(got, want, 33) == 0);
    /* another channel, another key; never one of the channel's basepoints */
    CHECK(gz_sg_ch_node_id(m, S_B9, 4, other) == GZ_SG_OK && memcmp(other, got, 33) != 0);
    {
        gz_ch_basepoints_t bp;
        CHECK(gz_sg_ch_basepoints(m, S_B9, 3, &bp) == GZ_SG_OK);
        CHECK(memcmp(bp.delayed, got, 33) && memcmp(bp.htlc, got, 33) && memcmp(bp.anchor, got, 33) &&
              memcmp(bp.revocation, got, 33));
    }
    /* the host: its long-term key, for every channel */
    CHECK(gz_sg_host_pub(h, want) == GZ_SG_OK);
    CHECK(gz_sg_ch_node_id(h, S_B9, 3, got) == GZ_SG_OK && memcmp(got, want, 33) == 0);
    CHECK(gz_sg_ch_node_id(h, S_B9, 9, got) == GZ_SG_OK && memcmp(got, want, 33) == 0);
    drop(m);
    drop(h);
}

/* BOLT 4's shared secret, both ways round. */
static void ecdh(void)
{
    uint8_t e[32], id[33], ss[32], want[32];
    secp256k1_pubkey E, N;
    uint8_t Eb[33];
    size_t len = 33;
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 0);
    memset(e, 0x41, 32);
    CHECK(secp256k1_ec_pubkey_create(ctx, &E, e));
    CHECK(secp256k1_ec_pubkey_serialize(ctx, Eb, &len, &E, SECP256K1_EC_COMPRESSED));
    CHECK(gz_sg_ch_node_id(m, S_B9, 5, id) == GZ_SG_OK);
    CHECK(secp256k1_ec_pubkey_parse(ctx, &N, id, 33));
    CHECK(secp256k1_ecdh(ctx, want, &N, e, NULL, NULL));
    CHECK(gz_sg_ch_onion_ecdh(m, S_B9, 5, Eb, ss) == GZ_SG_OK);
    CHECK(memcmp(ss, want, 32) == 0);
    /* another channel's key gives another secret */
    CHECK(gz_sg_ch_onion_ecdh(m, S_B9, 6, Eb, ss) == GZ_SG_OK && memcmp(ss, want, 32) != 0);
    drop(m);
}

/* A two-hop onion to (the host's long-term key, the member's node key)
 * peels at each signer: the host reads its hop and the next layer, the
 * member reads the final payload with the payment's amount and secret. */
static void onion_two_hops(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 0);
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 1, 0);
    gz_onion_payload_t p1, p2, got;
    gz_onion_hop_t hops[2];
    uint8_t b1[GZ_ONION_PAYLOAD_MAX], b2[GZ_ONION_PAYLOAD_MAX], sk[32], hash[32], onion[GZ_ONION_LEN];
    size_t l1, l2;
    static gz_onion_peeled_t a, b;
    port_t ph = {h, 2}, pm = {m, 2};
    gz_onion_ecdh_t eh = {&ph, ecdh_port}, em = {&pm, ecdh_port};
    memset(&p1, 0, sizeof p1);
    p1.amt_msat = 25000000;
    p1.cltv = 300;
    p1.has_scid = 1;
    p1.scid = 0x0000010000020003ull;
    memset(&p2, 0, sizeof p2);
    p2.amt_msat = 25000000;
    p2.cltv = 240;
    p2.has_payment_data = 1;
    memset(p2.secret, 0x22, 32);
    p2.total_msat = 25000000;
    CHECK(gz_onion_payload_write(&p1, b1, &l1) == GZ_ONION_OK);
    CHECK(gz_onion_payload_write(&p2, b2, &l2) == GZ_ONION_OK);
    CHECK(gz_sg_ch_node_id(h, S_B9, 2, hops[0].pubkey) == GZ_SG_OK);
    CHECK(gz_sg_ch_node_id(m, S_B9, 2, hops[1].pubkey) == GZ_SG_OK);
    hops[0].payload = b1;
    hops[0].len = l1;
    hops[1].payload = b2;
    hops[1].len = l2;
    memset(sk, 0x33, 32);
    memset(hash, 0x11, 32);
    CHECK(gz_onion_build(ctx, sk, hops, 2, hash, 32, onion) == GZ_ONION_OK);
    CHECK(gz_onion_peel(ctx, &eh, 0, onion, hash, 32, &a) == GZ_ONION_OK && !a.final);
    CHECK(gz_onion_payload_read(a.payload, a.len, 0, &got) == GZ_ONION_OK && got.scid == p1.scid);
    CHECK(gz_onion_peel(ctx, &em, 0, a.next, hash, 32, &b) == GZ_ONION_OK && b.final);
    CHECK(gz_onion_payload_read(b.payload, b.len, 1, &got) == GZ_ONION_OK);
    CHECK(got.amt_msat == 25000000 && got.has_payment_data && got.secret[0] == 0x22);
    /* the member cannot read the host's layer, nor the host the member's */
    CHECK(gz_onion_peel(ctx, &em, 0, onion, hash, 32, &b) == GZ_ONION_E_HMAC);
    CHECK(gz_onion_peel(ctx, &eh, 0, a.next, hash, 32, &b) == GZ_ONION_E_HMAC);
    drop(m);
    drop(h);
}

/* The member's invoice: decodes, names its node key, carries its fields. */
static void invoice(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 0);
    gz_signer_t *r = make(GZ_SG_ROLE_MEMBER, GZW_NET_REGTEST, 1, 0);
    bolt11_invoice_t inv;
    static bolt11_invoice_t dec;
    char s[2048];
    uint8_t id[33];
    invoice_of(&inv, "tbs");
    CHECK(gz_sg_ch_node_id(m, S_B9, 2, id) == GZ_SG_OK);
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_OK);
    {
        /* rev270a M-1: c = 2 is recorded for S_B9 only; another lobby's caller gets no invoice */
        uint8_t other[32];
        char o[2048];
        memset(other, 0xC4, 32);
        memset(o, 'x', sizeof o);
        CHECK(gz_sg_ch_invoice(m, other, 2, &inv, o, sizeof o) == GZ_SG_E_INDEX && o[0] == 0);
        CHECK(gz_sg_ch_invoice(m, NULL, 2, &inv, o, sizeof o) == GZ_SG_E_ARG && o[0] == 0);
    }
    CHECK(strncmp(s, "lntbs", 5) == 0);
    CHECK(bolt11_decode(ctx, s, &dec) == 1);
    CHECK(memcmp(dec.payee_pubkey, id, 33) == 0);
    CHECK(strcmp(dec.network, "tbs") == 0 && dec.amount_msat == 25000000 && dec.has_payment_secret);
    CHECK(memcmp(dec.payment_hash, inv.payment_hash, 32) == 0 && memcmp(dec.payment_secret, inv.payment_secret, 32) == 0);
    CHECK(dec.min_final_cltv_expiry == 58 && dec.n_hints == 1 && dec.hints[0].hops[0].short_channel_id == 0x0000010000020003ull);
    /* naming its own key as payee is the same invoice */
    memcpy(inv.payee_pubkey, id, 33);
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_OK);
    /* regtest's code on a regtest wallet */
    invoice_of(&inv, "bcrt");
    CHECK(gz_sg_ch_invoice(r, S_B9, 2, &inv, s, sizeof s) == GZ_SG_OK && strncmp(s, "lnbcrt", 6) == 0);
    drop(m);
    drop(r);
}

static void refusals(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 0);
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 1, 0);
    gz_signer_t *f = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 1);
    bolt11_invoice_t inv;
    char s[2048];
    uint8_t id[33], ss[32], bad[33];
    invoice_of(&inv, "tbs");
    /* another network's code, both testnets' on signet, the unassigned ones */
    snprintf(inv.network, sizeof inv.network, "tb");
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND && s[0] == 0);
    snprintf(inv.network, sizeof inv.network, "bs");
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND);
    snprintf(inv.network, sizeof inv.network, "tb4");
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND);
    /* no secret, no amount */
    invoice_of(&inv, "tbs");
    inv.has_payment_secret = 0;
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND);
    invoice_of(&inv, "tbs");
    inv.has_amount = 0;
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND);
    /* another channel's node key named as payee */
    invoice_of(&inv, "tbs");
    CHECK(gz_sg_ch_node_id(m, S_B9, 3, inv.payee_pubkey) == GZ_SG_OK);
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND);
    /* the host signs no invoice */
    invoice_of(&inv, "tbs");
    CHECK(gz_sg_ch_invoice(h, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_KIND);
    /* frozen, c out of range, a short buffer, a bad point */
    CHECK(gz_sg_ch_invoice(f, S_B9, 2, &inv, s, sizeof s) == GZ_SG_E_EPOCH);
    CHECK(gz_sg_ch_node_id(f, S_B9, 2, id) == GZ_SG_E_EPOCH && id[0] == 0);
    CHECK(gz_sg_ch_node_id(m, S_B9, 0, id) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_node_id(m, S_B9, 0x80000000u, id) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_invoice(m, S_B9, 2, &inv, s, 100) == GZ_SG_E_ARG);
    memset(bad, 0x05, 33);
    memset(ss, 0xee, 32);
    CHECK(gz_sg_ch_onion_ecdh(m, S_B9, 2, bad, ss) == GZ_SG_E_ARG && ss[0] == 0 && ss[31] == 0);
    drop(m);
    drop(h);
    drop(f);
}

#endif

/* Rule 27: a refused invoice is signed only with the rule off. */
static void rule_invoice(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 0);
    bolt11_invoice_t inv;
    static bolt11_invoice_t dec;
    char s[2048];
    gz_sg_err_t e;
    invoice_of(&inv, "bcrt");
    e = gz_sg_ch_invoice(m, S_B9, 2, &inv, s, sizeof s);
#if GZ_CH_RULE_OFF == 27
    /* the loss: the signet wallet's node key signs a regtest invoice, which
     * decodes, under that key, as a payee on another network */
    CHECK(e == GZ_SG_OK);
    CHECK(bolt11_decode(ctx, s, &dec) == 1 && strcmp(dec.network, "bcrt") == 0);
    printf("rule 27 off: the signet wallet's node key signed a regtest invoice\n");
#else
    (void)dec;
    CHECK(e == GZ_SG_E_KIND && s[0] == 0);
#endif
    drop(m);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    for (int i = 0; i < 64; i++) g_seed[i] = (uint8_t)(0x5a ^ i);
#if GZ_CH_RULE_OFF == 0
    keys();
    ecdh();
    onion_two_hops();
    invoice();
    refusals();
#endif
    rule_invoice();
    secp256k1_context_destroy(ctx);
    return check_done();
}
