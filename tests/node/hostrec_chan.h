/* The host's recovery and the node's own channel part (core/node/chanpart.c gz_chp_rec_*), over chan_terms.h's opened
 * channel: test_node_hostrec.c gives the recovery its channels by hand, here they are the node's.
 * Each mutant of tests/node/mutants.d/recslot.txt that ends here is named beside its assertion. */
#include "gazpacho/exit_force.h"

/* One call of a part on node n outside its run: its actions done, its save confirmed. */
#define CT_REC_DO(n, call) do { \
    gz_action_list_reset(&N[n].list); \
    CHECK((call) == GZ_OK); \
    h_execute(&N[n], &N[n].list); \
    h_confirm_all(&N[n]); } while (0)

/* The stand-in signer neither signs nor names the transactions: the txid of the member's commitment as built. */
static void ct_rec_name(chp_chan_t *k)
{
    static gz_ch_commit_t cm;
    CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.other_state, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    memcpy(k->e.p.other_txid, cm.txid, 32);
}

/* The host's own, named, and signed by `sk` for the output of `sk`'s key. */
static void ct_rec_sign(chp_chan_t *k, uint8_t script[34])
{
    static gz_ch_commit_t cm;
    secp256k1_context *s = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    secp256k1_keypair kp;
    secp256k1_xonly_pubkey pk;
    gz_ch_out_t spent;
    uint8_t sk[32], msg[32];
    memset(sk, 0x2a, 32);
    CHECK(secp256k1_keypair_create(s, &kp, sk) && secp256k1_keypair_xonly_pub(s, &pk, NULL, &kp));
    script[0] = 0x51;
    script[1] = 0x20;
    secp256k1_xonly_pubkey_serialize(s, script + 2, &pk);
    memset(&spent, 0, sizeof spent);
    spent.value = k->e.p.own_state.funding_amount;
    spent.len = 34;
    memcpy(spent.script, script, 34);
    CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.own_state, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
    memcpy(k->e.p.own_txid, cm.txid, 32);
    CHECK(gz_ch_sighash(&cm.tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK);
    CHECK(secp256k1_schnorrsig_sign32(s, k->e.p.own_sig, msg, &kp, NULL));
    secp256k1_context_destroy(s);
}

static void ct_rec_host(const ct_world_t *w)
{
    static gz_xhr_chan_t d;
    static gz_chhp_t hp;
    static gz_chhp_scratch_t hw;
    static uint8_t tx[GZ_CHHP_MAX_TX];
    chp_chan_t *k = NULL;
    uint8_t key[33], scope[32], script[34];
    size_t b0;
    CHECK(ct_replay(0, N[0].n_batches, &k) == GZ_OK && k != NULL);
    if (!k) { ct_replay_end(); return; }
    gz_node_t *c = N[SCRATCH].n;
    const uint32_t ch = (uint32_t)(k - c->chp->ch);
    memcpy(key, k->peer.key, 33);
    memcpy(scope, w->scope, 32);

    /* the member's commitments are told whatever the host's own is worth; a signature that is none: not publishable */
    memset(script, 0, sizeof script);
    ct_rec_name(k);
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, sizeof tx) == 1 && !d.present && !d.may_publish && !d.stopped);
    CHECK(d.n_theirs >= 1 && !memcmp(d.theirs[0].txid, k->e.p.other_txid, 32) && !d.theirs[0].revoked);
    CHECK(d.theirs[0].value > 0);
    ct_rec_sign(k, script);
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present && d.tx == tx && d.len > 0);
    CHECK(!memcmp(d.own_txid, k->e.p.own_txid, 32) && d.own_n == k->e.p.own_n && d.local_delay == 144);
    CHECK(d.may_publish == gz_pay_may_force(&c->chp->pay, ch) && d.may_publish);
    /* H22: a channel whose latest state a restore left unproven is never published */
    c->chp->pay.p.h22_stale = 1u << ch;
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present && !d.may_publish);   /* kills rec-h22 */
    c->chp->pay.p.h22_stale = 0;
    /* a buffer too short is no commitment */
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, 10) == 1 && !d.present && !d.may_publish);          /* kills rec-cap-tx */

    /* another member's key, another factory: not this channel, neither read nor stopped */
    b0 = N[SCRATCH].n_batches;
    key[5] ^= 1;
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, sizeof tx) == 0);                                   /* kills rec-chan-key */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &N[SCRATCH].list));
    key[5] ^= 1;
    scope[5] ^= 1;
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, sizeof tx) == 0);                                   /* kills rec-chan-scope */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &N[SCRATCH].list));
    scope[5] ^= 1;
    CHECK(!k->e.p.stopped && N[SCRATCH].n_batches == b0);

    /* the stop: saved, once, and still there after a start */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &N[SCRATCH].list));
    CHECK(k->e.p.stopped && N[SCRATCH].n_batches == b0 + 1);                                                 /* kills rec-stop-unsaved */
    CHECK(h_said(&N[SCRATCH], 0, "chan-stopped"));
    CHECK(gz_chp_rec_read(c, scope, key, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.stopped);                      /* kills rec-stop-unsaid */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &N[SCRATCH].list));
    CHECK(N[SCRATCH].n_batches == b0 + 1);                                                                   /* kills rec-stop-again */
    N[SCRATCH].incarnation++;
    h_new_node(&N[SCRATCH]);
    N[SCRATCH].n->cfg.tree_crypto = N[0].n->cfg.tree_crypto;
    LG_AT[SCRATCH] = 0;
    CHECK(w_start(SCRATCH) == GZ_OK);
    c = N[SCRATCH].n;
    CHECK(c->chp->ch[ch].used && c->chp->ch[ch].e.p.stopped);
    ct_replay_end();
}

/* The member: a line for the notice of its own channel's host, over that link and in that factory; else dropped. */
static void ct_rec_member(const ct_world_t *w)
{
    uint8_t b[GZ_XF_NOTICE_MSG_LEN];
    gz_event_t ev;
    gz_node_t *c = N[1].n;
    const size_t b0 = N[1].n_batches, s0 = NSENT;
    size_t at;
    CHECK(gz_xf_notice_msg_encode(1500, 2954, GZ_XF_WHY_CHANNEL_FAILED, b, sizeof b) == sizeof b);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    ev.u.message.link = CT_CN->mlink;
    ev.u.message.kind = GZ_XF_NOTICE_KIND;
    memcpy(ev.u.message.scope, w->scope, 32);
    ev.u.message.records.data = b;
    ev.u.message.records.len = sizeof b;
    at = N[1].n_log;
    CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
    CHECK(h_said(&N[1], at, "from=1500 by=2954 why=channel_failed") && !h_said(&N[1], at, "rec-notice-dropped"));
    at = N[1].n_log;
    ev.u.message.link.remote.key[7] ^= 1;                    /* another host */
    CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
    CHECK(h_said(&N[1], at, "rec-notice-dropped") && !h_said(&N[1], at, "from="));                           /* kills rec-notice-any-host */
    ev.u.message.link.remote.key[7] ^= 1;
    at = N[1].n_log;
    ev.u.message.scope[3] ^= 1;                              /* another factory */
    CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
    CHECK(h_said(&N[1], at, "rec-notice-dropped") && !h_said(&N[1], at, "from="));                           /* kills rec-notice-any-scope */
    ev.u.message.scope[3] ^= 1;
    at = N[1].n_log;
    ev.u.message.records.len--;
    CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
    CHECK(h_said(&N[1], at, "rec-notice-bad") && !h_said(&N[1], at, "from="));                               /* kills rec-notice-undecoded */
    /* a host takes none, its own channel's member or not */
    at = N[0].n_log;
    ev.u.message.records.len++;
    CT_REC_DO(0, gz_rec_message(N[0].n, &ev, &N[0].list));
    CHECK(h_said(&N[0], at, "rec-notice-dropped"));
    CHECK(N[1].n_batches == b0 && NSENT == s0 && !ct_chan(1)->e.p.stopped);   /* a hint: nothing saved, sent or stopped */
}

static void ct_rec(const ct_world_t *w)
{
    ct_rec_host(w);
    ct_rec_member(w);
}
