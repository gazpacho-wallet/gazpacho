/* B9c (B0-8): a channel takes its terms and dates from its factory (core/node/chanterms.h; docs/notes/d2-open.md 8;
 * T6, T7 and T-S of its section 13 at the node). Included by test_node_lobby.c: a host and a member, whole nodes on
 * one design-2 round of real bytes and real signatures (zd_gate_at), each opening the member's channel at its
 * reservation and sending the other the real opening messages. The channel signer is a stand-in that counts what it
 * signs: which terms are signed, and that nothing is before a refusal, is what these tests are about.
 *
 * HH-29 (docs/design-2026-12/THREAT-MODEL-2.md 5.2): ct_hostile_open, ct_hostile_place, ct_ack_depth and
 * ct_restarts; each case states the member's outcome.
 *
 * HH-41 (the opt-in host reserve, terms.md 4.2a): ct_reserve_body, from the person's setting to the amounts. */

static struct { uint32_t signed_other, completed, bound, unbound; uint64_t owed; gz_ch_state_t last; uint32_t kick; } CT_SG[2];   /* by side: 0 host, 1 member */
static int CT_SIDE[2] = {0, 1};
static int CT_BAD_PSIG;   /* the other side's partial signature does not complete commitment 0 (chan_opening.h) */
static const gz_che_t *CT_WATCH;      /* the member's engine: how it marked the payment its commitment first holds */
static int CT_MARK = -1;
static int CT_NOW[2];           /* channels bound now, by side */
static uint64_t CT_BIND_MORE;   /* the signer's leaf holds this much more than the leaf does */
static int CT_SIGN_REFUSES;     /* the stand-in signer signs no commitment of the other side */

static int ct_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                   gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    return fc_keys(NULL, scope, epoch, index, c + 40u * (uint32_t)*(int *)ctx, factory, bp, member_K, payout);
}
static int ct_vnonce(void *ctx, uint64_t n, uint8_t v[66]) { (void)ctx; memset(v, (int)(n + 2), 66); return 0; }
/* The signer port's two calls as they are on both sides of pull request #433, which gives them the fulfilled payments
 * and this macro: the second form can go once it is on main. */
#ifdef GZ_CHE_SIGNER_LIMIT
#define CT_PAID const gz_ch_paid_t *paid, uint32_t n_paid,
#define CT_PAID_UNUSED (void)paid; (void)n_paid;
#else
#define CT_PAID
#define CT_PAID_UNUSED
#endif
/* The member's real signer signs no state that pays another key than its payout script's (signer/chan_sign.c, CH-16);
 * the script, once a test sets it (chan_opening.h). */
static uint8_t CT_K_SPK[34];
static int ct_k_ok(int side, const gz_ch_state_t *st)
{
    uint8_t spk[34];
    return side != 1 || !CT_K_SPK[0] || (gz_ch_bip86_script(w_ctx(), st->member_K, spk) == GZ_CH_OK && !memcmp(spk, CT_K_SPK, 34));
}
static int ct_sign_other(void *ctx, const gz_ch_state_t *st, uint64_t n, CT_PAID const uint8_t v[66], gz_che_signed_t *o)
{
    int s = *(int *)ctx;
    (void)v; CT_PAID_UNUSED
    if (CT_SIGN_REFUSES) return 1;
    if (!ct_k_ok(s, st)) return 1;
    CT_SG[s].signed_other++;
    CT_SG[s].last = *st;
    CT_SG[s].owed += st->member_balance;
    memset(o, 0, sizeof *o);
    memset(o->psig, 0x5a, sizeof o->psig);
    o->psig[0] = (uint8_t)st->n_htlcs;     /* ct_complete: a signature is good for its own commitment only */
    memset(o->txid, (int)(0x60 + s + 2 * (int)n), 32);
    return 0;
}
static int ct_complete(void *ctx, const gz_ch_state_t *st, uint64_t n, CT_PAID const uint8_t psig[GZ_CHE_PSIG_LEN], uint8_t sig[64],
                       uint8_t txid[32])
{
    int s = *(int *)ctx;
    CT_PAID_UNUSED
    if (psig[0] != (uint8_t)st->n_htlcs) return 1;
    if (CT_BAD_PSIG || !ct_k_ok(s, st)) return 1;
    CT_SG[s].completed++;
    if (s == 1 && CT_WATCH && CT_MARK < 0)
        for (uint32_t i = 0; i < CT_WATCH->p.n_upd; i++)
            if (CT_WATCH->p.upd[i].kind == GZ_CHE_ADD) CT_MARK = CT_WATCH->p.upd[i].fail_back;
    memset(sig, 0x5b, 64);
    memset(txid, (int)(0x60 + (1 - s) + 2 * (int)n), 32);
    return 0;
}
static int ct_yes(void *ctx, const uint8_t p[33], const uint8_t s[32]) { (void)ctx; (void)p; (void)s; return 0; }
static int ct_rollback(void *ctx, uint64_t n, const uint8_t t[32]) { (void)ctx; (void)n; (void)t; return 0; }
static int ct_secret(void *ctx, uint64_t n, uint8_t s[32]) { (void)ctx; memset(s, (int)(n + 1), 32); return 0; }
static int ct_penalties(void *ctx, const gz_ch_state_t *st, const uint8_t s[32], gz_ch_penalty_signed_t *o, uint32_t *n)
{
    /* one rung on the revoked to_local, well formed for the penalty file (gz_ch_ladders_ok) */
    (void)ctx; (void)st;
    memset(o, 0, sizeof *o);
    memcpy(o->prev_txid, s, 32);   /* another transaction for each secret (ct_pcs) */
    memset(o->txid, 0x80, 32);
    memcpy(o->txid, s, 4);
    o->in_value = 100000;
    o->fee = 400;
    o->out_value = o->in_value - o->fee;
    o->vsize = 120;
    o->len = 48;
    o->raw[0] = 2;
    o->raw[5] = 1;
    o->raw[6] = 1;
    memset(o->raw + 44, 0xff, 4);
    *n = 1;
    return 0;
}
/* One rung, enough for the engine to release a payment (J-1): what it signs is not this file's subject. */
static int ct_claims(void *ctx, const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t preimage[32],
                     gz_che_rung_t *rung, uint32_t *count)
{
    (void)ctx; (void)st; (void)n; (void)htlc; (void)preimage;
    memset(rung, 0, sizeof *rung);
    rung->len = 1;
    *count = 1;
    return 0;
}
static int ct_pcs(void *ctx, uint8_t s[32], uint8_t p[33])
{
    static uint32_t i;
    (void)ctx;
    memset(s, 0x33, 32);
    gz_put_u32(s, ++i);
    return fc_point(30, i % 200u, p) ? 0 : 1;
}
/* The real leaf's: its txid, and what its output 0 holds (CN-3a). */
static int ct_bind(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *sg, uint8_t funding_txid[32], uint64_t *amount)
{
    gz_tx_info_t in;
    const uint8_t *spk;
    size_t sl;
    if (fc_bind(NULL, b, sg, funding_txid, amount) != 0) return 1;
    if (!gz_tx_parse(b->leaf, b->leaf_len, &in) || !gz_tx_output(b->leaf, b->leaf_len, &in, 0, amount, &spk, &sl)) return 1;
    *amount += CT_BIND_MORE;
    CT_SG[*(int *)ctx].kick += b->kickoff != NULL;   /* binds that named a kickoff (a solo tree's names none) */
    CT_SG[*(int *)ctx].bound++;
    CT_NOW[*(int *)ctx]++;
    sg->ctx = ctx;
    sg->vnonce = ct_vnonce;
    sg->sign_other = ct_sign_other;
    sg->complete = ct_complete;
    sg->check_secret = ct_yes;
    sg->member_secret = ct_secret;
    sg->host_pcs = ct_pcs;
    sg->rollback = ct_rollback;
    sg->penalties = ct_penalties;
    sg->claims = ct_claims;
    return 0;
}
static void ct_unbind(void *ctx, gz_che_signer_t *sg)
{
    if (!sg || !sg->ctx) return;
    CT_SG[*(int *)ctx].unbound++;
    CT_NOW[*(int *)ctx]--;
    memset(sg, 0, sizeof *sg);
}
/* The real signer's rule (signer/hold.c): one tree a lobby, another attempt's only while no channel of it is bound. */
static int CT_HOLD_REFUSE;   /* the signer refuses the round's tree (chan_opening.h) */
static uint8_t CT_HELD[2][32];
static int ct_hold(void *ctx, const gz_chan_hold_t *h)
{
    int s = *(int *)ctx;
    if (CT_HOLD_REFUSE || (CT_NOW[s] > 0 && memcmp(CT_HELD[s], h->signed_round_id, 32) != 0)) return 1;
    memcpy(CT_HELD[s], h->signed_round_id, 32);
    return fc_hold(ctx, h);
}
static const gz_chan_port_t CT_PORTS[2] = {
    {.ctx = &CT_SIDE[0], .keys = ct_keys, .bind = ct_bind, .unbind = ct_unbind, .index = fc_index, .hold = ct_hold,
     .node_id = fc_node_id, .onion_ecdh = fc_ecdh, .invoice = fc_invoice},
    {.ctx = &CT_SIDE[1], .keys = ct_keys, .bind = ct_bind, .unbind = ct_unbind, .index = fc_index, .hold = ct_hold,
     .node_id = fc_node_id, .onion_ecdh = fc_ecdh, .invoice = fc_invoice}};
static const gz_chan_port_t *ct_port(int n) { return &CT_PORTS[n == 0 ? 0 : 1]; }

/* ---- the pure part --------------------------------------------------------------------------------------------- */

static uint16_t CT_D = 144;   /* the D of this world's host-signed terms (term 44) */

static void ct_ok(gz_ct_t *t)   /* E 10,000, a member 2 deep in a factory whose deepest leaf is 3 deep, R 100 */
{
    gz_ct_constants(t);
    CHECK(t->claim_delay == 0);                                /* D is no constant of the build */
    t->claim_delay = 144;
    t->d = 2;
    t->D = 3;
    t->path_seq1 = 1;
    t->end_height = 10000;
    t->rate = 100;
    t->capacity = 100253;
}

static void ct_pure(void)
{
    gz_ct_t t, u;
    uint8_t b[GZ_CT_RECORD], c[GZ_CT_RECORD];
    ct_ok(&t);
    CHECK(gz_ct_finish(&t) && t.factory == 1);
    /* by hand from exit.md 4.4 and payment.md, at A 6, B 3, M 14, M_host 8, PAY_STOP 6, D 144:
     * n = 5; (n + 1) A + (B - 1) + M = 36 + 2 + 14; L8a (n + 1) A + 2 + 8 + 6; H18 at D = 3, (3 + 5) 6 + 2 + 8 + 144;
     * force_by = 10000 - 2 - 30 - 8; stop = force_by - 6; the member's bound = 10000 - 2 - 30 - 14 - 6 */
    CHECK(t.n == 5 && t.payout_reserve == 253);
    CHECK(t.min_expiry_delta == 52 && t.accept_delta == 52);   /* kills b9c-delta-max-depth */
    CHECK(t.fwd_delta == 202);                                 /* kills b9c-fwd-own-depth */
    CHECK(t.force_by == 9960 && t.stop_credit == 9954);        /* kills b9c-force-steps */
    CHECK(t.stop_bound == 9948);                               /* kills b9c-stop-bound-m-host */
    CHECK(gz_ct_stop(&t, 1) == 9948 && gz_ct_stop(&t, 0) == 9954);   /* kills b9c-clamp-removed */
    u = t;
    u.stop_credit = 9000;   /* an earlier date only stops payments sooner */
    CHECK(gz_ct_stop(&u, 1) == 9000);
    /* saved and read back: the same terms, the dates worked out again */
    gz_ct_encode(&t, b);
    CHECK(gz_ct_decode(b, sizeof b, &u) && gz_ct_same_factory(&t, &u));
    gz_ct_encode(&u, c);
    CHECK(!memcmp(b, c, sizeof b) && u.force_by == t.force_by && u.stop_bound == t.stop_bound &&
          u.min_expiry_delta == t.min_expiry_delta && u.fwd_delta == t.fwd_delta && u.payout_reserve == t.payout_reserve);
    CHECK(!gz_ct_decode(b, sizeof b - 1, &u));
    u = t;
    u.d = 1;
    CHECK(!gz_ct_same_factory(&t, &u));                        /* kills b9c-same-d */
    u = t;
    u.D = 4;
    CHECK(!gz_ct_same_factory(&t, &u));                        /* kills b9c-same-deepest */
    u = t;
    u.claim_delay = 145;
    CHECK(!gz_ct_same_factory(&t, &u));                        /* kills cdelay-same-factory */
    {   /* the latest expiry the largest D leaves a payer: H18 at the deepest leaf, far under CLTV_MAX */
        u = t;
        u.D = GZ_NODE_EXIT_MAX_DEPTH;
        u.claim_delay = 1008;
        CHECK(gz_ct_finish(&u) && u.fwd_delta == (GZ_NODE_EXIT_MAX_DEPTH + 5u) * 6u + 2u + 8u + 1008u);
        CHECK(u.fwd_delta + (GZ_NODE_EXIT_MAX_DEPTH + 4u) * 6u + 2u + 14u < GZ_PAY_CLTV_MAX);
        /* and D moves no date of the factory's: the stop dates are the same at every D */
        CHECK(u.force_by == t.force_by && u.stop_credit == t.stop_credit && u.stop_bound == t.stop_bound);
    }
    {   /* D by the terms and by what is saved (chanterms.h) */
        static gz_terms_outer_t o;
        memcpy(o.chain, gz_terms_signet(), 32);
        o.tree_design = 2;
        o.lifetime_blocks = 144;
        o.winddown_blocks = 36;
        for (uint32_t d = 0; d <= 65535; d++) {
            const uint32_t opened = d >= 144 && d <= 180 ? d : 0, kept = d ? d : 144;
            o.claim_delay = (uint16_t)d;
            if (gz_ct_claim_delay(&o, 0) == opened && gz_ct_claim_delay(&o, 144) == kept) continue;
            CHECK(gz_ct_claim_delay(&o, 0) == opened);         /* kills cdelay-open-unjudged, cdelay-open-old */
            CHECK(gz_ct_claim_delay(&o, 144) == kept);         /* kills cdelay-saved-judged, cdelay-old-value */
            break;
        }
    }
    /* any byte changed: not read, or read as other terms, never as these */
    for (size_t i = 0; i < sizeof b; i++) {
        memcpy(c, b, sizeof b);
        c[i] ^= 1;
        if (!gz_ct_decode(c, sizeof c, &u)) continue;
        gz_ct_encode(&u, c);
        CHECK(memcmp(b, c, sizeof b) != 0);
    }
    /* what gives no terms at all */
#define BAD(stmt) do { ct_ok(&t); stmt; CHECK(!gz_ct_finish(&t) && !t.factory); } while (0)
    BAD(t.d = 0);
    BAD(t.D = 1);                                   /* a member deeper than the deepest leaf; kills b9c-depth-unchecked */
    BAD(t.D = GZ_NODE_EXIT_MAX_DEPTH + 1u);
    BAD(t.path_seq1 = 0);                           /* kills b9c-seq1-unchecked */
    BAD(t.end_height = 0);
    BAD(t.end_height = 500000000u);
    BAD(t.end_height = 47);                         /* a date would wrap */
    BAD(t.W = 143);                                 /* kills b9c-delays-unchecked */
    BAD(t.W_host = 143);
    BAD(t.claim_delay = 0);
    BAD(t.claim_delay = 35);
    BAD(t.A = 0);
    BAD(t.B = 0);
    BAD(t.M_host = 0);
    BAD(t.M = 7);
    BAD(t.rate = 0);
    BAD(t.capacity = 253 + 330);
#undef BAD
}

/* ---- the two nodes --------------------------------------------------------------------------------------------- */

static gz_link_t CT_LINK[2];   /* as node 0 and as node 1 name it */
static uint8_t CT_ID[32];      /* the member's leaf's txid */
static uint32_t CT_C[2];

static int ct_reserve(int n, const ct_world_t *w, uint8_t d, uint32_t *c_out)
{
    slot_t *s = &N[n].n->slots[gz_route_slot_by_scope(N[n].n, w->scope)];
    uint8_t ki[4], pos[2], ep[4];
    h_arg_t a[6];
    size_t na = 0;
    int st;
    gz_put_u32(ki, s->key_index);
    gz_put_u32(ep, s->key_epoch);
    gz_put_u16(pos, (uint16_t)w->seat);
    a[na++] = (h_arg_t){12, w->scope, 32};
    a[na++] = (h_arg_t){14, ki, 4};
    a[na++] = (h_arg_t){16, CT_ID, 32};
    a[na++] = (h_arg_t){18, w->r->id, 32};
    a[na++] = (h_arg_t){20, ep, 4};
    if (n == 0) a[na++] = (h_arg_t){22, pos, 2};
    else a[na++] = (h_arg_t){24, &d, 1};
    st = w_cmd(n, 0x7e96, a, na);
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (N[n].n->chp->idx[i].used && !memcmp(N[n].n->chp->idx[i].channel_id, CT_ID, 32)) *c_out = N[n].n->chp->idx[i].c;
    return st;
}

static int ct_open(int n, const ct_world_t *w, const gz_outpoint_t *fund)
{
    uint8_t ki[4], ci[4], bps[5 * 33], op[36], of[33], K[33], pay[34], xx[33], xp[34];
    slot_t *s = &N[n].n->slots[gz_route_slot_by_scope(N[n].n, w->scope)];
    gz_ch_basepoints_t bp;
    h_arg_t a[10];
    size_t na = 0;
    int other = 1 - n;
    CHECK(ct_keys(&CT_SIDE[other], w->scope, 0, 0, CT_C[other], of, &bp, xx, xp) == 0);
    CHECK(ct_keys(&CT_SIDE[1], w->scope, 0, 0, CT_C[1], xx, &bp, K, pay) == 0);
    CHECK(ct_keys(&CT_SIDE[other], w->scope, 0, 0, CT_C[other], of, &bp, xx, xp) == 0);
    gz_put_u32(ki, s->key_index);
    gz_put_u32(ci, CT_C[n]);
    memcpy(bps, bp.revocation, 33);
    memcpy(bps + 33, bp.payment, 33);
    memcpy(bps + 66, bp.delayed, 33);
    memcpy(bps + 99, bp.htlc, 33);
    memcpy(bps + 132, bp.anchor, 33);
    memcpy(op, fund->txid, 32);
    gz_put_u32(op + 32, fund->vout);
    a[na++] = (h_arg_t){12, CT_LINK[n].remote.key, 33};
    a[na++] = (h_arg_t){14, w->scope, 32};
    a[na++] = (h_arg_t){16, ki, 4};
    a[na++] = (h_arg_t){18, ci, 4};
    a[na++] = (h_arg_t){20, of, 33};
    a[na++] = (h_arg_t){22, bps, sizeof bps};
    if (n == 0) {
        a[na++] = (h_arg_t){24, K, 33};
        a[na++] = (h_arg_t){26, pay, 34};
    }
    a[na++] = (h_arg_t){32, w->r->id, 32};
    a[na++] = (h_arg_t){34, op, 36};
    return w_cmd(n, 0x7e91, a, na);
}

static chp_chan_t *ct_chan(int n)
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (N[n].n->chp->ch[i].used && !memcmp(N[n].n->chp->ch[i].channel_id, CT_ID, 32)) return &N[n].n->chp->ch[i];
    return NULL;
}

/* The last message of `kind` node n sent since `from`, its records copied into b; its length, 0 none. */
static size_t ct_sent(int n, size_t from, uint16_t kind, uint8_t *b, size_t cap)
{
    size_t len = 0;
    for (size_t i = from; i < NSENT; i++)
        if (SENT[i].node == n && SENT[i].kind == kind && SENT[i].len <= cap) memcpy(b, SENT[i].rec, len = SENT[i].len);
    return len;
}

static uint64_t ct_u64(const uint8_t *b, size_t len, uint64_t field)
{
    gz_bytes_t v = {NULL, 0};
    const int have = gz_rec_find((gz_bytes_t){b, len}, field, &v) == 1 && v.len == 8;
    CHECK(have);
    return have ? gz_get_u64(v.data) : UINT64_MAX;
}

static void ct_add(uint8_t *b, size_t len, uint64_t field, int64_t by)   /* to a big-endian field of any width */
{
    gz_bytes_t v = {NULL, 0};
    uint64_t x = 0;
    int f = gz_rec_find((gz_bytes_t){b, len}, field, &v);
    CHECK(f == 1 && v.len <= 8);
    if (f != 1) return;
    for (size_t i = 0; i < v.len; i++) x = x << 8 | v.data[i];
    x += (uint64_t)by;
    for (size_t i = v.len; i-- > 0; x >>= 8) b[(size_t)(v.data - b) + i] = (uint8_t)x;
}

static void ct_expect(const ct_world_t *w, gz_ct_t *e, uint8_t *d_out)
{
    /* from the round's own values and exit.md's numbers, not through the code under test */
    const uint32_t E = w->r->def.end_height, d = w->prm->depth[w->seat - 1];
    memset(e, 0, sizeof *e);
    e->n = d + 3u;
    e->min_expiry_delta = (d + 4u) * 6u + 2u + 14u;
    e->accept_delta = (d + 4u) * 6u + 2u + 8u + 6u;
    e->fwd_delta = (w->prm->D + 5u) * 6u + 2u + 8u + CT_D;
    e->force_by = E - 2u - (d + 3u) * 6u - 8u;
    e->stop_credit = e->force_by - 6u;
    e->stop_bound = E - 2u - (d + 3u) * 6u - 14u - 6u;
    e->capacity = ZD_T.node[w->leaf].out_amount[0];
    *d_out = (uint8_t)d;
}

/* The hostile openings (HH-29a to d): each side is given the other's own opening message with one term changed, from
 * the state just before it. The member refuses each, fails the opening, answers nothing and signs nothing. */
static void ct_hostile_open(int n, uint16_t kind, const uint8_t *msg, size_t len, const uint8_t *scope)
{
    static const struct { uint64_t field; int64_t by; const char *why; int host_too; } bad[] = {
        {36, -1, "why=host_force_by", 0}, {36, 1, "why=host_force_by", 0},         /* a date one block off, either way; kills b9c-open-force-by */
        {38, -1, "why=host_stop_credit", 0}, {38, 1, "why=host_stop_credit", 0},   /* kills b9c-open-stop */
        {20, -1, NULL, 1}, {20, 1, NULL, 1},                                       /* W_host, or the member's W */
        {22, -1, "why=commit_feerate", 0}, {22, 1, "why=commit_feerate", 0},
        {24, -3, "why=max_accepted_htlcs", 1}, {24, -1, "why=max_accepted_htlcs", 1},   /* kills b9c-open-max-htlcs */
        {24, 1, "why=max_accepted_htlcs", 1},
        {26, -1000, "why=in_flight", 1}, {26, 1000, "why=in_flight", 1},           /* the balance bound; kills b9c-open-in-flight */
        {32, -1, "why=fwd_delta", 0}, {32, 1, "why=fwd_delta", 0},                 /* a claim delay shorter or longer; kills b9c-open-fwd */
        {34, 1, "why=reserve", 0},                                                 /* the host's own reserve: none (HH-41) */
    };
    static chp_t was;
    static gz_chw_file_t file;
    gz_node_t *c = N[n].n;
    chp_chan_t *k = ct_chan(n);
    uint8_t b[1024];
    uint32_t signs = CT_SG[n].signed_other;
    was = *c->chp;
    file = *k->file;
    for (size_t i = 0; i < sizeof bad / sizeof bad[0] + 2; i++) {
        size_t m0 = h_mark(&N[n]), s0 = NSENT;
        const char *why = "why=late";
        uint32_t tip = c->tip;
        if (i < sizeof bad / sizeof bad[0]) {
            if (n == 0 && !bad[i].host_too) continue;
            memcpy(b, msg, len);
            ct_add(b, len, bad[i].field, bad[i].by);
            why = bad[i].why ? bad[i].why : n == 0 ? "why=W" : "why=W_host";
        } else {
            /* the right terms, too late: at the stop date, or with no tip known; kills b9c-open-late */
            memcpy(b, msg, len);
            c->tip = i == sizeof bad / sizeof bad[0] ? gz_ct_stop(&k->ct, n) : 0;
        }
        w_msg(n, &CT_LINK[n], kind, scope, b, len);
        c->tip = tip;
        CHECK(h_said(&N[n], m0, "chan-open-refused") && h_said(&N[n], m0, why));
        if (!h_said(&N[n], m0, why)) printf("  ct_hostile_open: node %d case %zu (%s) not refused\n", n, i, why);
        CHECK(k->e.p.failed && CT_SG[n].signed_other == signs && k->e.p.own_n == GZ_CHE_NONE && k->e.p.other_n == GZ_CHE_NONE);
        for (size_t s = s0; s < NSENT; s++) CHECK(SENT[s].node != n || SENT[s].kind < 1024 || SENT[s].kind > 1052);
        *c->chp = was;
        *k->file = file;
    }
}

/* HH-29e, f: an opening over another factory's terms or place. The member's own factory is the one it signed; every
 * other is refused before the channel exists: nothing bound, sent, signed or saved. */
static void ct_refused_open(int n, const ct_world_t *w, const gz_outpoint_t *f, const char *why)
{
    size_t m0 = h_mark(&N[n]), b0 = N[n].n_batches;
    uint32_t bound = CT_SG[n].bound;
    CHECK(ct_open(n, w, f) == 409);
    CHECK(h_said(&N[n], m0, "chan-terms-refused") && h_said(&N[n], m0, why));
    if (!h_said(&N[n], m0, why)) printf("  ct_refused_open: node %d not refused with %s\n", n, why);
    CHECK(!ct_chan(n) && CT_SG[n].bound == bound && N[n].n_batches == b0);
}

static void ct_hostile_place(int n, const ct_world_t *w, const gz_outpoint_t *f)
{
    gz_node_t *c = N[n].n;
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    gz_outpoint_t g = *f;
    chp_idx_t *x = NULL;
    uint32_t tip = c->tip;
    uint8_t state = r->state;
    static gz_sign_round_t named;
    ct_world_t cw = *w;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (c->chp->idx[i].used && !memcmp(c->chp->idx[i].channel_id, CT_ID, 32)) x = &c->chp->idx[i];
    CHECK(x != NULL);
    if (!x) return;
    named = *w->r;   /* the round the command names, whatever becomes of the one held */
    cw.r = &named;
    w = &cw;
    g.txid[0] ^= 1;
    ct_refused_open(n, w, &g, "why=funding");          /* another factory's funding output; kills b9c-open-funding */
    g = *f;
    g.vout ^= 1;
    ct_refused_open(n, w, &g, "why=funding");
    {   /* HH-38: signed terms without a D this member may open under: no channel, on either side */
        static const uint16_t no[] = {0, 1, 36, 143, 181, 1008, 65535};
        slot_t *s = &c->slots[gz_route_slot_by_scope(c, w->scope)];
        gz_terms_outer_t *o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
        CHECK(o->claim_delay == CT_D);
        for (size_t i = 0; i < sizeof no / sizeof no[0]; i++) {
            o->claim_delay = no[i];
            ct_refused_open(n, w, f, "why=claim_delay");      /* kills cdelay-constant */
        }
        o->claim_delay = CT_D;
    }
    /* the place in the tree: another member's (the host's reservation), or another depth (the member's own) */
    if (n == 0) {
        uint16_t was = x->pos;
        x->pos = (uint16_t)(was % 3u + 1u);
        ct_refused_open(n, w, f, "why=leaf");           /* the leaf is not that member's; kills b9c-own-leaf */
        x->pos = was;
    } else {
        x->d ^= 1;
        ct_refused_open(n, w, f, "why=depth");          /* kills b9c-saved-depth */
        x->d ^= 1;
    }
    r->state = GZ_SIGN_ROUND_ABORTED;
    ct_refused_open(n, w, f, "why=round");             /* kills b9c-aborted-round */
    r->state = state;
    /* the round held is another attempt of the lobby, or another lobby's */
    r->id[0] ^= 1;
    ct_refused_open(n, w, f, "why=round");             /* kills b9c-round-id */
    r->id[0] ^= 1;
    r->def.outer_digest[0] ^= 1;
    ct_refused_open(n, w, f, "why=round");             /* kills b9c-round-scope */
    r->def.outer_digest[0] ^= 1;
    r->state = GZ_SIGN_ROUND_DEAD;                     /* the round given up: no factory */
    ct_refused_open(n, w, f, "why=round");             /* kills b9c-dead-round */
    r->state = state;
    c->tip = 0;                                        /* no tip known, and the stop date itself; kills b9c-late-no-tip */
    ct_refused_open(n, w, f, "why=late");
    {
        gz_ct_t e;
        uint8_t d;
        ct_expect(w, &e, &d);
        c->tip = n == 0 ? e.stop_credit : e.stop_bound;
        ct_refused_open(n, w, f, "why=late");          /* kills b9c-late-off-by-one, b9c-open-cmd-late */
    }
    c->tip = tip;
    {                                                  /* the signer's leaf holds another amount than the factory's */
        size_t b0 = N[n].n_batches, s0 = NSENT;
        CT_BIND_MORE = 1;
        CHECK(ct_open(n, w, f) != 200 && !ct_chan(n) && N[n].n_batches == b0 && NSENT == s0);   /* kills b9c-leaf-amount */
        CT_BIND_MORE = 0;
    }
    if (n == 1) {                                      /* the rate the factory sets, above the member's own ceiling */
        gz_lobby_conditions_t *cd = &c->slots[gz_route_slot_by_scope(c, w->scope)].cond, was = *cd;
        cd->max_channel_feerate = 99;
        ct_refused_open(n, w, f, "why=rate");          /* kills b9c-open-rate */
        *cd = was;
    }
}

/* T6's last case, HH-29g: the ack judges the depth saved with the reservation; another, or none, is no ack. */
static void ct_ack_depth(const ct_world_t *w, uint32_t reserved)
{
    gz_node_t *c = N[1].n;
    uint32_t tip = 0;
    uint8_t depth = 0;
    chp_idx_t *x = NULL;
    int yes = c->sign->cfg.may_ack(c->sign->cfg.hook_ctx, w->r, &tip, &depth);
    CHECK((yes == 1) == (reserved != 0));
    if (!reserved) return;
    CHECK(depth == w->prm->depth[w->seat - 1]);
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (c->chp->idx[i].used && !memcmp(c->chp->idx[i].channel_id, CT_ID, 32)) x = &c->chp->idx[i];
    CHECK(x != NULL);
    if (!x) return;
    x->d++;
    CHECK(c->sign->cfg.may_ack(c->sign->cfg.hook_ctx, w->r, &tip, &depth) == 0);   /* kills b9c-ack-depth, b9c-ack-depth-any */
    CHECK(depth == GZ_SIGN_DEPTH_UNKNOWN);
    x->d--;
    x->round_id[0] ^= 1;   /* the right depth, reserved for another attempt of the same lobby */
    CHECK(c->sign->cfg.may_ack(c->sign->cfg.hook_ctx, w->r, &tip, &depth) == 0);   /* kills b9c-ack-round */
    x->round_id[0] ^= 1;
    x->scope[0] ^= 1;
    CHECK(c->sign->cfg.may_ack(c->sign->cfg.hook_ctx, w->r, &tip, &depth) == 0);   /* kills b9c-ack-scope */
    x->scope[0] ^= 1;
    CHECK(c->sign->cfg.may_ack(c->sign->cfg.hook_ctx, w->r, &tip, &depth) == 1);
}

/* What the member takes at each date (T6, T7): its engine as B9d will run it, the stop date the factory's own. */
static void ct_dates(const gz_ct_t *e)
{
    static gz_che_t x;
    static gz_che_out_t out;
    const chp_chan_t *k = ct_chan(1);
    static const struct { int32_t tip_from_stop, cltv_from_floor; int taken; } at[] = {
        {-1, 0, 1},      /* the block before the stop date, the final expiry at the floor */
        {-1, -1, 0},     /* one block short: failed back (T6) */
        {0, 0, 0},       /* the stop date: failed back, whatever its expiry (T7) */
        {0, 1000, 0},
        {5, 0, 0},       /* the host's own, later stop date: the member's bound already holds */
        {-500, 0, 1},
    };
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) {
        gz_che_msg_t m;
        gz_che_env_t env = k->e.env;
        x = k->e;
        x.cfg.host_stop_credit = gz_ct_stop(&k->ct, 1);
        x.cfg.gate_passed = 1;
        env.tip = (uint32_t)((int32_t)e->stop_bound + at[i].tip_from_stop);
        env.hold = 0;
        gz_che_set_env(&x, &env);
        memset(&m, 0, sizeof m);
        m.type = GZ_CHE_MSG_ADD;
        m.amount = 1000;
        m.cltv = (uint32_t)((int32_t)(env.tip + e->accept_delta) + at[i].cltv_from_floor);
        memset(m.hash, 0x77, 32);
        CHECK(gz_che_recv(&x, &m, &out) == GZ_CHE_OK && x.p.n_upd == 1 && !x.p.failed);
        CHECK(x.p.upd[0].fail_back == !at[i].taken);
        if (x.p.upd[0].fail_back != !at[i].taken) printf("  ct_dates: case %zu\n", i);
        CHECK(gz_che_member_balance(&x) == 0);
        /* and as this build runs it (T-S; S-C, MT-58): nothing is kept at any date */
        x = k->e;
        gz_che_set_env(&x, &env);
        x.cfg.gate_passed = 1;
        CHECK(gz_che_recv(&x, &m, &out) == GZ_CHE_OK && x.p.n_upd == 1 && x.p.upd[0].fail_back == 1);
    }
}

/* A payment in flight when the stop date comes (d2-open.md 8; L8 asked again at the release), engines alone: committed
 * on both sides a block before the member's stop date. Its secret not released by then: failed back, however far its
 * expiry. Released before it: the release stands and is only sent again. */
static void ct_pass(gz_che_t *from, gz_che_t *to, const gz_che_out_t *o, int depth)
{
    static gz_che_out_t outs[6];
    CHECK(depth < 6);
    for (uint32_t i = 0; i < o->n && depth < 6; i++) {
        if (o->act[i].kind != GZ_CHE_ACT_SEND) continue;
        CHECK(gz_che_recv(to, &o->act[i].msg, &outs[depth]) == GZ_CHE_OK);
        ct_pass(to, from, &outs[depth], depth + 1);
    }
}

static int ct_gate(void *ctx, uint64_t held, uint64_t to) { (void)ctx; (void)held; (void)to; return 1; }

static void ct_in_flight(const gz_ct_t *e)
{
    static gz_che_t h, m;
    static gz_che_out_t out;
    static gz_che_ladder_t lad;
    static gz_ch_commit_t held;
    uint8_t pre[32], hash[32];
    memset(pre, 0x44, 32);
    gz_ch_sha256(pre, 32, hash);
    for (int late = 0; late <= 1; late++) {
        gz_che_env_t env = ct_chan(1)->e.env;
        h = ct_chan(0)->e;
        m = ct_chan(1)->e;
        m.cfg.host_stop_credit = gz_ct_stop(&ct_chan(1)->ct, 1);
        h.cfg.gate_passed = m.cfg.gate_passed = 1;
        h.cfg.gate = m.cfg.gate = ct_gate;
        env.hold = 0;
        env.fee_high = 0;
        env.pkg_ok = 1;
        env.tip = e->stop_bound - 1;
        gz_che_set_env(&h, &env);
        gz_che_set_env(&m, &env);
        CHECK(gz_che_add(&h, 500, hash, env.tip + 1000, &out) == GZ_CHE_OK);
        ct_pass(&h, &m, &out, 0);
        CHECK(gz_che_commit(&h, &out) == GZ_CHE_OK);
        ct_pass(&h, &m, &out, 0);
        if (gz_che_commit(&m, &out) == GZ_CHE_OK) ct_pass(&m, &h, &out, 0);
        CHECK(m.p.n_upd == 1 && !m.p.upd[0].fail_back && !gz_che_must_fail_back(&m, m.p.upd[0].id));
        /* the stand-in signer's ids are not the transactions'; the release looks for the payment on the real one */
        CHECK(gz_ch_build_commitment(m.cfg.ctx, &m.p.other_state, GZ_CH_SIDE_HOST, &held) == GZ_CH_OK);
        memcpy(m.p.other_txid, held.txid, 32);
        out.j1 = &lad;
        if (!late) CHECK(gz_che_fulfill(&m, m.p.upd[0].id, pre, &out) == GZ_CHE_OK && m.p.upd[0].released);
        env.tip = e->stop_bound;
        gz_che_set_env(&m, &env);
        if (late) {
            CHECK(gz_che_fulfill(&m, m.p.upd[0].id, pre, &out) == GZ_CHE_E_REFUSED && m.p.upd[0].fail_back &&
                  !m.p.upd[0].released && gz_che_must_fail_back(&m, m.p.upd[0].id));
            CHECK(gz_che_fail(&m, m.p.upd[0].id, &out) == GZ_CHE_OK);
        } else {
            CHECK(!m.p.upd[0].fail_back && !gz_che_must_fail_back(&m, m.p.upd[0].id));
            CHECK(gz_che_fail(&m, m.p.upd[0].id, &out) != GZ_CHE_OK);
        }
    }
}

/* T-S (d2-open.md 13), over the messages: the gate answers DESIGN2 and a host that skips its own gate offers payments.
 * The channel's watch has answered, so no hold fails them back: what the member's engine marks at the arrival is the
 * dates' doing alone. As this build runs it (S-C) none is kept, long before every date. With S-C lifted here by hand,
 * the factory's own dates decide: one in time is not marked, one a block short or at the stop date is. All of them end
 * failed back (S-B), and no commitment either side signs ever owes the member anything. */
static void ct_offer(const ct_world_t *w, const gz_ct_t *e)
{
    const uint32_t floor = 1000 + e->accept_delta;
    const struct { int lifted; uint32_t tip, cltv; int marked; } at[] = {
        {0, 1000, 1200, 1},                       /* S-C; kills b9c-offer-stop */
        {1, 1000, floor, 0},
        {1, 1000, floor - 1, 1},                  /* a block short */
        {1, e->stop_bound, e->stop_bound + 200, 1},   /* the member's own stop date; the host's is later */
    };
    uint8_t amt[8], hash[32], cltv[4], yes = 1;
    gz_outpoint_t fo;
    gz_tree_profile_t p;
    memcpy(fo.txid, w->r->def.funding_txid, 32);
    fo.vout = w->r->def.funding_vout;
    CHECK(gz_c_zb_credit(N[1].n, w->scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    for (size_t c = 0; c < sizeof at / sizeof at[0]; c++) {
        chp_chan_t *k = ct_chan(1);
        uint32_t s0 = CT_SG[0].signed_other, stop = k->e.cfg.host_stop_credit;
        uint8_t passed = k->e.cfg.gate_passed;
        int (*gate)(void *, uint64_t, uint64_t) = k->e.cfg.gate;
        size_t sent = NSENT;
        int back = 0;
        CHECK(stop == 1);   /* the stand-in stop, unknown (channel_standin.h) */
        k->lv_sync = 1;
        k->e.cfg.gate_passed = 1;
        k->e.cfg.gate = ct_gate;
        if (at[c].lifted) k->e.cfg.host_stop_credit = gz_ct_stop(&k->ct, 1);
        N[1].n->tip = at[c].tip;
        gz_put_u64(amt, 200);
        memset(hash, 0x78 + (int)c, 32);
        gz_put_u32(cltv, at[c].cltv);
        h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
        CT_WATCH = &k->e;
        CT_MARK = -1;
        CHECK(w_cmd(0, 0x7e94, a, 5) == 200);
        for (int i = 0; i < 24; i++) w_turn();
        CT_WATCH = NULL;
        CHECK(CT_MARK == at[c].marked);
        if (CT_MARK != at[c].marked) printf("  ct_offer: case %zu, %d\n", c, CT_MARK);
        for (size_t i = sent; i < NSENT; i++) back += SENT[i].node == 1 && SENT[i].kind == 1038;
        CHECK(back == 1);
        CHECK(CT_SG[0].signed_other > s0 && CT_SG[0].owed == 0 && CT_SG[1].owed == 0);
        CHECK(gz_che_member_balance(&ct_chan(0)->e) == 0 && gz_che_member_balance(&k->e) == 0);
        k->e.cfg.host_stop_credit = stop;
        k->e.cfg.gate_passed = passed;
        k->e.cfg.gate = gate;
        N[1].n->tip = 1000;
    }
}

/* ---- saved and restored ---------------------------------------------------------------------------------------- */

/* Node 6 as node n on the first `upto` batches of its journal; *chan its channel, or NULL when none was saved. */
static void *CT_XMEM;   /* the restarted node's exit memory; NULL: none, as chan_opening.h's other cases */
static void *CT_RMEM;   /* and a restarted host's recovery memory (hostrec_solo.h), beside it; NULL: none */
static int CT_RESTORED;   /* 1: the storage says it was just restored from a backup (the program's word at the start) */
static const void *CT_XSOLO;    /* what it gives a solo tree's walk (gz_node_exit_solo_t); NULL: nothing */
static void (*CT_JOURNAL)(h_t *h);   /* the copied journal before it is started, for a test that changes it; NULL: as it is */
static int VT_PAY_LIVE;              /* 1: the started node's test gate passes (node.h test_pay_live) */
static gz_status_t ct_replay(int n, size_t upto, chp_chan_t **chan)
{
    gz_status_t st;
    FC_ON[SCRATCH] = 3;
    CT_SIDE[1] = n;
    w_node_engine(SCRATCH, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    N[SCRATCH].n->cfg.chan = ct_port(n);
    N[SCRATCH].n->cfg.tree_crypto = N[n].n->cfg.tree_crypto;
    FC_ON[SCRATCH] = 0;
    CT_SIDE[1] = 1;
    for (size_t b = 0; b < upto; b++) {
        const h_batch_t *s = &N[n].batches[b];
        h_batch_t *d = &N[SCRATCH].batches[N[SCRATCH].n_batches++];
        *d = *s;
        d->injected = 1;
        d->recs = calloc(s->n ? s->n : 1, sizeof *d->recs);
        for (size_t k = 0; k < s->n; k++) {
            uint8_t *c = malloc(s->recs[k].bytes.len + 64);
            if (s->recs[k].bytes.len) memcpy(c, s->recs[k].bytes.data, s->recs[k].bytes.len);
            d->recs[k].type = s->recs[k].type;
            d->recs[k].bytes.data = c;
            d->recs[k].bytes.len = s->recs[k].bytes.len;
        }
    }
    if (CT_JOURNAL) CT_JOURNAL(&N[SCRATCH]);
    if (VT_PAY_LIVE) N[SCRATCH].cfg.test_pay_live = 1;
    LG_AT[SCRATCH] = 0;
    if (CT_XMEM) {
        memset(CT_XMEM, 0, gz_node_exit_size());
        N[SCRATCH].cfg.exit_mem = CT_XMEM;
        N[SCRATCH].cfg.exit_mem_size = gz_node_exit_size();
        N[SCRATCH].cfg.exit_solo = CT_XSOLO;
    }
    if (CT_RMEM) {
        memset(CT_RMEM, 0, gz_node_rec_size());
        N[SCRATCH].cfg.rec_mem = CT_RMEM;
        N[SCRATCH].cfg.rec_mem_size = gz_node_rec_size();
        N[SCRATCH].cfg.tree_crypto = N[n].n->cfg.tree_crypto;
    }
    N[SCRATCH].incarnation = N[n].incarnation + 1;
    N[SCRATCH].restored = CT_RESTORED;
    h_new_node(&N[SCRATCH]);
    N[SCRATCH].n->cfg.tree_crypto = N[n].n->cfg.tree_crypto;
    if (CT_XMEM) N[SCRATCH].n->xs_att_cap = GZ_NODE_MAX_CHANNELS;   /* full with four, as the running node's in op_saves */
    memset(VW[SCRATCH], 0, sizeof VW[SCRATCH]);   /* another node each time */
    N[SCRATCH].n->api.have_cond = 1;   /* the person's saved update_fee ceiling (C463), as ix_start */
    N[SCRATCH].n->api.cond.max_channel_feerate = 5000;
    st = w_start(SCRATCH);
    *chan = NULL;
    for (int i = 0; st == GZ_OK && i < GZ_NODE_MAX_CHANNELS; i++)
        if (N[SCRATCH].n->chp->ch[i].used) *chan = &N[SCRATCH].n->chp->ch[i];
    return st;
}

static void ct_replay_end(void)
{
    ALIVE[SCRATCH] = 0;
    h_free(&N[SCRATCH]);
    memset(&N[SCRATCH], 0, sizeof N[SCRATCH]);
}

/* ---- a member that knows no tip (channel.md 12.1; d2-open.md 8, "The tip") ------------------------------------- */

static int CT_M = 1;                   /* the member's node: 1, or SCRATCH once restarted from its journal */
static wconn_t *CT_CN;

static chp_chan_t *ct_side(int side) { return ct_chan(side ? CT_M : 0); }

/* A payment the host offers, its own gate skipped; the command's answer. */
static int ct_pay(uint8_t tag)
{
    uint8_t amt[8], hash[32], cltv[4], yes = 1;
    gz_put_u64(amt, 200);
    memset(hash, tag, 32);
    gz_put_u32(cltv, 1200);
    h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
    return w_cmd(0, 0x7e94, a, 5);
}

/* The next message on its way is delivered; 0 when there is none. */
static int ct_deliver(void)
{
    for (size_t k = 0; k < NQ; k++) {
        wmsg_t m = Q[k];
        if (!m.rec) continue;
        Q[k].rec = NULL;
        w_msg(m.to, &m.link, m.kind, m.scope, m.rec, m.len);
        free(m.rec);
        return 1;
    }
    NQ = 0;
    return 0;
}

static void ct_settle(void)
{
    int n = 0;
    while (ct_deliver() && ++n < 400) {}
    CHECK(n < 400);
}

/* The connection goes, with all that was on its way. */
static void ct_down(void)
{
    lt_key_t hk;
    whost(&hk);
    const gz_link_t hl = h_link(hk.pub, CT_CN->mlink.local.key);
    for (size_t k = 0; k < NQ; k++) free(Q[k].rec);
    NQ = 0;
    CT_CN->up = 0;
    w_peer(0, &hl, 0, 0, 0, 0);
    if (ALIVE[CT_CN->node]) w_peer(CT_CN->node, &CT_CN->mlink, 0, 1, CT_CN->epoch, CT_CN->index);
}

static void ct_up(void)
{
    lt_key_t hk;
    whost(&hk);
    const gz_link_t hl = h_link(hk.pub, CT_CN->mlink.local.key);
    NOW += 60000;                      /* the host closes a link that comes back too often */
    CT_CN->up = 1;
    w_peer(0, &hl, 1, 0, 0, 0);
    w_peer(CT_CN->node, &CT_CN->mlink, 1, 1, CT_CN->epoch, CT_CN->index);
    CHECK(CT_CN->up == 1);
}

/* What a start leaves the member with while its chain says nothing. */
static void ct_forget_tip(void)
{
    N[CT_M].n->tip = 0;
    ct_side(1)->e.env_set = 0;
}

/* The member's gate open and its watch answered, as in ct_offer: a payment is refused for the tip alone. */
static void ct_let(void)
{
    chp_chan_t *k = ct_side(1);
    k->lv_sync = 1;
    k->e.cfg.gate_passed = 1;
    k->e.frozen = 0;            /* a start with no round held froze it (CN-18), which is not this test's subject */
    k->e.cfg.gate = ct_gate;
}

static size_t ct_count(int n, size_t from, uint16_t kind)
{
    size_t c = 0;
    for (size_t i = from; i < NSENT; i++) c += SENT[i].node == n && SENT[i].kind == kind;
    return c;
}

/* Whether the member's payment engine takes the channel as connected. */
static int ct_pay_linked(void)
{
    const chp_t *p = N[CT_M].n->chp;
    return p->pay.cfg.ch[ct_side(1) - p->ch].connected;
}

/* Connected and waiting: nothing sent, nothing signed by either side, and the host can offer nothing. */
static void ct_waits(const char *at)
{
    chp_chan_t *h = ct_side(0), *m = ct_side(1);
    const size_t s0 = NSENT;
    const uint32_t sg0 = CT_SG[0].signed_other, sg1 = CT_SG[1].signed_other;
    const uint32_t mu = m->e.p.n_upd, hu = h->e.p.n_upd;
    int ok = m->reest_wait && !m->e.p.reest && h->e.p.reest && !m->e.env_set;
    ok &= !ct_pay_linked();                                                 /* kills b9c-reest-wait-linked */
    ok &= ct_pay(0x51) == 409 && ct_pay(0x52) == 409;                       /* kills b9c-reest-no-wait */
    ct_settle();
    ok &= ct_count(0, s0, 1034) == 0 && ct_count(CT_M, s0, 1048) == 0 && ct_count(CT_M, s0, 1050) == 0;
    ok &= CT_SG[0].signed_other == sg0 && CT_SG[1].signed_other == sg1;
    ok &= m->e.p.n_upd == mu && h->e.p.n_upd == hu && !m->e.p.failed && !h->e.p.failed;
    CHECK(ok);
    if (!ok) printf("  ct_waits: %s: wait %d reest %d/%d n_upd %u/%u failed %d/%d\n", at, m->reest_wait, h->e.p.reest,
                    m->e.p.reest, h->e.p.n_upd, m->e.p.n_upd, h->e.p.failed, m->e.p.failed);
}

/* Everything delivered: both logs empty, no version held, no side failed, and the channel takes `more` payments at
 * once and ends the same way. */
static void ct_clean(const char *at, int j, int more)
{
    for (int round = 0; round <= 1; round++) {
        ct_settle();
        const chp_chan_t *h = ct_side(0), *m = ct_side(1);
        const int ok = !h->e.p.failed && !m->e.p.failed && !h->e.p.stopped && !m->e.p.stopped && !h->e.p.reest &&
                       !m->e.p.reest && !m->reest_wait && ct_pay_linked() && h->e.p.n_upd == 0 && m->e.p.n_upd == 0 &&
                       h->e.p.own_n == m->e.p.other_n && m->e.p.own_n == h->e.p.other_n &&
                       !h->e.p.waiting_revoke && !m->e.p.waiting_revoke;
        CHECK(ok);
        if (!ok) {
            printf("  ct_clean: %s, %d, round %d: n_upd %u/%u failed %d/%d reest %d/%d wait %d\n", at, j, round,
                   h->e.p.n_upd, m->e.p.n_upd, h->e.p.failed, m->e.p.failed, h->e.p.reest, m->e.p.reest, m->reest_wait);
            return;
        }
        if (round) return;
        const size_t s0 = NSENT;
        for (int i = 0; i < more; i++) CHECK(ct_pay((uint8_t)(0x60 + i)) == 200);
        ct_settle();
        CHECK(ct_count(CT_M, s0, 1038) == (size_t)more);                    /* each failed back (S-C), none refused */
        CHECK(ct_count(CT_M, s0, 1050) == 0);
    }
}

/* Any onion is this node's, final, and pays CT_INV. */
static gz_pay_inv_t CT_INV;
static uint16_t ct_peel(void *ctx, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32],
                        gz_pay_hop_t *hop, uint8_t next[GZ_PAY_ONION_LEN])
{
    (void)ctx; (void)ch; (void)onion; (void)hash; (void)next;
    memset(hop, 0, sizeof *hop);
    hop->final = 1;
    hop->amt_msat = hop->total_msat = CT_INV.amount_msat;
    hop->cltv = 1200;
    hop->has_secret = 1;
    memcpy(hop->secret, CT_INV.secret, 32);
    return 0;
}

/* A new tip to the member whose header says `time` (Unix seconds). */
static void ct_tip_time(uint32_t time)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 1000;
    ev.u.chain.block_time = time;
    CHECK(w_event(CT_M, &ev) == GZ_OK);
}

/* Why the member would not pay an invoice that expires at `at` (Unix seconds), its clock at `now`. */
static uint8_t ct_why(gz_pay_t *pay, uint32_t ch, uint64_t now, uint64_t at)
{
    gz_pay_invoice_t v;
    h_arg_t none[1];
    uint8_t why = 0;
    memset(none, 0, sizeof none);
    memset(&v, 0, sizeof v);
    memset(v.hash, 0x73, 32);
    v.has_secret = 1;
    v.amount_msat = 1000;
    v.expires_at = at;
    NOW = now * 1000u;
    CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);   /* the engine is told, as before every step */
    (void)gz_pay_check(pay, ch, &v, 1000000, &why, NULL);
    return why;
}

/* The restore batch (np_restore_batch) with the clock at `ms`, over the member's node as it was before: `was`. */
static void ct_restore(const np_t *was, uint64_t ms)
{
    static gz_action_t slot[4];
    static uint8_t bytes[4096];
    gz_action_list_t l;
    gz_action_list_init(&l, slot, 4, bytes, sizeof bytes);
    N[CT_M].n->np = *was;
    N[CT_M].clock = NOW = ms;   /* no event gives it to the node here */
    CHECK(np_restore_batch(N[CT_M].n, &l) == GZ_OK && l.count == 1);
}

/* The word a person is told when the member's own command (0x0603, then 0x0602) for an invoice that expires at `at` is
 * refused: `word`, 409, both times (local-api.md 17; rev463b L-1). */
static void ct_told(uint64_t at, const char *word)
{
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN] = {0}, n8[8], amt[8];
    char want[64];
    size_t m = h_mark(&N[CT_M]);
    memset(b, 0x73, 32);
    b[64] = 1;
    gz_put_u64(b + 65, 1000);
    gz_put_u64(b + 77, at);
    gz_put_u64(n8, 10000);
    gz_put_u64(amt, 1);
    h_arg_t a[4] = {{12, b, sizeof b}, {14, n8, 8}, {16, amt, 8}, {18, n8, 8}};
    snprintf(want, sizeof want, "pay-refused reason=%s", word);
    CHECK(w_cmd(CT_M, GZ_CMD_PAY_CHECK, a, 2) == 409 && h_said(&N[CT_M], m, want));
    m = h_mark(&N[CT_M]);
    CHECK(w_cmd(CT_M, GZ_CMD_PAY_SEND, a, 4) == 409 && h_said(&N[CT_M], m, want));
}

/* A restored wallet holds its old channel beside the new one, and in front of it (rev463f L-1): `ch`, which dates the
 * restore, is copied to a later slot and made the older one itself, of the epoch before the restore or come with the
 * backup. The new one behind it still counts, and without it nothing does. */
static void ct_since_behind(gz_node_t *c, uint32_t ch, uint32_t older)
{
    static chp_chan_t keep;                                        /* large: not on the stack */
    chp_chan_t *k = &c->chp->ch[ch], *l = &c->chp->ch[GZ_NODE_MAX_CHANNELS - 1];
    const uint32_t epoch = k->key_epoch;
    const int from_backup = k->from_backup;
    CHECK(k < l && !l->used && older != epoch && !from_backup);
    if (k >= l || l->used) return;
    keep = *l;
    *l = *k;
    k->key_epoch = older;
    CHECK(gz_chp_opened_since(c));                                 /* kills payonce-since-older-first */
    l->used = 0;
    CHECK(!gz_chp_opened_since(c));
    l->used = 1;
    k->key_epoch = epoch;
    k->from_backup = 1;
    CHECK(gz_chp_opened_since(c));                                 /* kills payonce-since-backup-first */
    l->used = 0;
    CHECK(!gz_chp_opened_since(c));
    k->from_backup = from_backup;
    *l = keep;
}

/* A clock and a chain that are both behind agree (rev463c M1): the clock a month behind at the restore, and the chain
 * source, catching up, at a block of an hour before that clock. The payments of the month are on no record. So a tip
 * dates the restore only once the chain has shown the funding of a channel made since: its member key is of the epoch
 * the restore drew, its factory Live, its funding buried in this run. `was`: the node before the restore. */
static void ct_restore_since(gz_pay_t *pay, uint32_t ch, const np_t *was)
{
    enum { DAY = 86400u, WEEK = 604800u };
    gz_node_t *c = N[CT_M].n;
    chp_chan_t *k = &c->chp->ch[ch];
    const uint64_t t = 1800000000u, old = t - 30u * DAY;
    const uint64_t paid = t - 3600u + WEEK;                   /* paid an hour before the loss */
    const uint32_t epoch = k->key_epoch;
    const int in_round = k->in_round, live = k->live.have, shown = k->live.shown;
    gz_fund_guard_t *g = NULL;
    ct_restore(was, old * 1000u);
    k->live.shown = 1;                                             /* shown in this run: only its epoch keeps it out (rev463f M-1) */
    CHECK(k->key_epoch != c->np.epoch && !gz_chp_opened_since(c));
    ct_tip_time((uint32_t)(old - 3600u));
    CHECK(c->np.restore_open && np_restored_at(c) == UINT64_MAX);
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID);      /* the clock set right. Kills payonce-since, payonce-since-epoch */
    ct_tip_time((uint32_t)t);                                      /* the channel is older than the restore: still not known */
    CHECK(c->np.restore_open && ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID);
    /* a channel made since, its funding 100 deep and let go by the guard in an earlier run: nothing says that this
     * run's chain holds it, so a clock and a chain that are both behind still date nothing (rev463d L1) */
    k->key_epoch = c->np.epoch;
    k->live.shown = 0;
    CHECK(gz_fd_funding_word(c, k->scope, &k->fund_op) == GZ_FD_W_NONE && !gz_chp_opened_since(c));   /* kills payonce-since-let-go */
    NOW = old * 1000u;
    ct_tip_time((uint32_t)(old - 3600u));
    CHECK(c->np.restore_open && np_restored_at(c) == UINT64_MAX);
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID);
    /* let go after it was reported Live in this run: shown. Its factory not Live, its funding not shown yet in this
     * run, reorganised out: no proof */
    k->live.shown = 1;
    CHECK(gz_chp_opened_since(c));                                 /* kills payonce-since-late */
    ct_since_behind(c, ch, epoch);
    k->in_round = 1;
    k->live.have = 0;
    CHECK(!gz_chp_opened_since(c));                                /* kills payonce-since-live */
    k->live.have = live;
    k->in_round = in_round;
    CHECK(c->fund_on);
    for (size_t i = 0; c->fund_on && i < GZ_FUND_MAX_GUARDED && !g; i++)
        if (!c->fund->guard[i].used) g = &c->fund->guard[i];
    CHECK(g != NULL);
    if (g) {
        const gz_fund_guard_t free_g = *g;
        g->used = 1;
        g->state = GZ_FUND_G_LIVE;
        g->conf_known = 0;
        memcpy(g->scope, k->scope, 32);
        g->funding = k->fund_op;
        CHECK(!gz_chp_opened_since(c));                            /* kills payonce-since-unsure */
        g->conf_known = 1;
        k->live.shown = 0;
        CHECK(gz_chp_opened_since(c));                             /* kills payonce-since-guarded */
        k->live.shown = 1;
        g->state = GZ_FUND_G_REORGED;
        CHECK(!gz_chp_opened_since(c));                            /* kills payonce-since-stopped */
        *g = free_g;
    }
    k->active = 0;
    CHECK(!gz_chp_opened_since(c));
    k->active = 1;
    ct_tip_time((uint32_t)t);
    CHECK(!c->np.restore_open && np_restored_at(c) == t);          /* shown: dated. Kills payonce-dated-called */
    k->key_epoch = epoch;
    k->live.shown = (uint8_t)shown;
}

/* payment.md PM-4a: what a restored wallet may have paid rests on when the restore was, and on more than one clock
 * reading (rev463a M1). The invoice is the longest one, paid an hour before the restore. */
static void ct_restore_told(gz_pay_t *pay, uint32_t ch)
{
    enum { DAY = 86400u, WEEK = 604800u };
    static np_t was;
    const uint64_t now_ms = NOW, t = 1800000000u;   /* the true time of the restore */
    const uint64_t paid = t - 3600u + WEEK;
    uint32_t *made = &N[CT_M].n->chp->ch[ch].key_epoch;
    const uint32_t epoch = *made;
    uint8_t *shown = &N[CT_M].n->chp->ch[ch].live.shown;
    const uint8_t shown0 = *shown;
    was = N[CT_M].n->np;
    CHECK(ct_why(pay, ch, t, paid) != GZ_PAY_WHY_MAYBE_PAID && pay->restored_at == 0);   /* never restored */
    ct_restore_since(pay, ch, &was);
    *shown = 1;   /* its funding, in this run */
    /* the clock a day behind at the restore, then set right: refused at every step, before the chain has answered,
     * while the clock and the chain disagree, and once they agree */
    ct_restore(&was, (t - DAY) * 1000u);
    *made = N[CT_M].n->np.epoch;   /* a channel made since */
    CHECK(ct_why(pay, ch, t - DAY, t - DAY + 3600u) == GZ_PAY_WHY_MAYBE_PAID);
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID);
    NOW = (t - DAY) * 1000u;
    ct_tip_time((uint32_t)t);
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID);
    ct_tip_time((uint32_t)t);
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID && pay->restored_at == t);   /* Kills payonce-restored-told */
    /* the tip as the second witness: with no tip yet nothing is paid; the clock an hour behind, within what the
     * chain allows: the tip's time counts */
    ct_restore(&was, (t - 3600u) * 1000u);
    *made = N[CT_M].n->np.epoch;   /* a channel made since */
    CHECK(ct_why(pay, ch, t - 3600u, t + 1u) == GZ_PAY_WHY_MAYBE_PAID && pay->restored_at == UINT64_MAX);
    ct_tip_time((uint32_t)t);
    CHECK(ct_why(pay, ch, t + 10801u - 3600u, t + GZ_PAY_EXPIRY_MAX_S + 7200u) == GZ_PAY_WHY_MAYBE_PAID && pay->restored_at == t);
    /* the slack: the clock that paid ran two hours ahead of the one that restores */
    CHECK(ct_why(pay, ch, t + 7201u, t + GZ_PAY_EXPIRY_MAX_S + 7201u) != GZ_PAY_WHY_MAYBE_PAID);
    /* a clock that says 0 at the restore is an error: nothing is paid until the chain has dated the restore */
    ct_restore(&was, 0);
    *made = N[CT_M].n->np.epoch;   /* a channel made since */
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID && ct_why(pay, ch, t, t + 60u) == GZ_PAY_WHY_MAYBE_PAID);
    ct_tip_time((uint32_t)t);
    CHECK(ct_why(pay, ch, t, paid) == GZ_PAY_WHY_MAYBE_PAID);
    ct_told(paid, "maybe_paid");                               /* Kills payonce-name-maybe */
    ct_told(t + GZ_PAY_EXPIRY_MAX_S + 60u, "expires_too_late");  /* Kills payonce-name-late */
    /* once the week, the hour and the slack are over, an invoice of a day is paid like any other */
    CHECK(ct_why(pay, ch, t + GZ_PAY_EXPIRY_MAX_S, t + GZ_PAY_EXPIRY_MAX_S + DAY) != GZ_PAY_WHY_MAYBE_PAID);
    N[CT_M].n->np = was;
    *made = epoch;
    *shown = shown0;
    NOW = now_ms;
    ct_tip_time(0);
    CHECK(ct_why(pay, ch, now_ms / 1000u, now_ms / 1000u + 60u) != GZ_PAY_WHY_MAYBE_PAID && pay->restored_at == 0);
    NOW = now_ms;
}

/* payment.md PM-4a, rev463a M2: the channel's output is reported spent. The payments still pending on it can be
 * claimed by the host with the secret until the payer's own claim is buried, and nothing tells this wallet when that
 * is: past every date of theirs they stay on record, and the person is told that they must end. The same with
 * `stopped`: a channel that is stopped (it came back from a backup, or the other side said so, channel.md 12.3) carries
 * nothing more, so its payments end on chain too. */
static void ct_ended_keeps(chp_chan_t *k, gz_pay_t *pay, uint32_t ch, int stopped)
{
    static gz_pay_outp_t was[GZ_PAY_MAX_OUTP];
    gz_pay_wait_t w;
    h_arg_t none[1];
    const uint32_t tip = pay->tip;
    memset(none, 0, sizeof none);
    if (stopped) k->e.p.stopped = 1;
    else k->on_chain = 1;
    CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);
    memcpy(was, pay->p.outp, sizeof was);
    for (uint32_t i = 0; i < GZ_PAY_MAX_OUTP; i++) {
        gz_pay_outp_t *o = &pay->p.outp[i];
        memset(o, 0, sizeof *o);
        o->used = 1;
        o->state = GZ_PAY_OUT_PENDING;
        o->committed = 1;
        o->ch = ch;
        o->h_out = 1000;
        o->h_in = 1050;
        o->q.quote_expiry = pay->now - 1u;
    }
    pay->tip = 9000;
    gz_pay_records_wait(pay, &w);
    CHECK(w.pending == GZ_PAY_MAX_OUTP && w.expires_at == 0 && w.block == 0);
    memcpy(pay->p.outp, was, sizeof was);
    pay->tip = tip;
    if (stopped) k->e.p.stopped = 0;
    else k->on_chain = 0;
    CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);
}

/* A payment to the member's own invoice, committed for good while it knows no tip: held, since nothing is released
 * without one. The invoice runs out while the channel waits, and the payment engine's next step on its own fails the
 * payment back and signs the host's next commitment. That reaches send_msg, and nothing of it leaves: before
 * our channel_reestablish the host takes no other message (RULE-CH:CLOSE_WITHOUT_REEST). At the tip it is all sent again, in order. */
static void ct_wait_sends(void)
{
    chp_chan_t *k = ct_side(1);
    gz_pay_t *pay = &N[CT_M].n->chp->pay;
    gz_pay_chan_t *cc = &pay->cfg.ch[k - N[CT_M].n->chp->ch];
    const gz_pay_onion_t onion = pay->cfg.onion;
    const uint8_t design2 = cc->design2;
    const uint32_t stop = k->e.cfg.host_stop_credit;
    gz_pay_inv_t *inv = &pay->p.inv[0];
    gz_pay_in_t *in = NULL;
    uint8_t amt[8], cltv[4], yes = 1;
    size_t s0;
    uint32_t sg, upd;
    h_arg_t none[1];
    memset(none, 0, sizeof none);
    CHECK(!inv->used);
    /* a balance's factory and dates, as B9d will give them: an invoice is good, a payment not refused for its date */
    cc->design2 = 1;
    k->e.cfg.host_stop_credit = gz_ct_stop(&k->ct, 1);
    pay->cfg.onion.peel = ct_peel;
    memset(&CT_INV, 0, sizeof CT_INV);
    CT_INV.used = 1;
    CT_INV.state = GZ_PAY_INV_OPEN;
    CT_INV.ch = (uint32_t)(k - N[CT_M].n->chp->ch);
    memset(CT_INV.preimage, 0x71, 32);
    memset(CT_INV.secret, 0x72, 32);
    gz_ch_sha256(CT_INV.preimage, 32, CT_INV.hash);
    CT_INV.amount_msat = 200000;
    CT_INV.expires_at = NOW / 1000u + 600u;
    *inv = CT_INV;
    gz_put_u64(amt, 200);
    gz_put_u32(cltv, 1200);
    h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, CT_INV.hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
    CHECK(w_cmd(0, 0x7e94, a, 5) == 200);
    while (!k->e.p.waiting_revoke && ct_deliver()) {}     /* the member has signed; the host's revocation is next */
    CHECK(k->e.p.waiting_revoke && k->e.p.n_upd == 1);
    ct_forget_tip();
    ct_settle();
    for (uint32_t i = 0; i < GZ_PAY_MAX_IN; i++)
        if (pay->p.in[i].used) in = &pay->p.in[i];
    CHECK(in && in->state == GZ_PAY_IN_NEW && inv->state == GZ_PAY_INV_HELD && k->e.p.n_upd == 1);
    ct_down();
    ct_up();
    ct_settle();
    CHECK(k->reest_wait && k->reest_msg.have);
    s0 = NSENT;
    CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);
    CHECK(NSENT == s0 && k->e.p.n_upd == 1);                                /* still held: no tip, no release */
    NOW += 601000;
    sg = CT_SG[1].signed_other;
    upd = k->e.p.n_upd;
    CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);
    CHECK(in && in->state == GZ_PAY_IN_FAILING && k->e.p.n_upd == upd + 1 && CT_SG[1].signed_other == sg + 1);
    CHECK(k->reest_wait && NSENT == s0);                                    /* kills b9c-reest-wait-sends */
    ct_settle();
    CHECK(!ct_side(0)->e.p.failed && !k->e.p.failed && NSENT == s0);
    w_tip(CT_M, 1000);
    ct_settle();
    CHECK(ct_count(CT_M, s0, 1048) == 1 && ct_count(CT_M, s0, 1038) == 1 && ct_count(CT_M, s0, 1036) == 0);
    CHECK(inv->state == GZ_PAY_INV_OPEN && inv->fails == 1);
    ct_restore_told(pay, CT_INV.ch);
    ct_ended_keeps(k, pay, CT_INV.ch, 0);
    ct_ended_keeps(k, pay, CT_INV.ch, 1);
    memset(inv, 0, sizeof *inv);
    pay->cfg.onion = onion;
    cc->design2 = design2;
    k->e.cfg.host_stop_credit = stop;
    ct_clean("a step while it waited", 0, 2);
}

/* The host's update_fee as its engine would answer it now: asked of a copy, nothing sent or kept. */
static int ct_may_fee(uint64_t rate)
{
    static gz_che_t copy;
    static gz_che_out_t out;
    copy = ct_side(0)->e;
    return gz_che_update_fee(&copy, rate, &out) == GZ_CHE_OK;
}

static int ct_fee(uint64_t rate)
{
    uint8_t r[4];
    gz_put_u32(r, (uint32_t)rate);
    h_arg_t a[2] = {{12, CT_ID, 32}, {14, r, 4}};
    return w_cmd(0, 0x7e92, a, 2);
}

/* A host's fee change that crosses the member's release, two whole nodes (channel.md 7.1; rule 39, FLOOR_AHEAD). The
 * member takes a payment of 200 sat to its own invoice: committed for good, it releases the secret, and its
 * update_fulfill_htlc is on its way. The host sets a fee rate meanwhile (the test builds' command 0x7e92: no program
 * sends update_fee by itself). On the commitments as they stand the member holds nothing, and the host's side pays any
 * rate up to `brink`. With the payment taken, the member's output appears and is raised to 330 sat at the host's cost
 * (4.5): at `brink` the host's side is short, no commitment with both can be signed, and before the rule the channel
 * of two honest nodes failed. Now the host's node refuses the rate (409), sets the highest one that leaves room for
 * what the member can still do, and the channel goes on with the member paid. */
static void ct_fee_crossing(void)
{
    chp_chan_t *k = ct_side(1), *h = ct_side(0);
    gz_pay_t *pay = &N[CT_M].n->chp->pay;
    gz_pay_chan_t *cc = &pay->cfg.ch[k - N[CT_M].n->chp->ch];
    const gz_pay_onion_t onion = pay->cfg.onion;
    const uint8_t design2 = cc->design2;
    const uint32_t stop = k->e.cfg.host_stop_credit;
    const uint64_t ceiling = k->e.cfg.fee_ceiling, rate0 = h->e.p.own_state.commit_feerate;
    gz_pay_inv_t *inv = &pay->p.inv[0];
    uint8_t amt[8], cltv[4], yes = 1;
    uint64_t brink, top, lo, hi;
    gz_ch_state_t st;
    size_t s0;
    CHECK(!inv->used && !h->e.p.failed && !k->e.p.failed);
    cc->design2 = 1;
    k->e.cfg.host_stop_credit = gz_ct_stop(&k->ct, 1);
    k->e.cfg.fee_ceiling = GZ_CH_FEERATE_MAX;   /* the member's ceiling out of the way: the floor alone decides */
    pay->cfg.onion.peel = ct_peel;
    memset(&CT_INV, 0, sizeof CT_INV);
    CT_INV.used = 1;
    CT_INV.state = GZ_PAY_INV_OPEN;
    CT_INV.ch = (uint32_t)(k - N[CT_M].n->chp->ch);
    memset(CT_INV.preimage, 0x73, 32);
    memset(CT_INV.secret, 0x74, 32);
    gz_ch_sha256(CT_INV.preimage, 32, CT_INV.hash);
    CT_INV.amount_msat = 200000;
    CT_INV.expires_at = NOW / 1000u + 600u;
    *inv = CT_INV;
    gz_put_u64(amt, 200);
    gz_put_u32(cltv, 1200);
    h_arg_t a[5] = {{12, CT_ID, 32}, {14, amt, 8}, {16, CT_INV.hash, 32}, {18, cltv, 4}, {20, &yes, 1}};
    s0 = NSENT;
    CHECK(w_cmd(0, 0x7e94, a, 5) == 200);
    ct_settle();                        /* committed for good on both sides; not released: see below */
    CHECK(ct_count(CT_M, s0, 1036) == 0 && ct_count(CT_M, s0, 1038) == 0 && k->e.p.n_upd == 1);
    {
        /* this file's signer names a made-up txid for the host's commitment, and a release checks the commitment
         * it rests on (J-1): the true one, by hand, and the payment engine's next step releases the payment */
        static gz_ch_commit_t c;
        h_arg_t none[1];
        memset(none, 0, sizeof none);
        CHECK(gz_ch_build_commitment(N[0].n->cfg.secp, &k->e.p.other_state, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        memcpy(k->e.p.other_txid, c.txid, 32);
        CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);
    }
    CHECK(ct_count(CT_M, s0, 1036) == 1 && NQ > 0);   /* released: the member's update_fulfill_htlc is on its way */
    CHECK(gz_che_member_balance(&h->e) == 0 && !h->e.p.failed && !k->e.p.failed);

    /* all the host's side can pay for as its commitment stands */
    st = h->e.p.own_state;
    for (lo = rate0, hi = GZ_CH_FEERATE_MAX; lo < hi;) {
        const uint64_t mid = (lo + hi + 1) / 2;
        st.commit_feerate = mid;
        if (gz_ch_check_floor(N[0].n->cfg.secp, &st) == GZ_CH_OK) lo = mid;
        else hi = mid - 1;
    }
    brink = lo;
    for (lo = rate0, hi = brink; lo < hi;) {
        const uint64_t mid = (lo + hi + 1) / 2;
        if (ct_may_fee(mid)) lo = mid;
        else hi = mid - 1;
    }
    top = lo;
    CHECK(brink > rate0 && brink < GZ_CH_FEERATE_MAX && top > rate0);
    CHECK(top < brink);                 /* kills ffa-fee-unchecked, ffa-off */
    if (top < brink) {
        const size_t s1 = NSENT;
        CHECK(ct_fee(brink) == 409 && NSENT == s1);   /* not sent */
        CHECK(ct_fee(top + 1) == 409 && NSENT == s1);
    }
    CHECK(ct_fee(top) == 200);          /* the highest that leaves the member's release its room */
    ct_settle();
    CHECK(!h->e.p.failed && !k->e.p.failed && !h->e.p.stopped && !k->e.p.stopped);
    CHECK(h->e.p.n_upd == 0 && k->e.p.n_upd == 0 && !h->e.p.waiting_revoke && !k->e.p.waiting_revoke);
    CHECK(gz_che_member_balance(&h->e) == 200 && gz_che_member_balance(&k->e) == 200);
    CHECK(h->e.p.own_state.commit_feerate == top && k->e.p.own_state.commit_feerate == top);
    CHECK(ct_fee(rate0) == 200);        /* and back, for what follows */
    ct_settle();
    CHECK(!h->e.p.failed && !k->e.p.failed && h->e.p.own_state.commit_feerate == rate0);
    memset(inv, 0, sizeof *inv);
    pay->cfg.onion = onion;
    cc->design2 = design2;
    k->e.cfg.host_stop_credit = stop;
    k->e.cfg.fee_ceiling = ceiling;
}

static void ct_no_tip(void)
{
    int most = 0;
    NSENT = 0;
    ct_let();
    ct_clean("before", 0, 2);

    /* no tip at the connection: the channel waits, whatever is asked, and runs from the first tip on */
    for (int offered = 1; offered <= 2; offered++) {
        ct_down();
        ct_forget_tip();
        ct_up();
        ct_settle();
        CHECK(ct_side(1)->reest_msg.have);                                  /* kills b9c-reest-not-kept */
        ct_waits("connected");
        {   /* a host that offers all the same: not taken, nothing answered, and what is kept stays */
            uint8_t b[2048];
            const size_t s0 = NSENT, len = ct_sent(0, 0, 1034, b, sizeof b);
            CHECK(len > 0);
            w_msg(CT_M, &CT_CN->mlink, 1034, ct_side(1)->scope, b, len);
            CHECK(NSENT == s0 && ct_side(1)->e.p.n_upd == 0 && !ct_side(1)->e.p.failed);
            CHECK(ct_side(1)->reest_msg.have && ct_side(1)->reest_msg.id == ct_side(0)->e.p.own_n + 1);   /* kills b9c-reest-takes-any */
        }
        const size_t s0 = NSENT;
        w_tip(CT_M, 1000);
        CHECK(ct_count(CT_M, s0, 1048) == 1);                               /* kills b9c-reest-not-at-tip */
        ct_clean("the tip", offered, offered);                              /* kills b9c-reest-kept-dropped */
        w_tip(CT_M, 1000);
        CHECK(ct_count(CT_M, s0, 1048) == 1);                               /* once a connection */
    }

    /* the tip first, then the host's channel_reestablish */
    ct_down();
    ct_forget_tip();
    ct_up();
    CHECK(!ct_side(1)->reest_msg.have);
    w_tip(CT_M, 1000);
    CHECK(ct_side(1)->e.p.reest);
    ct_clean("the tip first", 0, 2);

    /* a connection lost while it waits, and another: the first one's message is not taken on the second */
    ct_down();
    ct_forget_tip();
    ct_up();
    ct_settle();
    ct_down();
    CHECK(!ct_side(1)->reest_wait);
    ct_up();                                                                /* the host's new message still on its way */
    CHECK(!ct_side(1)->reest_msg.have);                                     /* kills b9c-reest-kept-link */
    w_tip(CT_M, 1000);
    CHECK(ct_side(1)->e.p.reest);
    ct_clean("a second connection", 0, 2);

    /* the tip while disconnected: nothing sent until the connection, and then at once */
    ct_down();
    ct_forget_tip();
    ct_up();
    ct_settle();
    ct_down();
    {
        const size_t s0 = NSENT;
        w_tip(CT_M, 1000);
        CHECK(ct_count(CT_M, s0, 1048) == 0 && !ct_side(1)->e.p.reest);     /* kills b9c-reest-wait-kept */
    }
    ct_up();
    ct_clean("the tip while disconnected", 0, 2);

    /* a tip lost later: the engine keeps the last one, nothing waits */
    N[CT_M].n->tip = 0;
    CHECK(ct_side(1)->e.env_set && ct_side(1)->e.env.tip == 1000);
    ct_clean("a tip lost, connected", 0, 2);                                /* kills b9c-pay-env-tip */
    CHECK(ct_side(1)->e.env.tip == 1000);
    ct_down();
    ct_up();
    ct_clean("a tip lost, connected again", 0, 2);                          /* kills b9c-reest-asks-tip */
    N[CT_M].n->tip = 1000;

    /* the connection and the tip lost after every message of one payment and of two, each side's last word lost too */
    for (int offered = 1; offered <= 2; offered++)
        for (int j = 0; j < 40; j++) {
            int i = 0;
            for (int x = 0; x < offered; x++) CHECK(ct_pay((uint8_t)(0x20 + x)) == 200);
            while (i < j && ct_deliver()) i++;
            ct_down();
            ct_forget_tip();
            ct_up();
            ct_settle();
            {   /* the engine's own steps meanwhile send nothing */
                const size_t s0 = NSENT;
                h_arg_t none[1];
                memset(none, 0, sizeof none);
                CHECK(w_cmd(CT_M, GZ_CMD_CHAN_PAY_TICK, none, 0) == 200);
                CHECK(NSENT == s0);   /* there is nothing to send here; ct_wait_sends has a step that sends */
            }
            ct_waits("after a message");
            w_tip(CT_M, 1000);
            ct_clean("after a message", 100 * offered + j, 2);
            if (ct_side(0)->e.p.failed || ct_side(1)->e.p.failed) return;
            if (i < j) break;
            if (j > most) most = j;
        }
    CHECK(most >= 6);
    ct_wait_sends();
    ct_fee_crossing();
}

/* The member's program killed with a payment on its way and started again from its journal, its chain silent. */
static void ct_no_tip_restart(int j)
{
    chp_chan_t *k = NULL;
    NSENT = 0;
    for (int x = 0; x < 2; x++) CHECK(ct_pay((uint8_t)(0x30 + x)) == 200);
    for (int i = 0; i < j; i++) CHECK(ct_deliver());
    ALIVE[1] = 0;
    ct_down();
    CHECK(ct_replay(1, N[1].n_batches, &k) == GZ_OK && k && k->active);
    if (!k || !k->active) return;
    CT_M = SCRATCH;
    CT_CN->node = SCRATCH;
    CHECK(N[CT_M].n->tip == 0 && !k->e.env_set);
    ct_let();
    ct_up();
    ct_settle();
    ct_waits("restarted");
    w_tip(CT_M, 1000);
    ct_clean("restarted", j, 2);
    ct_replay_end();
    CT_M = 1;
    CT_CN->node = 1;
}

/* The channel_terms record of node n's journal, beside its channel_open: its batch, and the terms in it. */
static size_t ct_open_batch(int n, gz_record_t **rec, gz_bytes_t *v)
{
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            gz_record_t *r = &N[n].batches[b].recs[k];
            gz_bytes_t id = {NULL, 0};
            if (r->type != 0x00050002u) continue;
            CHECK(k + 1 < N[n].batches[b].n && r[1].type == 0x00050022u);   /* kills b9c-not-saved */
            if (k + 1 >= N[n].batches[b].n || r[1].type != 0x00050022u) return b;
            *rec = r + 1;
            CHECK(gz_rec_find(r[1].bytes, 2, &id) == 1 && id.len == 32 && !memcmp(id.data, CT_ID, 32));
            CHECK(gz_rec_find(r[1].bytes, 4, v) == 1 && v->len == GZ_CT_RECORD);
            {   /* the host reserve's field only under one: without it the record is what it was */
                gz_bytes_t f6;
                CHECK((gz_rec_find(r[1].bytes, 6, &f6) == 1) == (ct_chan(n) && ct_chan(n)->ct.host_reserve != 0));   /* Kills hostres-terms-field */
            }
            return b;
        }
    CHECK(0);
    return 0;
}

/* The start on node n's journal with record *r holding `bytes` in place of its own. */
static gz_status_t ct_start_with(int n, gz_record_t *r, const uint8_t *bytes, size_t len)
{
    gz_bytes_t was = r->bytes;
    chp_chan_t *k;
    gz_status_t st;
    r->bytes.data = bytes;
    r->bytes.len = len;
    st = ct_replay(n, N[n].n_batches, &k);
    ct_replay_end();
    r->bytes = was;
    return st;
}

/* Record r without its field `gone`, every other as it is, into b: its new length. */
static size_t ct_without(const gz_record_t *r, uint64_t gone, uint8_t *b, size_t cap)
{
    size_t at = 0, left = 0;
    gz_bytes_t f;
    for (uint64_t t = 1; t < 64; t++) {
        if (gz_rec_find(r->bytes, t, &f) != 1) continue;
        if (t == gone) left = f.len + 2;
        else CHECK(gz_rec_put(b, cap, &at, t, f.data, f.len) == GZ_OK);
    }
    CHECK(left && at + left == r->bytes.len);   /* the field was there, and nothing else is lost (type and length, a byte each) */
    return at;
}

/* A later version's journal, and terms where they cannot be: no start. */
static void ct_other_records(int n, gz_record_t *terms, size_t ob)
{
    static uint8_t b[4096];
    gz_record_t *open = terms - 1;
    h_batch_t *bt = &N[n].batches[ob];
    chp_chan_t *k;
    for (int i = 0; i < 2; i++) {   /* an even field neither record has, in each */
        gz_record_t *r = i ? terms : open, x;
        size_t at = r->bytes.len;
        uint8_t one = 1;
        CHECK(at + 8 < sizeof b);
        memcpy(b, r->bytes.data, at);
        CHECK(gz_rec_put(b, sizeof b, &at, 36, &one, 1) == GZ_OK);
        x.type = r->type;
        x.bytes.data = b;
        x.bytes.len = at;
        /* the start's read-only pass, then the load; kills b9c-open-in-pass, b9c-open-even-unknown, b9c-terms-even-unknown */
        CHECK(gz_chp_version_scan(N[n].n, r) == GZ_OK && gz_chp_version_scan(N[n].n, &x) == GZ_ERR_VERSION);
        CHECK(N[n].n->chp->ver_type == r->type && N[n].n->chp->ver_field == 36);
        N[n].n->chp->ver_have = 0;
        CHECK(ct_start_with(n, r, b, at) == GZ_ERR_VERSION);
    }
    {   /* a channel_open with no funding outpoint (field 30, 36 bytes), and the terms */
        const size_t len = ct_without(open, 30, b, sizeof b);
        CHECK(len + 38 == open->bytes.len);
        CHECK(ct_start_with(n, open, b, len) == GZ_ERR_CORRUPT);   /* kills b9c-terms-no-outpoint */
    }
    {   /* the terms a second time, in the channel_open's batch or after a commitment is saved */
        size_t nr = bt->n;
        gz_record_t *was = bt->recs, *two = calloc(nr + 1, sizeof *two);
        memcpy(two, was, nr * sizeof *two);
        two[nr] = *terms;
        bt->recs = two;
        bt->n = nr + 1;
        CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);   /* kills b9c-terms-twice */
        ct_replay_end();
        bt->recs = was;
        bt->n = nr;
        free(two);
    }
}

/* B9-5 (journal.md 9.2), at the reservation's own opening: the reservation at state 2 and the channel_open with the
 * funding outpoint in one batch, once; then one commit0 record, in a later one. */
static void ct_journal(int n, const gz_outpoint_t *fo)
{
    int used = -1, open = -1, c0 = -1, n_used = 0, n_open = 0, n_c0 = 0;
    uint8_t op[36];
    memcpy(op, fo->txid, 32);
    gz_put_u32(op + 32, fo->vout);
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            const gz_record_t *r = &N[n].batches[b].recs[k];
            gz_bytes_t id = {NULL, 0}, v = {NULL, 0};
            if (r->type != 0x0005001cu && r->type != 0x00050002u && r->type != 0x00050006u) continue;
            if (gz_rec_find(r->bytes, 2, &id) != 1 || id.len != 32 || memcmp(id.data, CT_ID, 32) != 0) continue;
            if (r->type == 0x0005001cu && gz_rec_find(r->bytes, 18, &v) == 1 && v.len == 1 && v.data[0] == 2) {
                used = (int)b;
                n_used++;
            } else if (r->type == 0x00050002u) {
                CHECK(gz_rec_find(r->bytes, 30, &v) == 1 && v.len == 36 && !memcmp(v.data, op, 36));
                open = (int)b;
                n_open++;
            } else if (r->type == 0x00050006u) {
                c0 = (int)b;
                n_c0++;
            }
        }
    CHECK(n_used == 1 && n_open == 1 && used == open);   /* kills b95-used-state */
    CHECK(n_c0 == 1 && c0 > open);                       /* kills b95-s5-record-type */
}

static void ct_restarts(int n, const ct_world_t *w, const gz_ct_t *e)
{
    chp_chan_t *k;
    gz_record_t *rec = NULL;
    gz_bytes_t v = {NULL, 0};
    size_t ob = ct_open_batch(n, &rec, &v);
    const chp_chan_t *live = ct_chan(n);
    int full = 0;
    if (!rec) return;
    /* killed after every save from the reservation's on: no channel yet, or the channel with the same terms */
    for (size_t b = ob > 0 ? ob : 1; b <= N[n].n_batches; b++) {
        CHECK(ct_replay(n, b, &k) == GZ_OK);
        CHECK((k != NULL) == (b > ob));
        if (k) {
            CHECK(k->active && !memcmp(&k->ct, &live->ct, sizeof k->ct) && k->funding_amount == e->capacity);
            CHECK(k->e.cfg.base.payout_reserve == 253 && k->e.cfg.base.funding_amount == e->capacity &&
                  k->e.cfg.base.W == 144 && k->e.cfg.base.W_host == 144 && k->e.cfg.base.claim_delay == CT_D);
            if (n == 1) CHECK(k->e.cfg.min_expiry_delta == e->min_expiry_delta && k->e.cfg.accept_delta == e->accept_delta);
            CHECK(h_said(&N[SCRATCH], 0, "chan-terms channel=") && !h_said(&N[SCRATCH], 0, "chan-terms-refused"));
            full |= k->have_snap && k->snap.own_n == 0;
        }
        ct_replay_end();
    }
    CHECK(full);   /* the last ones hold commitment 0 */

    /* the same journal with the round held at the start (a start whose lobby is still there): compared with it */
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_OK && k != NULL);
    if (k) {
        gz_node_t *c = N[SCRATCH].n;
        gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
        gz_ct_t was = k->ct;
        gz_outpoint_t fo = k->fund_op;
        memcpy(r, &N[n].n->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], sizeof *r);
        CHECK(zd_start(c) == GZ_OK && zd_line("chan-resumed", "") && !zd_line("chan-terms-refused", ""));
#define DIFFERS(stmt, why) do { k->ct = was; k->fund_op = fo; k->active = 0; stmt; \
        uint32_t bound = CT_SG[n].bound; \
        CHECK(zd_start(c) == GZ_OK && zd_line("chan-terms-refused", why) && !zd_line("chan-resumed", "")); \
        /* kills b9c-start-refused-kept */ \
        CHECK(!k->active && k->ct.n == 0 && CT_SG[n].bound == bound); } while (0)
        DIFFERS(k->ct.end_height++, "why=terms");      /* another end date than the round's; kills b9c-start-not-compared */
        DIFFERS(k->ct.capacity--, "why=terms");
        DIFFERS(k->ct.rate++, "why=terms");
        DIFFERS(k->fund_op.vout ^= 1, "why=funding");
        {   /* HH-38: D is the signed terms', at every start: a channel saved with another is not set up */
            slot_t *s = &c->slots[gz_route_slot_by_scope(c, w->scope)];
            gz_terms_outer_t *o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
            CHECK(o->claim_delay == CT_D);
            DIFFERS(k->ct.claim_delay++, "why=terms");
            DIFFERS(o->claim_delay++, "why=terms");
            /* a D under today's floor is no reason by itself to leave a channel unwatched: the terms and the saved D
             * agree, so it is only the commitments, signed under another, that refuse here */
            DIFFERS(k->ct.claim_delay = 36; o->claim_delay = 36, "why=state");
            /* saved before the term: those terms mean 144, whatever a later build chooses */
            o->claim_delay = 0;
            k->ct = was;
            k->active = 0;
            CHECK(zd_start(c) == GZ_OK);
            CHECK(zd_line("chan-resumed", "") == (CT_D == 144) && zd_line("chan-terms-refused", "why=terms") == (CT_D != 144));
            o->claim_delay = CT_D;
        }
        DIFFERS(k->leaf[k->leaf_len - 1] ^= 1, "why=leaf");   /* kills b9c-start-leaf */
        k->leaf[k->leaf_len - 1] ^= 1;
        /* the reservation of another member's place (the host), or of another depth (the member): wrong for the round */
        for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
            chp_idx_t *x = &c->chp->idx[i], keep = *x;
            if (!x->used || memcmp(x->channel_id, CT_ID, 32)) continue;
            if (n == 0) x->pos = (uint16_t)(x->pos % 3u + 1u);
            else x->d ^= 1;
            DIFFERS((void)0, n == 0 ? "why=leaf" : "why=depth");   /* kills b9c-start-wrong */
            *x = keep;
        }
        /* the round no longer there to compare with: the saved commitments must still hold the saved terms */
        r->state = GZ_SIGN_ROUND_DEAD;
        DIFFERS(k->ct.capacity++, "why=state");        /* kills b9c-state-not-compared */
        DIFFERS(k->ct.W++, "why=state");
        DIFFERS(k->ct.W_host++, "why=state");          /* kills b9c-state-w-host */
        {   /* the terms against the other side's saved commitment alone */
            uint64_t other = k->snap.other_state.funding_amount;
            DIFFERS(k->snap.other_state.funding_amount++, "why=state");   /* kills b9c-state-other */
            k->snap.other_state.funding_amount = other;
        }
        DIFFERS(k->ct.claim_delay++, "why=state");     /* kills b9c-state-claim-delay */
        DIFFERS(memset(&k->ct, 0, sizeof k->ct), "why=older");
        k->ct = was;
        CHECK(zd_start(c) == GZ_OK && zd_line("chan-resumed", "") && k->active);
        /* the signer's own leaf holds another amount than the factory's: not bound */
        CT_BIND_MORE = 1;
        k->active = 0;
        CHECK(zd_start(c) == GZ_OK && zd_line("chan-bind-refused", "") && !k->active);
        CT_BIND_MORE = 0;
#undef DIFFERS
        memset(r, 0, sizeof *r);
    }
    ct_replay_end();

    /* the journal itself changed: the terms unreadable, or of another depth than the reservation's (the member):
     * no start; gone (an older build's record): loaded, watched, never set up */
    {
        uint8_t *f = (uint8_t *)(uintptr_t)v.data;
        uint8_t keep[GZ_CT_RECORD];
        h_batch_t *bt = &N[n].batches[ob];
        gz_record_t gone = *rec;
        size_t after = (size_t)(bt->recs + bt->n - rec) - 1;
        memcpy(keep, f, sizeof keep);
        f[0] = 2;
        CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);
        ct_replay_end();
        memcpy(f, keep, sizeof keep);
        if (n == 1) {
            f[1] ^= 3;   /* 1 or 2 deep: the other of the two */
            f[2] = 3;
            CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_ERR_CORRUPT);   /* kills b9c-load-depth */
            ct_replay_end();
            memcpy(f, keep, sizeof keep);
        }
        memmove(rec, rec + 1, after * sizeof *rec);
        bt->n--;
        CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_OK && k && !k->active);
        CHECK(h_said(&N[SCRATCH], 0, "why=older") && !h_said(&N[SCRATCH], 0, "chan-resumed"));
        if (n == 1 && k) {   /* still watched */
            int watched = 0;
            for (uint32_t i = 0; i < CHP_CH_WATCHES; i++) watched += k->watch_used[i] && !memcmp(k->watched[i], CT_ID, 32);
            CHECK(watched == 1);
        }
        ct_replay_end();
        memmove(rec + 1, rec, after * sizeof *rec);
        *rec = gone;
        bt->n++;
        ct_other_records(n, rec, ob);
    }
    (void)w;
}

/* channel.md CN-1a, journal.md 9.5: field 28 names a solo channel's output, beside its penalties alone. In a leaf
 * pair's journal it is damage wherever it stands, even at 0, the output that channel has. */
static void ct_pair_output(void)
{
    static uint8_t b[CHP_REC_MAX + 8];
    int pen = 0, bare = 0;
    for (size_t i = 0; i < N[1].n_batches; i++)
        for (size_t j = 0; j < N[1].batches[i].n; j++) {
            gz_record_t *r = &N[1].batches[i].recs[j];
            gz_bytes_t v = {NULL, 0};
            const uint8_t zero[4] = {0, 0, 0, 0};
            size_t at = r->bytes.len;
            int has;
            if (r->type < 0x00050006u || r->type > 0x00050014u) continue;   /* the engine's records (journal.md 9.5) */
            has = gz_rec_find(r->bytes, 10, &v) == 1;
            if (has ? pen : bare) continue;
            if (has) pen = 1;
            else bare = 1;
            memcpy(b, r->bytes.data, at);
            CHECK(gz_rec_put(b, sizeof b, &at, 28, zero, 4) == GZ_OK && gz_rec_valid((gz_bytes_t){b, at}));
            CHECK(ct_start_with(1, r, r->bytes.data, r->bytes.len) == GZ_OK);
            CHECK(ct_start_with(1, r, b, at) == GZ_ERR_CORRUPT);            /* kills solo-s3-pair-output, solo-output-alone */
        }
    CHECK(pen && bare);
}

/* ---- the whole opening ----------------------------------------------------------------------------------------- */

#include "hostrec_chan.h"   /* the host's recovery reads and stops the node's own channel */

static void ct_open_both(const ct_world_t *w)
{
    static gz_sign_round_t dead;
    gz_node_t *h = N[0].n, *m = N[1].n;
    gz_sign_round_t *hr = &h->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    slot_t *ms = &m->slots[gz_route_slot_by_scope(m, w->scope)];
    gz_outpoint_t fo;
    gz_ct_t e;
    uint8_t d, o1[1024], o2[1024];
    size_t n1, n2, s0;
    lt_key_t hk;
    wconn_t *cn = NULL;
    memset(CT_SG, 0, sizeof CT_SG);
    memset(&dead, 0, sizeof dead);
    whost(&hk);
    for (int i = 0; i < 64; i++)
        if (C[i].used && C[i].node == 1 && C[i].up == 1) cn = &C[i];
    CHECK(h->chp && m->chp && cn);
    if (!h->chp || !m->chp || !cn) return;
    CT_LINK[1] = cn->mlink;
    CT_LINK[0] = h_link(hk.pub, cn->mlink.local.key);
    m->api.have_cond = 1;
    m->api.cond.max_channel_feerate = 5000;
    ms->cond.max_channel_feerate = 5000;
    memcpy(hr, w->r, sizeof *hr);
    hr->me = 0;
    w_tip(0, 1000);
    w_tip(1, 1000);
    ct_expect(w, &e, &d);
    CHECK(e.capacity == h->slots[gz_route_slot_by_scope(h, w->scope)].lobby.h.terms.channel_sat + 253u);
    memcpy(CT_ID, ZD_T.node[w->leaf].txid, 32);
    memcpy(fo.txid, w->r->def.funding_txid, 32);
    fo.vout = w->r->def.funding_vout;

    ct_ack_depth(w, 0);                              /* no reservation: no ack */
    CHECK(ct_reserve(0, w, 0, &CT_C[0]) == 200 && ct_reserve(1, w, d, &CT_C[1]) == 200);
    ct_ack_depth(w, 1);
    ct_hostile_place(0, w, &fo);
    ct_hostile_place(1, w, &fo);

    /* both open it; the member first, so that the host's open_channel finds it */
    CHECK(ct_open(1, w, &fo) == 200);
    s0 = NSENT;
    CHECK(ct_open(0, w, &fo) == 200);
    for (int n = 0; n <= 1; n++) {
        const chp_chan_t *k = ct_chan(n);
        CHECK(k && k->active && k->ct.factory);
        if (!k || !k->active) return;
        CHECK(k->ct.d == d && k->ct.n == e.n && k->ct.end_height == w->r->def.end_height && k->ct.path_seq1 == 1);   /* kills b9c-end-height */
        CHECK(k->ct.force_by == e.force_by && k->ct.stop_credit == e.stop_credit && k->ct.stop_bound == e.stop_bound);
        CHECK(k->ct.fwd_delta == e.fwd_delta && k->ct.min_expiry_delta == e.min_expiry_delta);
        CHECK(k->funding_amount == e.capacity && k->e.cfg.base.payout_reserve == 253 && k->e.cfg.base.commit_feerate == 100);   /* kills b9c-reserve-standin */
        CHECK(k->leaf_len == ZD_T.node[w->leaf].tx_len && !memcmp(k->leaf, ZD_T.node[w->leaf].tx, k->leaf_len));
        /* the payment engine's view: the factory's dates and path, and still no balance (S-B, S-C, MT-58) */
        {
            const gz_pay_chan_t *pc = &N[n].n->chp->pay.cfg.ch[k - N[n].n->chp->ch];
            CHECK(pc->n == e.n && pc->path_seq1 == 1 && pc->fwd_delta == e.fwd_delta);   /* kills b9c-pay-n, b9c-pay-path-zero */
            CHECK(pc->host_stop_credit == (n == 1 ? e.stop_bound : e.stop_credit));      /* kills b9c-pay-stop-zero */
            CHECK(pc->host_force_by == e.force_by);
            CHECK(pc->payment_min_sat == 1 && pc->payment_max_sat == e.capacity && pc->max_in_flight_sat == e.capacity);
            CHECK(pc->design2 == 0 && k->e.cfg.host_stop_credit == 1);
        }
    }
    /* kills b9c-expiry-standin, node-i2-standin */
    CHECK(ct_chan(1)->e.cfg.min_expiry_delta == e.min_expiry_delta && ct_chan(1)->e.cfg.accept_delta == e.accept_delta);

    /* T7: the host's open_channel says exit.md 4.4's dates, from E */
    n1 = ct_sent(0, s0, 1024, o1, sizeof o1);
    CHECK(n1 > 0);
    {
        gz_bytes_t v = {NULL, 0};
        CHECK(gz_rec_find((gz_bytes_t){o1, n1}, 36, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == e.force_by);
        CHECK(gz_rec_find((gz_bytes_t){o1, n1}, 38, &v) == 1 && v.len == 4 && gz_get_u32(v.data) == e.stop_credit);
        CHECK(gz_rec_find((gz_bytes_t){o1, n1}, 26, &v) == 1 && v.len == 8 && gz_get_u64(v.data) == 1000u * e.capacity);
        CHECK(gz_rec_find((gz_bytes_t){o1, n1}, 32, &v) == 1 && v.len == 2 && gz_get_u16(v.data) == e.fwd_delta);
    }
    for (size_t k = 0; k < NQ; k++)   /* the messages go by hand from here */
        if (Q[k].rec && Q[k].kind >= 1024 && Q[k].kind <= 1052) { free(Q[k].rec); Q[k].rec = NULL; }
    ct_hostile_open(1, 1024, o1, n1, w->scope);
    s0 = NSENT;
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    n2 = ct_sent(1, s0, 1026, o2, sizeof o2);
    CHECK(n2 > 0 && !ct_chan(1)->e.p.failed);
    CHECK(ct_u64(o2, n2, 34) == 0 && ct_u64(o1, n1, 34) == 0);   /* no host reserve required: none said */
    CHECK(ct_chan(1)->open_force_by == e.force_by && ct_chan(1)->open_stop_credit == e.stop_credit);
    for (size_t k = 0; k < NQ; k++)
        if (Q[k].rec && Q[k].kind >= 1024 && Q[k].kind <= 1052) { free(Q[k].rec); Q[k].rec = NULL; }
    ct_hostile_open(0, 1026, o2, n2, w->scope);
    CHECK(CT_SG[0].signed_other == 0 && CT_SG[1].signed_other == 0);
    w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);
    for (int i = 0; i < 6; i++) w_turn();             /* funding_created, funding_signed, channel_ready */

    /* commitment 0 on both sides, over the factory's own amounts: the host all, the member 0 */
    for (int n = 0; n <= 1; n++) {
        const chp_chan_t *k = ct_chan(n);
        CHECK(!k->e.p.failed && k->e.p.own_n == 0 && k->e.p.other_n == 0);
        CHECK(CT_SG[n].signed_other == 1 && CT_SG[n].last.funding_amount == e.capacity &&
              CT_SG[n].last.payout_reserve == 253 && CT_SG[n].last.member_balance == 0 && CT_SG[n].last.W == 144 &&
              CT_SG[n].last.W_host == 144 && CT_SG[n].last.claim_delay == CT_D && CT_SG[n].last.commit_feerate == 100);
        CHECK(gz_che_member_balance(&k->e) == 0);
    }
    if (ct_chan(1)->e.p.own_n != 0 || ct_chan(0)->e.p.own_n != 0) return;
    CHECK(!memcmp(ct_chan(0)->snap.own_txid, ct_chan(1)->snap.other_txid, 32) &&
          !memcmp(ct_chan(1)->snap.own_txid, ct_chan(0)->snap.other_txid, 32));   /* the same two transactions */
    ct_journal(0, &fo);
    ct_journal(1, &fo);
    ct_dates(&e);
    ct_restarts(0, w, &e);
    ct_restarts(1, w, &e);
    ct_in_flight(&e);
    ct_offer(w, &e);
    ct_pair_output();
    CT_CN = cn;
    ct_rec(w);
    ct_no_tip();
    ct_no_tip_restart((int)(2u * w->seat));   /* last: the member's node is gone after it */
    memcpy(hr, &dead, sizeof *hr);
}

/* A path whose bytes say another nSequence, or a leaf that is not the factory's amount: no terms (PM-2; C8). */
static void ct_tree(const ct_world_t *w)
{
    gz_tree_proposal_t p;
    gz_tree_params_t prm = *w->prm;
    gz_ct_t t;
    int leaf, kick;
    const uint32_t m = w->seat - 1u;
    memset(&p, 0, sizeof p);
    p.has_distribution = 1;
    p.end_height = w->r->def.end_height;
    p.tree_feerate = prm.tree_feerate;
    gz_ct_constants(&t);
    CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);   /* no D: no terms */
    gz_ct_constants(&t);
    t.claim_delay = 144;
    CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) == NULL && leaf == w->leaf && t.path_seq1 == 1);
    for (int i = w->leaf; i >= 0; i = ZD_T.node[i].parent) {   /* each step's own: input 0's sequence, bytes 42 to 45 */
        ZD_T.node[i].tx[42] ^= 2;
        gz_ct_constants(&t);
        t.claim_delay = 144;
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL && t.path_seq1 == 0);   /* kills b9c-path-constant */
        ZD_T.node[i].tx[42] ^= 2;
    }
    {   /* a second input on the leaf's transaction, both at nSequence 1: not the tree's shape */
        static uint8_t keep[sizeof ZD_T.node[0].tx];
        uint8_t *tx = ZD_T.node[w->leaf].tx;
        const size_t len = ZD_T.node[w->leaf].tx_len;
        CHECK(tx[4] == 1 && len + 41 <= sizeof keep);
        memcpy(keep, tx, sizeof keep);
        memmove(tx + 46 + 41, tx + 46, len - 46);
        memcpy(tx + 46, keep + 5, 41);
        tx[4] = 2;
        ZD_T.node[w->leaf].tx_len += 41;
        gz_ct_constants(&t);
        t.claim_delay = 144;
        CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL && t.path_seq1 == 0);   /* kills b9c-path-inputs */
        memcpy(tx, keep, sizeof keep);
        ZD_T.node[w->leaf].tx_len -= 41;
    }
    prm.capacity++;
    CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);   /* kills b9c-capacity-unchecked */
    prm.capacity--;
    p.tree_feerate++;
    CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);
    p.tree_feerate--;
    p.has_distribution = 0;
    CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, m, &t, &leaf, &kick) != NULL);   /* kills b9c-interim-terms */
    p.has_distribution = 1;
    CHECK(gz_ct_of_tree(&ZD_T, &p, &prm, 3, &t, &leaf, &kick) != NULL);
}

static void ct_body(const ct_world_t *w)
{
    ct_tree(w);
    ct_open_both(w);
}

/* ---- the opt-in host reserve (terms.md 4.2a; HH-41) -------------------------------------------------------------- */

/* Member 1 requires it, at a planning rate of 10 sat/vB; the others do not. */
static void ct_require_reserve(void)
{
    gz_lobby_conditions_t c;
    memset(&c, 0, sizeof c);
    c.require_host_reserve = 1;
    c.max_channel_feerate = 5000;
    c.limits.planning_feerate = 10000;
    CHECK(set_cond(1, NULL, &c, 0, NULL, 0) == 200);
}

static void ct_quiet(void)   /* the opening's messages go by hand */
{
    for (size_t k = 0; k < NQ; k++)
        if (Q[k].rec && Q[k].kind >= 1024 && Q[k].kind <= 1052) { free(Q[k].rec); Q[k].rec = NULL; }
}

/* The channel_reserve records of node n's journal; the last one's value. */
static int ct_evidence(int n, uint64_t *said)
{
    int found = 0;
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            const gz_record_t *r = &N[n].batches[b].recs[k];
            if (r->type != 0x00050024u) continue;
            found++;
            *said = ct_u64(r->bytes.data, r->bytes.len, 4);
        }
    return found;
}

/* The last channel_reserve record of node n's journal, or NULL. */
static gz_record_t *ct_evidence_rec(int n)
{
    gz_record_t *last = NULL;
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++)
            if (N[n].batches[b].recs[k].type == 0x00050024u) last = &N[n].batches[b].recs[k];
    return last;
}

/* Node n's journal with one more record at the end of its last batch: what its start says. */
static gz_status_t ct_start_plus(int n, const gz_record_t *extra)
{
    h_batch_t *bt = &N[n].batches[N[n].n_batches - 1];
    const size_t nr = bt->n;
    gz_record_t *was = bt->recs, *two = calloc(nr + 1, sizeof *two);
    chp_chan_t *k;
    gz_status_t st;
    memcpy(two, was, nr * sizeof *two);
    two[nr] = *extra;
    bt->recs = two;
    bt->n = nr + 1;
    st = ct_replay(n, N[n].n_batches, &k);
    ct_replay_end();
    bt->recs = was;
    bt->n = nr;
    free(two);
    return st;
}

/* The host as it was before a message (its channels, the penalty file) and its journal cut back to b0 batches. */
static void ct_back(gz_node_t *h, const chp_t *was, const gz_chw_file_t *file, size_t b0)
{
    *h->chp = *was;
    *ct_chan(0)->file = *file;
    while (N[0].n_batches > b0) {
        h_batch_t *x = &N[0].batches[--N[0].n_batches];
        for (size_t r = 0; r < x->n; r++) free((void *)(uintptr_t)x->recs[r].bytes.data);
        free(x->recs);
        memset(x, 0, sizeof *x);
    }
}

/* Both sides sign until neither has anything left to sign. */
static void ct_sign_both(gz_che_t *h, gz_che_t *m, gz_che_out_t *out)
{
    for (int k = 0, any = 1; k < 6 && any; k++) {
        any = 0;
        if (gz_che_commit(h, out) == GZ_CHE_OK) { ct_pass(h, m, out, 0); any = 1; }
        if (gz_che_commit(m, out) == GZ_CHE_OK) { ct_pass(m, h, out, 0); any = 1; }
    }
}

/* gz_che_add by a host that keeps no rule of its own first (rev450c M1: rule 39 would stop it short of the line): the
 * payment in its log and the message to the member. It keeps what its next commitment cannot do without: 1,000 sat,
 * far under the reserve, for the fee, the anchor and dust. */
static int ct_rogue_add(gz_che_t *h, uint64_t amount, const uint8_t hash[32], uint32_t cltv, gz_che_out_t *out)
{
    gz_che_upd_t *u;
    gz_che_msg_t *m;
    uint64_t left = h->p.own_state.funding_amount - h->p.own_state.member_balance;
    for (uint32_t k = 0; k < h->p.own_state.n_htlcs; k++) left -= h->p.own_state.htlcs[k].amount;
    if (h->p.n_upd == GZ_CHE_MAX_UPD || left < amount + 1000u) return GZ_CHE_E_REFUSED;
    u = &h->p.upd[h->p.n_upd++];
    memset(u, 0, sizeof *u);
    u->kind = GZ_CHE_ADD;
    u->from = GZ_CH_SIDE_HOST;
    u->id = h->p.next_id++;
    u->amount = amount;
    u->cltv = cltv;
    memcpy(u->hash, hash, 32);
    out->n = 1;
    memset(&out->act[0], 0, sizeof out->act[0]);
    out->act[0].kind = GZ_CHE_ACT_SEND;
    m = &out->act[0].msg;
    m->type = GZ_CHE_MSG_ADD;
    m->id = u->id;
    m->amount = amount;
    m->cltv = cltv;
    memcpy(m->hash, hash, 32);
    return GZ_CHE_OK;
}

/* A host that takes no notice of the join's record 10 (its engine told of none) pays the member all it will keep: 500
 * sat at a time, then less, down to the last sat (small ones, which need no second-stage signature of the stand-in
 * signer; test_channel_limits.c has the large ones, with real signatures). Each is committed and released. What the
 * member's own channel, as its node set it up, ever signs for that host, judged by amounts: the least the host has to
 * lose in any commitment the member signed for it. The engines alone, as in ct_in_flight. */
static uint64_t CT_OWED;   /* the most the member's end-date walk would have read (gz_chp_owed) after any step of ct_grind */
static void ct_owed(const gz_che_persist_t *p)
{
    static gz_che_persist_t was;
    chp_chan_t *k = ct_chan(1);
    gz_outpoint_t op;
    uint64_t b = 0;
    memcpy(op.txid, k->chan_txid, 32);
    op.vout = k->chan_vout;
    was = k->e.p;
    k->e.p = *p;
    CHECK(gz_chp_owed(N[1].n, k->scope, &op, &b) == 1);
    k->e.p = was;
    if (b > CT_OWED) CT_OWED = b;
}

static uint64_t ct_grind(const gz_ct_t *e)
{
    static gz_che_t h, m;
    static gz_che_out_t out;
    static gz_che_ladder_t lad;
    static gz_ch_commit_t held;
    const uint64_t sat = e->capacity - 253u;
    uint64_t least = sat, step = 500;
    uint8_t pre[32], hash[32];
    uint32_t i;
    gz_che_env_t env = ct_chan(1)->e.env;
    h = ct_chan(0)->e;
    m = ct_chan(1)->e;
    h.cfg.host_reserve = 0;
    m.cfg.host_stop_credit = gz_ct_stop(&ct_chan(1)->ct, 1);
    h.cfg.gate_passed = m.cfg.gate_passed = 1;
    h.cfg.gate = m.cfg.gate = ct_gate;
    h.cfg.balance_cap = m.cfg.balance_cap = sat;
    env.hold = 0;
    env.fee_high = 0;
    env.pkg_ok = 1;
    env.copy_any = 1;
    env.tip = 1000;
    memset(pre, 0x17, 32);
    CT_OWED = 0;
    for (i = 0; i < 900 && step; i++) {
        const uint64_t id = h.p.next_id;              /* the host's ids leave gaps at what it took back (7.4) */
        uint64_t left;
        int rc;
        env.copy_through = m.p.other_revoked;
        gz_che_set_env(&h, &env);
        gz_che_set_env(&m, &env);
        gz_put_u32(pre, i);
        gz_ch_sha256(pre, 32, hash);
        rc = gz_che_offer_waits(&h) ? GZ_CHE_E_WAIT : ct_rogue_add(&h, step, hash, env.tip + 1000, &out);
        if (rc == GZ_CHE_E_WAIT) {                    /* a refusal's round still open: closed first, the same step again */
            ct_sign_both(&h, &m, &out);
            continue;
        }
        if (rc != GZ_CHE_OK) { step /= 2; continue; }   /* its own floor */
        ct_pass(&h, &m, &out, 0);
        ct_sign_both(&h, &m, &out);
        ct_owed(&m.p);
        if (m.p.other_state.n_htlcs == 0) {
            step /= 2;                                /* the member refused it */
        } else {
            env.copy_through = m.p.other_revoked;
            gz_che_set_env(&m, &env);
            CHECK(gz_ch_build_commitment(m.cfg.ctx, &m.p.other_state, GZ_CH_SIDE_HOST, &held) == GZ_CH_OK);
            memcpy(m.p.other_txid, held.txid, 32);
            out.j1 = &lad;
            CHECK(gz_che_fulfill(&m, id, pre, &out) == GZ_CHE_OK);
            ct_pass(&m, &h, &out, 0);
            ct_sign_both(&h, &m, &out);
            ct_owed(&m.p);
        }
        CHECK(!h.p.failed && !m.p.failed);
        if (h.p.failed || m.p.failed) break;
        left = sat - m.p.other_state.member_balance;
        for (uint32_t k = 0; k < m.p.other_state.n_htlcs; k++) left -= m.p.other_state.htlcs[k].amount;
        if (left < least) least = left;
    }
    CHECK(step == 0);
    return least;
}

/* Node n's journal started again with the round held: the saved reserve is one of the channel's terms and is compared
 * with the join's of the seat that signed the round, as the rest are with the tree. Another value, either way, and the
 * channel is not set up: nothing is bound, so nothing is signed. A member's seat given up with its key epoch has no
 * join left: the saved value stands. */
static void ct_reserve_at_start(int n, const ct_world_t *w)
{
    chp_chan_t *k;
    CHECK(ct_replay(n, N[n].n_batches, &k) == GZ_OK && k != NULL);
    if (k) {
        gz_node_t *c = N[SCRATCH].n;
        slot_t *s = &c->slots[gz_route_slot_by_scope(c, w->scope)];
        const gz_ct_t was = k->ct;
        uint64_t *join = &s->lobby.m.host_reserve;
        memcpy(&c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], &N[n].n->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], sizeof(gz_sign_round_t));
        for (uint16_t i = 0; n == 0 && i < s->lobby.h.n_seats; i++)
            if (s->lobby.h.seats[i].has_host_reserve) join = &s->lobby.h.seats[i].host_reserve;
        CHECK(was.host_reserve == 2337 && *join == 2337);
        CHECK(zd_start(c) == GZ_OK && zd_line("chan-resumed", "") && !zd_line("chan-terms-refused", ""));
        for (int i = 0; i < 5; i++) {
            static const uint64_t saved[] = {0, 2336, 2338, 2337, 2337}, seat[] = {2337, 2337, 2337, 0, 2338};
            const uint32_t bound = CT_SG[n].bound;
            k->active = 0;
            k->ct = was;
            k->ct.host_reserve = saved[i];
            *join = seat[i];
            CHECK(zd_start(c) == GZ_OK && zd_line("chan-terms-refused", "why=reserve") && !zd_line("chan-resumed", ""));   /* Kills hostres-start-same */
            CHECK(!k->active && CT_SG[n].bound == bound);
        }
        k->ct = was;
        if (n == 1) {
            *join = 0;
            s->lobby.m.joined = 0;
            CHECK(zd_start(c) == GZ_OK && zd_line("chan-resumed", "") && !zd_line("chan-terms-refused", ""));   /* Kills hostres-start-no-seat */
            CHECK(k->ct.host_reserve == 2337 && k->e.cfg.host_reserve == 2337);
        }
    }
    ct_replay_end();
}

/* Field 46 of the lobby in slot i of node n as the program is shown it now: its value, or UINT64_MAX for none. */
static uint64_t ct_shown(int n, int i)
{
    static gz_action_t slot[16];
    static uint8_t bytes[1 << 16];
    gz_action_list_t l;
    gz_bytes_t f = {NULL, 0};
    const wview_t *vw;
    gz_action_list_init(&l, slot, 16, bytes, sizeof bytes);
    CHECK(gz_view_slot(N[n].n, i, 1, &l) == GZ_OK);
    for (size_t k = 0; k < l.count; k++)
        if (slot[k].kind == GZ_ACTION_NOTIFY && (slot[k].u.notify.code >> 16) == 1)
            view_keep(n, (uint16_t)(slot[k].u.notify.code & 0xffff), slot[k].u.notify.bytes);
    vw = view_of(n, GZ_VIEW_LOBBY, N[n].n->slots[i].view.local_id);
    CHECK(vw != NULL);
    if (!vw || !vf(vw, GZ_VLB_HOST_RESERVE, &f)) return UINT64_MAX;
    CHECK(f.len == 8);
    return f.len == 8 ? gz_get_u64(f.data) : UINT64_MAX;
}

static void ct_reserve_body(const ct_world_t *w)
{
    static gz_sign_round_t dead;
    static chp_t was;
    static gz_chw_file_t file;
    gz_node_t *h = N[0].n, *m = N[1].n;
    gz_sign_round_t *hr = &h->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    const int sl = gz_route_slot_by_scope(h, w->scope), sm = gz_route_slot_by_scope(m, w->scope);
    gz_lobby_seat_t *seat = NULL;
    gz_outpoint_t fo;
    gz_ct_t e;
    uint8_t d, o1[1024], o2[1024], b[1024];
    size_t n1, n2, s0;
    uint64_t said = 0;
    lt_key_t hk;
    wconn_t *cn = NULL;
    memset(CT_SG, 0, sizeof CT_SG);
    memset(&dead, 0, sizeof dead);
    whost(&hk);
    for (int i = 0; i < 64; i++)
        if (C[i].used && C[i].node == 1 && C[i].up == 1) cn = &C[i];
    CHECK(h->chp && m->chp && cn && sl >= 0 && sm >= 0);
    if (!h->chp || !m->chp || !cn || sl < 0 || sm < 0) return;
    CT_LINK[1] = cn->mlink;
    CT_LINK[0] = h_link(hk.pub, cn->mlink.local.key);

    /* the member's seat at both: 2,337, C_leaf at 10 sat/vB (R 0.1); the others none */
    for (uint16_t i = 0; i < h->slots[sl].lobby.h.n_seats; i++) {
        gz_lobby_seat_t *s = &h->slots[sl].lobby.h.seats[i];
        if (!memcmp(s->ckey, m->slots[sm].lobby.m.ckey, 33)) seat = s;
        else CHECK(!s->has_host_reserve && s->host_reserve == 0);
    }
    CHECK(seat && seat->has_host_reserve && seat->host_reserve == 2337);
    CHECK(m->slots[sm].lobby.m.has_host_reserve && m->slots[sm].lobby.m.host_reserve == 2337);
    if (!seat) return;
    {   /* the person plans at 50 sat/vB, then drops the setting, before the channel opens: this seat's stays (test 38) */
        gz_lobby_conditions_t c;
        const uint8_t off = GZ_TT_FIT_HOST_RESERVE;
        memset(&c, 0, sizeof c);
        c.require_host_reserve = 1;
        c.max_channel_feerate = 5000;
        c.limits.planning_feerate = 50000;
        CHECK(set_cond(1, NULL, &c, 1, NULL, 0) == 200);
        {   /* the view's field 46 under the new rate: still the seat's 2,337, not 11,737 */
            const wview_t *vw = view_of(1, GZ_VIEW_LOBBY, m->slots[sm].view.local_id);
            gz_bytes_t f46 = {NULL, 0};
            CHECK(vw && vf(vw, GZ_VLB_HOST_RESERVE, &f46) && f46.len == 8 && gz_get_u64(f46.data) == 2337);   /* Kills hostres-view-joined */
        }
        c.require_host_reserve = 0;
        CHECK(set_cond(1, "CondReserveOffNo01", &c, 2, NULL, 0) == 409);
        CHECK(set_cond(1, "CondReserveOff0001", &c, 2, &off, 1) == 200);
        CHECK(!m->slots[sm].lobby.m.ended && m->slots[sm].lobby.m.host_reserve == 2337);
        {   /* what the person is shown (the view's field 46): the seat's own value, whatever the setting is now */
            const wview_t *vw = view_of(1, GZ_VIEW_LOBBY, m->slots[sm].view.local_id);
            gz_bytes_t f46 = {NULL, 0};
            CHECK(vw && vf(vw, GZ_VLB_HOST_RESERVE, &f46) && f46.len == 8 && gz_get_u64(f46.data) == 2337);   /* Kills hostres-view-seat */
        }
    }
    {   /* D-hostres-4: a lobby whose join is not sent yet. The person's setting and rate saved since it was opened, one
         * way only: turned on, or its rate, reaches the join; turned off, the lobby's own copy stands */
        slot_t *x = &m->slots[sm], keep_x;
        const gz_lobby_conditions_t ac = m->api.cond;
        const uint32_t av = m->api.cond_version;
        uint32_t rate = 0;
        keep_x.cond = x->cond;
        keep_x.cond_seen = x->cond_seen;
        CHECK(m->api.have_cond && x->lobby.m.reserve_now && x->lobby.m.reserve_ctx == x);
        memset(&x->cond, 0, sizeof x->cond);
        x->cond.limits.planning_feerate = 10000;
        x->cond_seen = 5;
        m->api.cond.require_host_reserve = 1;
        m->api.cond.limits.planning_feerate = 50000;
        m->api.cond_version = 6;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 50000);      /* Kills hostres-at-join-copy */
        m->api.cond_version = 5;                                            /* nothing saved since: the copy */
        CHECK(x->lobby.m.reserve_now(x, &rate) == 0 && rate == 10000);      /* Kills hostres-at-join-same */
        m->api.cond_version = 6;
        x->cond.require_host_reserve = 1;
        m->api.cond.require_host_reserve = 0;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 10000);      /* Kills hostres-at-join-off */
        /* rev450a L1: on in both. A rate lowered since is a loosening and does not reach the copy; a raised one
         * does; 0 is the default, 10 sat/vB, on either side */
        x->cond.limits.planning_feerate = 50000;
        m->api.cond.require_host_reserve = 1;
        m->api.cond.limits.planning_feerate = 10000;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 50000);      /* Kills hostres-at-join-lower */
        m->api.cond.limits.planning_feerate = 0;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 50000);
        m->api.cond.limits.planning_feerate = 50001;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 50001);      /* Kills hostres-at-join-higher */
        x->cond.limits.planning_feerate = 0;
        m->api.cond.limits.planning_feerate = 9999;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 0);          /* Kills hostres-at-join-default */
        m->api.cond.limits.planning_feerate = 10001;
        CHECK(x->lobby.m.reserve_now(x, &rate) == 1 && rate == 10001);
        /* what the person is shown while the join is not sent (the view's field 46): the reserve that join would
         * declare, by the same setting and rate, not a seat's saved one; off, none (rev450g L1) */
        m->api.cond_version = 5;
        x->cond.limits.planning_feerate = 10000;
        x->lobby.m.joined = 0;
        x->lobby.m.host_reserve = 1;
        CHECK(ct_shown(1, sm) == 2337);                                     /* Kills hostres-view-unjoined */
        x->cond.limits.planning_feerate = 50000;
        CHECK(ct_shown(1, sm) == 11737);                                    /* Kills hostres-view-unjoined-rate */
        x->cond.require_host_reserve = 0;
        CHECK(ct_shown(1, sm) == UINT64_MAX);
        x->lobby.m.joined = 1;
        x->lobby.m.host_reserve = 2337;
        CHECK(ct_shown(1, sm) == 2337);                                     /* joined: its seat's own again */
        x->cond = keep_x.cond;
        x->cond_seen = keep_x.cond_seen;
        m->api.cond = ac;
        m->api.cond_version = av;
    }

    m->api.have_cond = 1;
    m->api.cond.max_channel_feerate = 5000;
    m->slots[sm].cond.max_channel_feerate = 5000;
    memcpy(hr, w->r, sizeof *hr);
    hr->me = 0;
    w_tip(0, 1000);
    w_tip(1, 1000);
    ct_expect(w, &e, &d);
    memcpy(CT_ID, ZD_T.node[w->leaf].txid, 32);
    memcpy(fo.txid, w->r->def.funding_txid, 32);
    fo.vout = w->r->def.funding_vout;
    CHECK(ct_reserve(0, w, 0, &CT_C[0]) == 200 && ct_reserve(1, w, d, &CT_C[1]) == 200);

    /* a value no join left, or a seat that is not the round's: no channel, never one with none required */
    seat->host_reserve = 50001;
    ct_refused_open(0, w, &fo, "why=reserve");                              /* Kills hostres-open-cap */
    seat->host_reserve = 2337;
    seat->ckey[5] ^= 1;
    ct_refused_open(0, w, &fo, "why=seat");                                 /* Kills hostres-open-seat */
    seat->ckey[5] ^= 1;
    m->slots[sm].lobby.m.ckey[5] ^= 1;
    ct_refused_open(1, w, &fo, "why=seat");                                 /* Kills hostres-open-member-seat */
    m->slots[sm].lobby.m.ckey[5] ^= 1;

    CHECK(ct_open(1, w, &fo) == 200);
    s0 = NSENT;
    CHECK(ct_open(0, w, &fo) == 200);
    for (int n = 0; n <= 1; n++) {
        const chp_chan_t *k = ct_chan(n);
        CHECK(k && k->active && k->ct.host_reserve == 2337 && k->e.cfg.host_reserve == 2337);   /* Kills hostres-now-rate */
        if (!k || !k->active) return;
    }
    n1 = ct_sent(0, s0, 1024, o1, sizeof o1);
    CHECK(n1 > 0 && ct_u64(o1, n1, 34) == 0);                               /* the host asks none of the member */
    ct_quiet();
    s0 = NSENT;
    w_msg(1, &CT_LINK[1], 1024, w->scope, o1, n1);
    n2 = ct_sent(1, s0, 1026, o2, sizeof o2);
    CHECK(n2 > 0 && ct_u64(o2, n2, 34) == 2337);                            /* Kills hostres-accept-record */
    ct_quiet();

    /* a member whose accept_channel says another value than its join: nothing is refused; it is kept as evidence,
     * once, and the larger of the two is what the host offers up to */
    was = *h->chp;
    file = *ct_chan(0)->file;
    {
        static const uint64_t other[] = {0, 2336, 2338, 50001, UINT64_MAX};
        for (size_t i = 0; i < sizeof other / sizeof other[0]; i++) {
            const size_t m0 = h_mark(&N[0]), b0 = N[0].n_batches;
            const uint64_t larger = other[i] > 2337 ? other[i] : 2337;
            chp_chan_t *k = ct_chan(0), *back;
            memcpy(b, o2, n2);
            ct_add(b, n2, 34, (int64_t)(other[i] - 2337));
            CHECK(ct_u64(b, n2, 34) == other[i]);
            s0 = NSENT;
            w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
            CHECK(!k->e.p.failed && ct_sent(0, s0, 1028, b, sizeof b) > 0);  /* Kills hostres-host-aborts */
            CHECK(h_said(&N[0], m0, "chan-reserve-differs"));
            CHECK(k->e.cfg.host_reserve == larger);                         /* Kills hostres-larger-live */
            CHECK(ct_evidence(0, &said) == 1 && said == other[i]);          /* Kills hostres-evidence-saved */
            ct_quiet();
            CHECK(ct_replay(0, N[0].n_batches, &back) == GZ_OK && back && back->active);
            if (back) CHECK(back->ct.host_reserve == 2337 && back->said_have && back->said_reserve == other[i] &&
                            back->e.cfg.host_reserve == larger);            /* Kills hostres-larger-restart */
            ct_replay_end();
            {   /* the record at a start (journal.md 0x00050024): one a channel, only a value that differs from the
                 * join's, only at the host */
                static uint8_t sb[128];
                gz_record_t *ev = ct_evidence_rec(0);
                gz_bytes_t f4 = {NULL, 0};
                CHECK(ev && ev->bytes.len <= sizeof sb && gz_rec_find(ev->bytes, 4, &f4) == 1 && f4.len == 8);
                if (ev && ev->bytes.len <= sizeof sb && f4.len == 8) {
                    chp_chan_t *mk = NULL;
                    CHECK(ct_start_plus(0, ev) == GZ_ERR_CORRUPT);                  /* Kills hostres-said-twice */
                    memcpy(sb, ev->bytes.data, ev->bytes.len);
                    gz_put_u64(sb + (f4.data - ev->bytes.data), 2337);
                    CHECK(ct_start_with(0, ev, sb, ev->bytes.len) == GZ_ERR_CORRUPT);   /* Kills hostres-said-equal */
                    CHECK(ct_replay(1, N[1].n_batches, &mk) == GZ_OK && mk);
                    ct_replay_end();
                    CHECK(ct_start_plus(1, ev) == GZ_ERR_CORRUPT);                  /* Kills hostres-said-member */
                }
            }
            ct_back(h, &was, &file, b0);
            CHECK(ct_evidence(0, &said) == 0);
        }
    }
    {   /* rev450a N1: only an accept_channel the engine takes is recorded. One that is dropped (the channel held)
         * or that fails the channel (the signer signs nothing) leaves no record and no larger value, and the next
         * one, with another value, is the one kept */
        const size_t b0 = N[0].n_batches;
        chp_chan_t *k = ct_chan(0);
        size_t m0 = h_mark(&N[0]);
        memcpy(b, o2, n2);
        ct_add(b, n2, 34, 5000 - 2337);
        {   /* held (rev206b L-1): the payment engine has state and could not be set up, so no channel runs bare */
            const int ready = h->chp->pay_ready;
            h->chp->pay_ready = 0;
            h->chp->pay_held = 1;
            w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
            h->chp->pay_held = 0;
            h->chp->pay_ready = ready;
        }
        CHECK(h_said(&N[0], m0, "why=pay_held") && !h_said(&N[0], m0, "chan-reserve-differs"));
        CHECK(!k->said_have && !k->said_unsaved && k->said_reserve == 0 && k->e.cfg.host_reserve == 2337 &&
              ct_evidence(0, &said) == 0);                                  /* Kills hostres-evidence-held, hostres-evidence-settle */
        memcpy(b, o2, n2);
        ct_add(b, n2, 34, 1);
        s0 = NSENT;
        w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
        CHECK(!k->e.p.failed && ct_sent(0, s0, 1028, b, sizeof b) > 0 && h_said(&N[0], m0, "accept=2338"));
        CHECK(k->said_have && k->said_reserve == 2338 && k->e.cfg.host_reserve == 2338 && ct_evidence(0, &said) == 1 &&
              said == 2338);
        ct_quiet();
        ct_back(h, &was, &file, b0);

        m0 = h_mark(&N[0]);
        memcpy(b, o2, n2);
        ct_add(b, n2, 34, 1);
        CT_SIGN_REFUSES = 1;
        w_msg(0, &CT_LINK[0], 1026, w->scope, b, n2);
        CT_SIGN_REFUSES = 0;
        CHECK(k->e.p.failed && h_said(&N[0], m0, "chan-failed") && !h_said(&N[0], m0, "chan-reserve-differs"));
        CHECK(!k->said_have && !k->said_unsaved && k->e.cfg.host_reserve == 2337);
        CHECK(N[0].n_batches > b0 && ct_evidence(0, &said) == 0);          /* Kills hostres-evidence-failed-saved */
        ct_quiet();
        ct_back(h, &was, &file, b0);
        CHECK(!ct_chan(0)->e.p.failed && ct_evidence(0, &said) == 0);
    }
    CT_SG[0].signed_other = 0;
    {
        const size_t m0 = h_mark(&N[0]);
        w_msg(0, &CT_LINK[0], 1026, w->scope, o2, n2);
        for (int i = 0; i < 6; i++) w_turn();
        CHECK(!h_said(&N[0], m0, "chan-reserve-differs") && ct_evidence(0, &said) == 0);   /* the join's own: nothing to keep */
    }
    CHECK(ct_chan(1)->e.p.own_n == 0 && ct_chan(0)->e.p.own_n == 0);
    if (ct_chan(1)->e.p.own_n != 0 || ct_chan(0)->e.p.own_n != 0) return;

    /* HH-41: whatever the host pays in, the member never signs it a commitment with less than 2,337 of the host's own
     * left; with no reserve required, the same host gets one with less */
    if (w->seat == 1) {
        CHECK(e.capacity - 253u == 100000);
        CHECK(ct_grind(&e) == 2337);                                        /* test 35: exactly the line, and not one sat past it */
        CHECK(CT_OWED == 97663 && gz_xe_solo_race_cap(100000, 1, CT_OWED) == 2337);   /* so at the end date the reserve is there to bid */
        ct_chan(1)->e.cfg.host_reserve = 0;
        CHECK(ct_grind(&e) < 2337);
        ct_chan(1)->e.cfg.host_reserve = 2337;
    }

    /* each side's journal gives the value back at every restart, after the setting is long off; and only a value a
     * join can have */
    for (int n = 0; n <= 1; n++) {
        static uint8_t rb[256];
        gz_record_t *rec = NULL;
        gz_bytes_t v = {NULL, 0}, f = {NULL, 0};
        const size_t ob = ct_open_batch(n, &rec, &v);
        chp_chan_t *k;
        size_t len;
        if (!rec) return;
        for (size_t to = ob + 1; to <= N[n].n_batches; to++) {
            CHECK(ct_replay(n, to, &k) == GZ_OK && k && k->active);
            if (k) CHECK(k->ct.host_reserve == 2337 && k->e.cfg.host_reserve == 2337);   /* Kills hostres-restart */
            ct_replay_end();
        }
        CHECK(gz_rec_find(rec->bytes, 6, &f) == 1 && f.len == 8 && gz_get_u64(f.data) == 2337);
        len = rec->bytes.len;
        CHECK(len <= sizeof rb);
        for (int i = 0; i < 3; i++) {
            memcpy(rb, rec->bytes.data, len);
            gz_put_u64(rb + (f.data - rec->bytes.data), i == 0 ? 0 : i == 1 ? 50001 : 50000);
            CHECK(ct_start_with(n, rec, rb, len) == (i == 2 ? GZ_OK : GZ_ERR_CORRUPT));   /* Kills hostres-load-cap */
        }
        ct_reserve_at_start(n, w);
    }
    memcpy(hr, &dead, sizeof *hr);
}

static void test_chan_terms(void)
{
    ct_pure();
    CT_BODY = ct_body;
    for (uint32_t seat = 1; seat <= 3; seat++) zd_gate_at(seat);
    CT_D = W_CLAIM_DELAY = 180;   /* the longest D T1's life allows: the whole channel again under it */
    zd_gate_at(2);
    CT_D = W_CLAIM_DELAY = 144;
    CT_BODY = ct_reserve_body;
    CT_BEFORE_JOIN = ct_require_reserve;
    zd_gate_at(1);
    zd_gate_at(3);
    CT_BEFORE_JOIN = NULL;
    CT_BODY = NULL;
}
