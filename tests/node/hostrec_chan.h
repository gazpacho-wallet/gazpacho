/* The host's recovery and the node's own channel part (core/node/chanpart.c gz_chp_rec_*), over chan_terms.h's opened
 * channel: test_node_hostrec.c gives the recovery its channels by hand, here they are the node's.
 * Each mutant of tests/node/mutants.d/recslot.txt that ends here is named beside its assertion. */
#include "gazpacho/exit_force.h"

/* One call of a part on node n outside its run: its actions done, its save confirmed. */
/* The notices of that list to what the person is shown, as a turn of the world gives them (w_exec). */
static void ct_rec_views(int n)
{
    const gz_action_list_t *l = &N[n].list;
    for (size_t i = 0; i < l->count; i++)
        if (l->slots[i].kind == GZ_ACTION_NOTIFY && (l->slots[i].u.notify.code >> 16) == 1)
            view_keep(n, (uint16_t)(l->slots[i].u.notify.code & 0xffff), l->slots[i].u.notify.bytes);
}

#define CT_REC_DO(n, call) do { \
    gz_action_list_reset(&N[n].list); \
    CHECK((call) == GZ_OK); \
    h_execute(&N[n], &N[n].list); \
    ct_rec_views(n); \
    h_confirm_all(&N[n]); } while (0)

/* The stand-in signer neither signs nor names the transactions: the txid of the member's commitment as built. */
static void ct_rec_name(chp_chan_t *k)
{
    static gz_ch_commit_t cm;
    CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.other_state, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    memcpy(k->e.p.other_txid, cm.txid, 32);
}

/* The host's own, named, and signed by a test key for the output of that key. */
static void ct_rec_sign(chp_chan_t *k, const char *label, uint8_t script[34])
{
    static gz_ch_commit_t cm;
    static lt_signer_t signer;
    gz_ch_out_t spent;
    uint8_t msg[32];
    lt_key(&signer.key[1], label);
    script[0] = 0x51;
    script[1] = 0x20;
    memcpy(script + 2, signer.key[1].pub + 1, 32);
    memset(&spent, 0, sizeof spent);
    spent.value = k->e.p.own_state.funding_amount;
    spent.len = 34;
    memcpy(spent.script, script, 34);
    CHECK(gz_ch_build_commitment(k->e.cfg.ctx, &k->e.p.own_state, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
    memcpy(k->e.p.own_txid, cm.txid, 32);
    CHECK(gz_ch_sighash(&cm.tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK);
    CHECK(lt_sign(&signer, 1, msg, k->e.p.own_sig));
}

/* One more version of the member's commitment, the member's balance moved by `by`: its txid and the host's part. */
static void ct_rec_version(const chp_chan_t *k, uint64_t by, gz_ch_state_t *st, gz_che_ver_t *v)
{
    static gz_ch_commit_t cm;
    uint32_t i;
    *st = k->e.p.other_state;
    st->member_balance += by;
    CHECK(gz_ch_build_commitment(k->e.cfg.ctx, st, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    for (i = 0; i < cm.tx.n_out && cm.kind[i] != GZ_CH_OUT_TO_REMOTE; i++) { }
    CHECK(i < cm.tx.n_out);
    memset(v, 0, sizeof *v);
    memcpy(v->txid, cm.txid, 32);
    v->vout = i;
    v->value = i < cm.tx.n_out ? cm.tx.out[i].value : 0;
    v->n_payments = cm.n_untrimmed;
}

/* Where the recovery is told of the commitment `txid`: its place among the member's, or -1. */
static int ct_rec_told(const gz_xhr_chan_t *d, const uint8_t txid[32])
{
    for (uint32_t i = 0; i < d->n_theirs && i < GZ_XHR_MAX_THEIRS; i++)
        if (!memcmp(d->theirs[i].txid, txid, 32)) return (int)i;
    return -1;
}

/* The host's update_fee by the test builds' command 0x7e92, on the scratch node: its answer. */
static int ct_rec_fee(uint64_t rate)
{
    uint8_t r[4];
    gz_put_u32(r, (uint32_t)rate);
    h_arg_t a[2] = {{12, CT_ID, 32}, {14, r, 4}};
    return w_cmd(SCRATCH, 0x7e92, a, 2);
}

/* The scratch node again from its own journal, as another build wrote its last record (`skew`) or as this one. */
static gz_node_t *ct_rec_restart(void)
{
    N[SCRATCH].incarnation++;
    h_new_node(&N[SCRATCH]);
    N[SCRATCH].n->cfg.tree_crypto = N[0].n->cfg.tree_crypto;
    LG_AT[SCRATCH] = 0;
    CHECK(w_start(SCRATCH) == GZ_OK);                                                     /* kills rec-ver-layout-unread, rec-ver-layout-size */
    return N[SCRATCH].n;
}

static void ct_rec_host(const ct_world_t *w)
{
    static gz_xhr_chan_t d;
    static gz_chhp_t hp;
    static gz_chhp_scratch_t hw;
    static uint8_t tx[GZ_CHHP_MAX_TX], tx0[GZ_CHHP_MAX_TX];
    static gz_ch_state_t vs;
    static gz_che_out_t fee_out;
    static gz_che_persist_t was;
    gz_che_ver_t first, mid;
    chp_chan_t *k = NULL, *q = NULL;
    gz_outpoint_t op;
    uint8_t key[33], scope[32], script[34];
    size_t b0, len0, s0;
    uint64_t rate0;
    int at;
    CHECK(ct_replay(0, N[0].n_batches, &k) == GZ_OK && k != NULL);
    if (!k) { ct_replay_end(); return; }
    gz_node_t *c = N[SCRATCH].n;
    const uint32_t ch = (uint32_t)(k - c->chp->ch);
    CHECK(memcmp(k->peer.key, k->other_factory, 33) != 0);   /* its link's key is another: the plan has the factory key */
    memcpy(key, k->other_factory, 33);
    memcpy(scope, w->scope, 32);
    memcpy(op.txid, k->chan_txid, 32);                       /* the output the plan names for this member */
    op.vout = k->chan_vout;

    /* the member's commitments are told whatever the host's own is worth; a signature that is none: not publishable */
    memset(script, 0, sizeof script);
    ct_rec_name(k);
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && !d.present && !d.may_publish && !d.stopped);
    CHECK(d.n_theirs >= 1 && !memcmp(d.theirs[0].txid, k->e.p.other_txid, 32) && !d.theirs[0].revoked);
    CHECK(d.theirs[0].value > 0);
    ct_rec_sign(k, "hostrec channel output", script);
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present && d.tx == tx && d.len > 0);
    CHECK(!memcmp(d.own_txid, k->e.p.own_txid, 32) && d.own_n == k->e.p.own_n && d.local_delay == 144);
    /* the commitment the recovery would publish holds the factory's own claim delay (term 44; this body runs at
     * D = 144 and at D = 180), and the host's delayed output waits W all the same: R4 counts 144 blocks, never D */
    CHECK(k->e.p.own_state.claim_delay == CT_D && k->e.cfg.base.claim_delay == CT_D && k->e.cfg.base.W == 144);
    CHECK(d.may_publish == gz_pay_may_force(&c->chp->pay, ch) && d.may_publish);
    /* H22: a channel whose latest state a restore left unproven is never published */
    c->chp->pay.p.h22_stale = 1u << ch;
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present && !d.may_publish);   /* kills rec-h22 */
    c->chp->pay.p.h22_stale = 0;
    /* a buffer too short is no commitment */
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, 10) == 1 && !d.present && !d.may_publish);          /* kills rec-cap-tx */

    /* rev443g M-1: a number of the member's commitment taken back twice (#442: two payments refused in one signed
     * batch, the refusals apart). The member holds the host's signature for the first version, the middle one and
     * the latest, and may publish any: the recovery is told of each with the host's own output on it, so the
     * middle one on chain reads member_commitment with its value, never unknown_spend. The stand-in signer signs
     * nothing, so the versions are put in the saved state by hand, as the engine keeps them (channel_hostpub). */
    ct_rec_version(k, 1000, &vs, &first);
    k->e.p.held_n = k->e.p.other_n;
    k->e.p.held_state = vs;
    memcpy(k->e.p.held_txid, first.txid, 32);
    ct_rec_version(k, 2000, &vs, &mid);
    k->e.p.held_more[0] = mid;
    k->e.p.n_held_more = 1;
    CHECK(mid.value > 0 && mid.value != first.value && memcmp(mid.txid, first.txid, 32) != 0);
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present);
    CHECK(ct_rec_told(&d, k->e.p.other_txid) == 0 && ct_rec_told(&d, first.txid) > 0);
    at = ct_rec_told(&d, mid.txid);
    CHECK(at > 0 && !d.theirs[at].revoked && d.theirs[at].value == mid.value && d.theirs[at].vout == mid.vout);
    CHECK(d.n_theirs <= GZ_XHR_MAX_THEIRS);

    /* another member's key, another factory: not this channel, neither read nor stopped */
    b0 = N[SCRATCH].n_batches;
    key[5] ^= 1;
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 0);                                   /* kills rec-chan-key */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &op, &N[SCRATCH].list));
    key[5] ^= 1;
    CHECK(gz_chp_rec_read(c, scope, k->peer.key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 0);   /* nor by its link's key. Kills rec-chan-link-key */
    scope[5] ^= 1;
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 0);                                   /* kills rec-chan-scope */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &op, &N[SCRATCH].list));
    scope[5] ^= 1;
    CHECK(!k->e.p.stopped && N[SCRATCH].n_batches == b0);

    /* a fee change on its way when the recovery starts: in the host's log, signed by nobody. The commitment to
     * publish is the last one both signed, at its own rate, and stays that, byte for byte */
    rate0 = k->e.p.own_state.commit_feerate;
    CHECK(gz_che_update_fee(&k->e, rate0 + 50, &fee_out) == GZ_CHE_OK && gz_che_pending(&k->e));
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present);
    len0 = d.len;
    memcpy(tx0, tx, len0);

    /* the stop: saved, once, and still there after a start */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &op, &N[SCRATCH].list));
    CHECK(k->e.p.stopped && N[SCRATCH].n_batches == b0 + 1);                                                 /* kills rec-stop-unsaved */
    CHECK(h_said(&N[SCRATCH], 0, "chan-stopped"));
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.stopped);                      /* kills rec-stop-unsaid */
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &op, &N[SCRATCH].list));
    CHECK(N[SCRATCH].n_batches == b0 + 1);                                                                   /* kills rec-stop-again */
    /* no fee change after it, and the one on its way is never signed: nothing saved, nothing sent */
    s0 = NSENT;
    CHECK(ct_rec_fee(rate0 + 100) == 409 && ct_rec_fee(rate0) == 409);
    CHECK(gz_che_pending(&k->e) && N[SCRATCH].n_batches == b0 + 1 && NSENT == s0);
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present);
    CHECK(k->e.p.own_state.commit_feerate == rate0 && d.len == len0 && !memcmp(tx, tx0, len0));
    c = ct_rec_restart();
    k = &c->chp->ch[ch];
    CHECK(k->used && k->e.p.stopped);
    b0 = N[SCRATCH].n_batches;
    CHECK(ct_rec_fee(rate0 + 100) == 409 && N[SCRATCH].n_batches == b0 && NSENT == s0);
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present);
    CHECK(d.len == len0 && !memcmp(tx, tx0, len0));
    /* and the middle version with it, across the restart: before the member revokes that number, and after, when
     * it is an old state (old_commitment) */
    CHECK(k->e.p.n_held_more == 1 && !memcmp(&k->e.p.held_more[0], &mid, sizeof mid));
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present);
    at = ct_rec_told(&d, mid.txid);
    CHECK(at > 0 && !d.theirs[at].revoked && d.theirs[at].value == mid.value);
    k->e.p.other_revoked = k->e.p.held_n;
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1);
    at = ct_rec_told(&d, mid.txid);
    CHECK(at > 0 && d.theirs[at].revoked && d.theirs[at].value == mid.value);
    k->e.p.other_revoked = GZ_CHE_NONE;

    /* An older journal still loads (spec/journal.md 9.5): the channel's newest record as the build before the
     * versions were kept wrote it (CE-1's layout, 344 bytes shorter). It is read as the head of this build's
     * state, and no later version is kept: that build had nowhere to keep one, so the middle one is not told
     * (as before this build), and the first and the latest are. */
    was = k->e.p;
    k->e.p.stopped = 0;
    c->cfg.test_layout_skew = GZ_TEST_SKEW_HELD;
    b0 = N[SCRATCH].n_batches;
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &op, &N[SCRATCH].list));
    CHECK(N[SCRATCH].n_batches == b0 + 1);
    c = ct_rec_restart();
    k = &c->chp->ch[ch];
    CHECK(c->cfg.test_layout_skew == 0 && k->used && k->e.p.stopped);
    CHECK(k->e.p.n_held_more == 0);                                                          /* kills rec-ver-tail-kept */
    for (size_t i = 0; i < sizeof k->e.p.held_more; i++) CHECK(((const uint8_t *)k->e.p.held_more)[i] == 0);
    CHECK(k->e.p.held_n == was.held_n && !memcmp(k->e.p.held_txid, was.held_txid, 32) &&
          !memcmp(&k->e.p.own_state, &was.own_state, sizeof was.own_state) && k->e.p.own_n == was.own_n &&
          !memcmp(&k->e.p.other_state, &was.other_state, sizeof was.other_state) &&
          !memcmp(&k->e.p.held_state, &was.held_state, sizeof was.held_state));
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.present);
    CHECK(ct_rec_told(&d, mid.txid) < 0 && ct_rec_told(&d, first.txid) > 0 && ct_rec_told(&d, k->e.p.other_txid) == 0);

    /* SOLO-SWITCHES.md row 16: a failed attempt's channel with the same member stands before the funded one's, both
     * active. The recovery reads and stops the one on its plan's output, and never the other: read the failed one and
     * nothing is recovered at E, stop it and the funded one goes on taking payments. */
    for (int i = (int)ch + 1; i < GZ_NODE_MAX_CHANNELS && !q; i++)
        if (!c->chp->ch[i].used) q = &c->chp->ch[i];
    CHECK(q != NULL);
    if (!q) { ct_replay_end(); return; }
    *q = *k;                                                 /* the funded attempt's: another output, another state */
    q->file = k->file + (q - k);
    q->channel_id[3] ^= 1;
    q->chan_txid[3] ^= 1;
    k->e.p.stopped = 1;                                      /* the failed one's; the funded one still takes payments */
    q->e.p.stopped = 0;
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && d.stopped);
    memcpy(op.txid, q->chan_txid, 32);
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 1 && !d.stopped);      /* kills rec-chan-first */
    k->e.p.stopped = 0;
    b0 = N[SCRATCH].n_batches;
    at = (int)N[SCRATCH].n_log;
    CT_REC_DO(SCRATCH, gz_chp_rec_stop(c, scope, key, &op, &N[SCRATCH].list));
    CHECK(q->e.p.stopped && !k->e.p.stopped && N[SCRATCH].n_batches == b0 + 1);
    {
        char id[9];
        for (int i = 0; i < 4; i++) snprintf(id + 2 * i, 3, "%02x", q->channel_id[i]);
        CHECK(h_said(&N[SCRATCH], (size_t)at, "chan-stopped") && h_said(&N[SCRATCH], (size_t)at, id));   /* the funded one named */
    }
    /* two channels of one transaction: the other output is the neighbour's */
    op.vout ^= 1u;
    CHECK(gz_chp_rec_read(c, scope, key, &op, script, &hp, &hw, &d, tx, sizeof tx) == 0);              /* kills rec-chan-any-vout */
    q->used = 0;
    ct_replay_end();
}

/* The member's item forcing_announced (local-api.md 11.4): in *v its version, or 0 when none is shown. */
static const wview_t *ct_rec_item(uint64_t *v)
{
    char id[40];
    const uint64_t name = gz_ct_alias(&ct_chan(1)->ct, ct_chan(1)->channel_id);   /* the channel's name (chp_name) */
    const wview_t *w;
    size_t at = (size_t)snprintf(id, sizeof id, "att_fn_");
    for (int i = 0; i < 8; i++) at += (size_t)snprintf(id + at, sizeof id - at, "%02x", (unsigned)(name >> (56 - 8 * i)) & 0xff);
    w = view_of(1, GZ_VIEW_ATTENTION, id);
    *v = w && !w->gone ? w->version : 0;
    return *v ? w : NULL;
}

/* It says just these, and the program makes of it what GET /status shows. */
static void ct_rec_shown(uint32_t from, uint32_t by, uint8_t why)
{
    uint64_t v;
    gz_bytes_t f, b;
    char want[200];
    const wview_t *w = ct_rec_item(&v);
    const gz_api_attention *a = w ? pv_att(w->id) : NULL;
    CHECK(w && vf8(w, GZ_VAT_CODE) == GZ_ATT_FORCING_ANNOUNCED && vf8(w, GZ_VAT_WHY) == why);
    CHECK(vf(w, GZ_VAT_FORCE_FROM, &f) && f.len == 4 && gz_get_u32(f.data) == from);
    CHECK(vf(w, GZ_VAT_FORCE_BY, &b) && b.len == 4 && gz_get_u32(b.data) == by);
    snprintf(want, sizeof want, "\"why\":\"%s\",\"host_says_from_height\":%u,\"host_says_by_height\":%u}",
             why ? "channel_failed" : "end_of_life", from, by);
    CHECK(a && a->code && !strcmp(a->code, "forcing_announced") && !a->due_json && a->params_json && strstr(a->params_json, want));
}

/* The member: a line for the notice of its own channel's host, over that link and in that factory, and the person is
 * shown what it said; else dropped. */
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
    ct_rec_shown(1500, 2954, 1);                                                                              /* kills hint-not-shown */
    {   /* said again: one item, not a new one; said anew: the item says the new words */
        uint64_t v0, v1;
        CHECK(ct_rec_item(&v0) != NULL);
        CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
        CHECK(ct_rec_item(&v1) != NULL && v1 == v0);                                                                       /* kills hint-said-twice */
        CHECK(gz_xf_notice_msg_encode(1500, 2955, GZ_XF_WHY_CHANNEL_FAILED, b, sizeof b) == sizeof b);
        CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
        ct_rec_shown(1500, 2955, 1);                                                                          /* kills hint-by-stale */
        CHECK(gz_xf_notice_msg_encode(1501, 2955, GZ_XF_WHY_CHANNEL_FAILED, b, sizeof b) == sizeof b);
        CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
        ct_rec_shown(1501, 2955, 1);                                                                          /* kills hint-from-stale */
        CHECK(gz_xf_notice_msg_encode(1501, 2955, GZ_XF_WHY_END_OF_LIFE, b, sizeof b) == sizeof b);
        CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
        ct_rec_shown(1501, 2955, 0);                                                                          /* kills hint-why-stale */
    }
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
    {   /* the channel's output is spent: nothing is left of what was announced, and the host saying it again shows nothing */
        chp_chan_t *k = ct_chan(1);
        uint64_t v;
        CHECK(!k->on_chain && ct_rec_item(&v) != NULL);
        w_tip(1, 1000);
        CHECK(ct_rec_item(&v) != NULL);                      /* a block alone ends nothing */
        k->on_chain = 1;
        w_tip(1, 1000);
        CHECK(ct_rec_item(&v) == NULL);                                                                       /* kills hint-stays */
        CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
        CHECK(ct_rec_item(&v) == NULL);                                                                       /* kills hint-after-end */
        k->on_chain = 0;
        CT_REC_DO(1, gz_rec_message(c, &ev, &N[1].list));
        CHECK(ct_rec_item(&v) != NULL);                      /* withdrawn, so the same words are shown again; kills hint-forgets-not */
    }
    CHECK(N[1].n_batches == b0 && NSENT == s0 && !ct_chan(1)->e.p.stopped);   /* a hint: nothing saved, sent or stopped */
}

static void ct_rec(const ct_world_t *w)
{
    ct_rec_host(w);
    ct_rec_member(w);
}
