/* The builder version at a start (spec/journal.md 9.4; docs/design-2026-12/SOLO-SWITCHES.md 9, row 22; THREAT-MODEL-2
 * HH-50; core/node/verstart.c). Included by test_node_lobby.c after solo_walk.h; run over both libraries, the one every
 * program links (versions to 2) and the solo test library (to 3):
 *
 *   vt_table    every row of section 9's table, from records as their writers make them: each proposal form, with each
 *               tree_profile, in each state of the funding, for a member and a host, written again here by hand;
 *   vt_hostile  damage between factories: a proposal of another factory, a later round on one funding, a close, a full
 *               table, rounds that are over;
 *   vt_damaged  a tree_profile no writer made (version 0, a profile that is none, another pin), and two that differ;
 *   vt_newer    newer software's: a proposal with a record or a form this software does not know, an exit it cannot read;
 *   vt_live     a folder the node itself wrote, from its ack to Live, started again in every form, and after a stop at
 *               each of its saves; and the same folder as the software before this one wrote it (verstart_old.h);
 *   vt_solo_kept  the folder of a live solo-tree factory (verstart_solo.h), started by both libraries;
 *   vt_pair     a member locked down beside its live host: nothing new is signed, an old state is punished;
 *   vt_exits    the whole end-date suites again (chan_exit_choice.h; solo_walk.h) with the member's factory locked down:
 *               every check in them holds, and the node sends the same transactions, byte for byte, as without. */

/* ---- records, as their writers make them --------------------------------------------------------------------------- */

enum { VTF_NONE = 0, VTF_INTERIM, VTF_RULE0, VTF_RULE0_SAID, VTF_RULE1, VTF_SOLO, VTF_UNKNOWN, VTF_N };
#define VT_MAX (SC_ON ? 3u : 2u)          /* the highest version this library loads */
#define VT_MSG GZ_SIGN_MAX_PROPOSAL
static uint8_t VT_P[VTF_N][VT_MSG], VT_CLOSE[4096];
static size_t VT_PL[VTF_N], VT_CLOSE_L;
static uint8_t VT_SCOPE[32], VT_TX[32], VT_TREE[32];

/* The world's proposal in one of the forms, signed by nobody: no start judges the signature of a saved one. */
static size_t vt_encode(const ct_world_t *w, int form, int close, uint8_t *o, size_t cap)
{
    static const uint8_t amounts[4 * 8] = {1};
    gz_tree_proposal_t p = *w->pr;
    gz_rmsg_propose_in_t in = *w->in;
    gz_rmsg_wr_t s;
    uint8_t sig[64], sc[34] = {0x51, 0x20};
    size_t h, k;
    in.p = &p;
    p.has_spare_rule = form == VTF_RULE0_SAID || form == VTF_RULE1;
    p.spare_rule = form == VTF_RULE1 ? GZ_TREE_SPARE_RULE_1 : GZ_TREE_SPARE_RULE_0;
    p.has_leaf_form = form == VTF_SOLO || form == VTF_UNKNOWN;
    p.leaf_form = form == VTF_UNKNOWN ? 2 : GZ_TREE_LEAF_FORM_SOLO;
    if (form == VTF_INTERIM || close) {
        p.has_distribution = p.has_spare_rule = p.has_leaf_form = 0;
        p.distribution = in.distribution = NULL;
        p.distribution_len = in.distribution_len = 0;
        p.payout_scripts = NULL;
        p.n_payout_scripts = 0;
    }
    if (close) {
        p.purpose = GZ_SIGN_PURPOSE_CLOSE;
        in.close_amounts = amounts;
        in.n_close_amounts = 4;
        in.close_host_script = sc;
        in.close_feerate = 1000;
    }
    h = gz_rmsg_header(o, cap, GZ_KIND_ROUND_PROPOSE, w->scope);
    k = gz_rmsg_propose_encode(&in, o + h, cap - h);
    CHECK(h > 0 && k > 0);
    memset(sig, 0x14, 64);
    gz_rmsg_wr_init(&s, o + h + k, cap - h - k);
    gz_rmsg_put(&s, GZ_RMSG_SIG_TYPE, sig, 64);
    return h + k + s.n;
}
static void vt_forms(const ct_world_t *w)
{
    for (int f = VTF_INTERIM; f < VTF_N; f++) VT_PL[f] = vt_encode(w, f, 0, VT_P[f], sizeof VT_P[f]);
    VT_CLOSE_L = vt_encode(w, VTF_INTERIM, 1, VT_CLOSE, sizeof VT_CLOSE);
    memcpy(VT_SCOPE, w->scope, 32);
    memcpy(VT_TX, w->r->def.funding_txid, 32);
    memset(VT_TREE, 0x7e, 32);
}

/* A journal of the records given to it, one a batch. */
static struct { gz_record_t r[256]; size_t n, at, used; uint8_t b[1 << 20]; } VJ;
static int vj_next(void *ctx, gz_stored_batch_t *b)
{
    (void)ctx;
    if (VJ.at >= VJ.n) return 0;
    memset(b, 0, sizeof *b);
    b->id.incarnation = 1;
    b->id.sequence = VJ.at + 1;
    b->records = &VJ.r[VJ.at++];
    b->n_records = 1;
    return 1;
}
static void vj_rewind(void *ctx) { (void)ctx; VJ.at = 0; }
static void vj_new(void) { VJ.n = VJ.at = VJ.used = 0; }
static gz_rmsg_wr_t VW_R;
static void vj_open(uint32_t type)
{
    CHECK(VJ.n < 256 && VJ.used < sizeof VJ.b);
    VJ.r[VJ.n].type = type;
    gz_rmsg_wr_init(&VW_R, VJ.b + VJ.used, sizeof VJ.b - VJ.used);
}
static void vj_shut(void)
{
    CHECK(gz_rmsg_wr_ok(&VW_R));
    VJ.r[VJ.n].bytes.data = VJ.b + VJ.used;
    VJ.r[VJ.n++].bytes.len = VW_R.n;
    VJ.used += VW_R.n;
}
static void vj_u8(uint64_t t, uint8_t v) { gz_rmsg_put(&VW_R, t, &v, 1); }
static void vj_u32(uint64_t t, uint32_t v) { uint8_t b[4]; gz_put_u32(b, v); gz_rmsg_put(&VW_R, t, b, 4); }
static void vj_op(uint64_t t, const uint8_t txid[32]) { uint8_t b[36] = {0}; memcpy(b, txid, 32); gz_rmsg_put(&VW_R, t, b, 36); }

/* The round a saved proposal's message names is its record's: this world places its rounds by hand, and its message is of
 * another. Without this the signing engine takes each of them for damage. */
static void vj_names_round(uint8_t *rec, size_t len)
{
    const uint8_t *scope, *recs;
    gz_bytes_t r = {rec, len}, id, m;
    uint16_t kind;
    size_t n;
    if (gz_rec_find(r, 2, &id) != 1 || gz_rec_find(r, 4, &m) != 1 || gz_rmsg_open(m.data, m.len, &kind, &scope, &recs, &n) != GZ_RMSG_OK) return;
    CHECK(n > 34 && recs[0] == 2 && recs[1] == 32);
    memcpy((uint8_t *)(uintptr_t)recs + 2, id.data, 32);
}
static void vj_proposal(uint8_t round, const uint8_t *msg, size_t len)
{
    uint8_t id[32];
    memset(id, round, 32);
    vj_open(GZ_SIGN_REC_ROUND_PROPOSAL);
    gz_rmsg_put(&VW_R, 2, id, 32);
    gz_rmsg_put(&VW_R, 4, msg, len);
    vj_shut();
    vj_names_round((uint8_t *)(uintptr_t)VJ.r[VJ.n - 1].bytes.data, VJ.r[VJ.n - 1].bytes.len);
}
static void vj_form(uint8_t round, int form) { if (form != VTF_NONE) vj_proposal(round, VT_P[form], VT_PL[form]); }
static void vj_exposure(uint8_t round, const uint8_t tree[32])
{
    uint8_t id[32];
    memset(id, round, 32);
    vj_open(GZ_SIGN_REC_EXPOSURE);
    gz_rmsg_put(&VW_R, 2, id, 32);
    vj_op(6, VT_TX);
    gz_rmsg_put(&VW_R, 10, tree, 32);
    vj_shut();
}
static void vj_status(const uint8_t scope[32], const uint8_t txid[32], uint8_t state, int tree)
{
    vj_open(GZ_FUND_REC_STATUS);
    gz_rmsg_put(&VW_R, 2, scope, 32);
    gz_rmsg_put(&VW_R, 4, txid, 32);
    vj_u8(6, state);
    if (tree) gz_rmsg_put(&VW_R, 40, VT_TREE, 32);
    vj_shut();
}
static uint8_t VJ_PIN;                     /* what the next tree_profile's pin is off by */
static void vj_profile(const uint8_t scope[32], const uint8_t txid[32], uint8_t profile, uint32_t version)
{
    static const uint8_t pin[20] = {0x50, 0xf7, 0xfa, 0x13, 0x8b, 0x43, 0x7a, 0xf9, 0xb7, 0xa1,
                                    0x0a, 0xca, 0xe8, 0xcd, 0x65, 0x98, 0x63, 0x56, 0x81, 0x0f};
    uint8_t p[20];
    memcpy(p, pin, 20);
    p[19] ^= VJ_PIN;
    vj_open(GZ_FUND_REC_PROFILE);
    gz_rmsg_put(&VW_R, 2, scope, 32);
    vj_op(4, txid);
    vj_u8(6, profile);
    gz_rmsg_put(&VW_R, 8, p, 20);
    vj_u32(10, version);
    vj_u32(12, 1005);
    vj_shut();
}
/* The same record in a shape no writer of this software gives it (rev474b H-1b). Up to VTB_NAMES it still says whose it
 * is, behind that it does not. VTB_ODD is as it should be: an odd field more is for who knows it. */
enum { VTB_FIT = 0, VTB_ODD, VTB_NO_TIP, VTB_VERSION_SHORT, VTB_VERSION_LONG, VTB_NO_VERSION, VTB_PROFILE_LONG, VTB_NO_PROFILE, VTB_PIN_SHORT, VTB_NO_PIN,
       VTB_TIP_SHORT, VTB_EVEN_MORE, VTB_EVEN_FIRST, VTB_CUT, VTB_TWICE, VTB_NAMES,
       VTB_EMPTY = VTB_NAMES, VTB_NO_SCOPE, VTB_SCOPE_SHORT, VTB_NO_FUNDING, VTB_FUNDING_SHORT, VTB_CUT_SCOPE, VTB_N };
static void vj_shape(int shape, const uint8_t scope[32], const uint8_t txid[32], uint8_t profile, uint32_t version)
{
    static const uint8_t pin[20] = {0x50, 0xf7, 0xfa, 0x13, 0x8b, 0x43, 0x7a, 0xf9, 0xb7, 0xa1,
                                    0x0a, 0xca, 0xe8, 0xcd, 0x65, 0x98, 0x63, 0x56, 0x81, 0x0f};
    uint8_t op[36] = {0}, two[2] = {0}, ver[5] = {0}, tip[4], *b;
    size_t *n;
    memcpy(op, txid, 32);
    two[0] = profile;
    gz_put_u32(ver, version);
    gz_put_u32(tip, 1005);
    vj_open(GZ_FUND_REC_PROFILE);
    if (shape == VTB_EVEN_FIRST) vj_u8(0, 1);
    if (shape != VTB_NO_SCOPE) gz_rmsg_put(&VW_R, 2, scope, shape == VTB_SCOPE_SHORT ? 31 : 32);
    if (shape != VTB_NO_FUNDING) gz_rmsg_put(&VW_R, 4, op, shape == VTB_FUNDING_SHORT ? 35 : 36);
    if (shape != VTB_NO_PROFILE) gz_rmsg_put(&VW_R, 6, two, shape == VTB_PROFILE_LONG ? 2 : 1);
    if (shape != VTB_NO_PIN) gz_rmsg_put(&VW_R, 8, pin, shape == VTB_PIN_SHORT ? 19 : 20);
    if (shape != VTB_NO_VERSION) gz_rmsg_put(&VW_R, 10, ver, shape == VTB_VERSION_SHORT ? 3 : shape == VTB_VERSION_LONG ? 5 : 4);
    if (shape != VTB_NO_TIP) gz_rmsg_put(&VW_R, 12, tip, shape == VTB_TIP_SHORT ? 3 : 4);
    if (shape == VTB_ODD) vj_u8(13, 1);
    if (shape == VTB_EVEN_MORE) vj_u8(14, 1);
    if (shape == VTB_TWICE) gz_rmsg_put(&VW_R, 14, tip, 4);
    vj_shut();
    n = &VJ.r[VJ.n - 1].bytes.len;
    b = VJ.b + VJ.used - *n;
    if (shape == VTB_CUT) *n -= 1;
    if (shape == VTB_TWICE) { CHECK(b[*n - 6] == 14); b[*n - 6] = 12; }   /* the tip twice: all fields there, out of order */
    if (shape == VTB_EMPTY) *n = 0;
    if (shape == VTB_CUT_SCOPE) *n = 20;
}
static void vj_exit(uint32_t type, const uint8_t scope[32], const uint8_t txid[32])
{
    vj_open(type);
    gz_rmsg_put(&VW_R, 0, scope, 32);
    if (type == GZ_XE_REC_PLAN) vj_op(4, txid);
    vj_shut();
}

/* The round_started of that round, under a contribution key this seat no longer has: a start keeps the round's id refused and
 * never takes it up (the worlds here place their rounds by hand). */
static void vj_started(uint8_t round)
{
    uint8_t id[32], one = 1, none = 0, att[2] = {0, 1}, item[4] = {0}, key[33];
    memset(id, round, 32);
    memset(key, 0x3c, 33);
    key[0] = 2;
    vj_open(GZ_SIGN_REC_ROUND_STARTED);
    gz_rmsg_put(&VW_R, 2, id, 32);
    vj_op(4, VT_TX);
    gz_rmsg_put(&VW_R, 6, &one, 1);
    gz_rmsg_put(&VW_R, 8, att, 2);
    gz_rmsg_put(&VW_R, 10, &none, 1);
    gz_rmsg_put(&VW_R, 12, item, 4);
    gz_rmsg_put(&VW_R, 14, key, 33);
    vj_shut();
}

/* What node n makes of that journal before it loads a record of it: nothing of it refuses a start, and gz_vs_locked then
 * says which factories it locks. */
static void vj_scan(int n)
{
    gz_storage_reader_t rd;
    const size_t log = N[n].n_log, batches = N[n].n_batches;
    memset(&rd, 0, sizeof rd);
    rd.next = vj_next;
    rd.rewind = vj_rewind;
    gz_vs_scan(N[n].n, &rd);
    CHECK(N[n].n_log == log && N[n].n_batches == batches && VJ.at == 0);   /* kills vs-reader-left; nothing said, saved or sent; to be read again whole */
}
static int vt_locked(int n, const uint8_t scope[32], const uint8_t txid[32])
{
    gz_outpoint_t o;
    memset(&o, 0, sizeof o);
    memcpy(o.txid, txid, 32);
    return gz_vs_locked(N[n].n, scope, &o);
}

/* ---- the table ------------------------------------------------------------------------------------------------------- */

enum { VTS_ACKED = 0, VTS_ABANDONED, VTS_LIVE, VTS_LIVE_LATE, VTS_DEAD, VTS_FAILED, VTS_DROPPED, VTS_NOT_LIVE, VTS_EXITED, VTS_N };
enum { VTO_LOADS = 0, VTO_LOCKED };
static const uint8_t VTS_STATE[VTS_N] = {GZ_FUND_ST_ACKED, GZ_FUND_ST_ABANDONED, GZ_FUND_ST_LIVE, GZ_FUND_ST_LIVE_LATE, GZ_FUND_ST_DEAD,
                                         GZ_FUND_ST_FAILED, GZ_FUND_ST_DROPPED, GZ_FUND_ST_NOT_LIVE, GZ_FUND_ST_LIVE};

/* Section 9's table, read again from the document: rows a to o. No row refuses the start (the owner, 2027-01-01). */
static int vt_row(int host, int form, int state, int profile, uint32_t version, int plan)
{
    const int newer = form == VTF_UNKNOWN || (form == VTF_SOLO && VT_MAX < 3);
    if (state >= VTS_DEAD) return VTO_LOADS;                            /* n: over, never compared */
    if (newer) return VTO_LOCKED;                                       /* h: member and host */
    if (host) return VTO_LOADS;                                         /* its records' version is all it has */
    if (!profile && state != VTS_LIVE && state != VTS_LIVE_LATE) return VTO_LOADS;   /* l: not due yet */
    if (form == VTF_NONE) return plan ? VTO_LOCKED : VTO_LOADS;         /* o */
    if (!profile) return form == VTF_SOLO ? VTO_LOCKED : VTO_LOADS;     /* a, d, f; k */
    switch (form) {
    case VTF_INTERIM: return profile == 1 && version == 1 ? VTO_LOADS : VTO_LOCKED;                          /* b; c */
    case VTF_RULE0: case VTF_RULE0_SAID: return profile == 2 && version == 1 ? VTO_LOADS : VTO_LOCKED;       /* d; g */
    case VTF_RULE1: return profile == 2 && (version == 1 || version == 2) ? VTO_LOADS : VTO_LOCKED;          /* e, f; g */
    default: return profile == 2 && version == 3 ? VTO_LOADS : VTO_LOCKED;                                   /* i; j */
    }
}

static void vt_table(void)
{
    static const uint32_t vers[6] = {0, 1, 2, 3, 4, UINT32_MAX};
    uint32_t cells = 0, got[2] = {0, 0};
    for (int host = 0; host <= 1; host++)
        for (int form = 0; form < VTF_N; form++)
            for (int state = 0; state < VTS_N; state++)
                for (int profile = 0; profile <= (host ? 0 : 2); profile++)
                    for (int v = 0; v < (profile ? 6 : 1); v++)
                        for (int plan = 0; plan <= 1 - host; plan++)
                            for (int late = 0; late <= 1; late++) {     /* the proposal after the rest: no order is relied on */
                                const int want = vt_row(host, form, state, profile, vers[v], plan);
                                int is;
                                vj_new();
                                if (!late) vj_form(0x11, form);
                                if (plan) vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
                                vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_ACKED, 1);
                                if (profile) {
                                    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 0);
                                    vj_profile(VT_SCOPE, VT_TX, (uint8_t)profile, vers[v]);
                                }
                                if (late) vj_form(0x11, form);
                                vj_status(VT_SCOPE, VT_TX, VTS_STATE[state], 0);
                                if (state == VTS_EXITED) vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, VT_TX);
                                vj_scan(1 - host);
                                is = vt_locked(1 - host, VT_SCOPE, VT_TX) ? VTO_LOCKED : VTO_LOADS;
                                /* kills vs-locks-mismatch, vs-locks-no-records, vs-locks-newer, vs-locks-old-writer,
                                 * vs-dead-compared, vs-ended-compared, vs-over-compared, vs-newer-records-read,
                                 * vs-newer-no-form, vs-newer-passed, vs-host-compared, vs-judged-before-due,
                                 * vs-no-plan-locked, vs-no-records-passed, vs-without-locked, vs-profile-unread,
                                 * vs-old-writer-locked, vs-not-compared, vs-one-walk; to version 3
                                 * vs-solo-number-taken and vs-solo-without-loads */
                                CHECK(is == want);
                                if (is != want) printf("  table: host %d form %d state %d profile %d version %u plan %d late %d: %d, not %d\n",
                                                       host, form, state, profile, (unsigned)vers[v], plan, late, is, want);
                                cells++;
                                got[want]++;
                            }
    printf("  the table to version %u: %u cells, %u load, %u kept to their exit, none refused\n", (unsigned)VT_MAX,
           (unsigned)cells, (unsigned)got[0], (unsigned)got[1]);
    CHECK(got[0] && got[1]);
}

/* What a start says of the scan before it, one factory a step (gz_vs_resume), carried out by node n; the steps. */
static int vt_resume(int n)
{
    int done = 0, steps = 0;
    while (!done && steps < 2 * GZ_VS_MAX) {
        gz_action_list_t al;
        gz_action_list_init(&al, N[n].slots, GZ_NODE_LIST_ACTIONS, N[n].bytes, GZ_NODE_LIST_BYTES);
        CHECK(gz_vs_resume(N[n].n, &al, &done) == GZ_OK);
        {
            const size_t mark = h_mark(&N[n]);
            h_execute(&N[n], &al);
            post(n, mark);
        }
        steps += !done;
    }
    CHECK(done);
    return steps;
}
static const char *vt_att_of(const uint8_t txid[32])
{
    static char id[24];
    memcpy(id, "att_xo_", 7);
    for (int i = 0; i < 8; i++) snprintf(id + 7 + 2 * i, 3, "%02x", txid[i]);
    return id;
}

static const char *vt_att_id(void) { return vt_att_of(VT_TX); }

/* ---- damage between factories ---------------------------------------------------------------------------------------- */

static void vt_hostile(void)
{
    uint8_t other[32], tx2[32], tree2[32];
    memset(other, 0x6d, 32);
    memset(tx2, 0x6e, 32);
    memset(tree2, 0x6f, 32);

    /* two factories, one damaged: that one alone, told apart by lobby and by funding, whichever comes first */
    for (int i = 0; i < 4; i++) {
        const uint8_t *s2 = i & 1 ? other : VT_SCOPE, *t2 = i & 1 ? VT_TX : tx2;
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_status(s2, t2, GZ_FUND_ST_LIVE, 0);
        if (i & 2) vj_profile(s2, t2, 1, 1);
        vj_profile(VT_SCOPE, VT_TX, 2, i & 2 ? 2 : 1);
        if (!(i & 2)) vj_profile(s2, t2, 2, 2);
        vj_exit(GZ_XE_REC_PLAN, s2, t2);
        vj_scan(1);
        /* its proposal is missing, and a plan is there: row o. kills vs-by-lobby-only, vs-by-funding-only, vs-locks-the-lobby */
        CHECK(!vt_locked(1, VT_SCOPE, VT_TX) && vt_locked(1, s2, t2));
        CHECK(!vt_locked(1, other, tx2));                               /* kills vs-locks-the-funding */
    }
    /* the exit of another lobby ends nothing here; this one's ends it */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_profile(VT_SCOPE, VT_TX, 1, 1);
    vj_exit(GZ_XE_REC_ENDED, other, VT_TX);
    vj_scan(1);
    CHECK(vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-ended-any-lobby */
    vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, VT_TX);
    vj_scan(1);
    CHECK(!vt_locked(1, VT_SCOPE, VT_TX));

    /* Several proposals on one funding: the round whose tree was acked is the factory's, before and after the others. */
    for (int acked = 0; acked < 3; acked++) {
        static const int form[3] = {VTF_INTERIM, VTF_RULE1, VTF_RULE0};
        vj_new();
        for (int r = 0; r < 3; r++) {
            vj_form((uint8_t)(0x11 + r), form[r]);
            vj_exposure((uint8_t)(0x11 + r), r == acked ? VT_TREE : tree2);
        }
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, acked ? 2 : 1, acked == 1 ? 2 : 1);
        vj_scan(1);
        CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
        /* kills vs-acked-round-replaced, vs-acked-any-tree */
        vj_form(0x21, form[(acked + 1) % 3]);                           /* never acked, and too late to be this factory's */
        vj_scan(1);
        CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
    }
    /* an exposure of a round this journal holds no proposal of says nothing of the one that stands here: kills vs-acked-any-round */
    vj_new();
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    vj_form(0x11, VTF_INTERIM);
    vj_exposure(0x31, VT_TREE);
    vj_form(0x12, VTF_RULE1);
    vj_exposure(0x12, VT_TREE);
    vj_scan(1);
    CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
    /* no exposure: the newest proposal on the funding, and never one of another funding or lobby */
    vj_new();
    vj_form(0x11, VTF_INTERIM);
    vj_form(0x12, VTF_RULE1);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    vj_scan(1);
    CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
    {   /* a proposal from another factory: this one has none of its own, so it is kept to its exit, whatever the other says */
        static uint8_t msg[VT_MSG];
        uint8_t *at = NULL;
        for (int lobby = 0; lobby <= 1; lobby++) {
            memcpy(msg, VT_P[VTF_RULE1], VT_PL[VTF_RULE1]);
            for (size_t i = 0; !lobby && i + 36 < VT_PL[VTF_RULE1]; i++)   /* record 12, the funding outpoint */
                if (msg[i] == 12 && msg[i + 1] == 36 && !memcmp(msg + i + 2, VT_TX, 32)) { at = msg + i + 2; break; }
            CHECK(at != NULL);
            if (!lobby && at) memcpy(at, tx2, 32);
            for (size_t i = 0; lobby && i + 32 <= GZ_RMSG_HEADER; i++) if (!memcmp(msg + i, VT_SCOPE, 32)) memcpy(msg + i, other, 32);
            vj_new();
            vj_proposal(0x11, msg, VT_PL[VTF_RULE1]);
            vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
            vj_profile(VT_SCOPE, VT_TX, 2, 2);
            vj_scan(1);
            CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
            vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
            vj_scan(1);
            CHECK(vt_locked(1, VT_SCOPE, VT_TX));
        }
    }
    /* a close shares the funding and builds no tree: not taken for one, before or after the factory's own */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_proposal(0x12, VT_CLOSE, VT_CLOSE_L);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    vj_scan(1);
    CHECK(!vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-close-taken */

    /* More entries than the table holds: one that is over or never went Live is let go for a later one, a live one never;
     * what was not compared is not known to agree: locked down, and said (vt_told). */
    for (int live = 0; live <= 1; live++) {
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, 1, 1);
        for (int k = 0; k < GZ_VS_MAX + 6; k++) {
            memset(tree2, 0x80 + k, 32);
            vj_status(other, tree2, live ? GZ_FUND_ST_LIVE : GZ_FUND_ST_ACKED, 0);
        }
        vj_scan(1);
        CHECK(vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-live-let-go */
        CHECK(N[1].n->vs.lost == (live ? 7u : 0u));                     /* kills vs-none-let-go, vs-lost-uncounted */
        CHECK(vt_locked(1, other, tree2) == live);                      /* the last of them; kills vs-lost-loads */
        memset(tree2, 0x80, 32);
        CHECK(!vt_locked(1, other, tree2));                             /* the first: compared, and nothing wrong */
        if (!live) continue;
        memset(tree2, 0x80 + GZ_VS_MAX - 1, 32);                        /* the first without a place, kept by name */
        CHECK(!memcmp(N[1].n->vs.lost_scope, other, 32) && !memcmp(N[1].n->vs.lost_txid, tree2, 32));
        {   /* each has its line, and the person is told of the damaged one and of that one, once. kills vs-lost-untold */
            const size_t mark = h_mark(&N[1]);
            CHECK(vt_resume(1) == GZ_VS_MAX + 1 && vt_resume(1) == 0);
            CHECK(h_said(&N[1], mark, "builder-version-not-compared") && h_said(&N[1], mark, "why=no_room kept=exit_only"));
            CHECK(view_of(1, GZ_VIEW_ATTENTION, vt_att_of(tree2)) && !view_of(1, GZ_VIEW_ATTENTION, vt_att_of(tree2))->gone);
            CHECK(view_of(1, GZ_VIEW_ATTENTION, vt_att_id()) && !view_of(1, GZ_VIEW_ATTENTION, vt_att_id())->gone);
        }
    }

    /* as many again that are over: each place is given on, none is lost */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 1, 1);
    for (int k = 0; k < GZ_VS_MAX + 6; k++) {
        memset(tree2, 0x80 + k, 32);
        vj_status(other, tree2, GZ_FUND_ST_LIVE, 0);
        vj_status(other, tree2, GZ_FUND_ST_DEAD, 0);
    }
    vj_scan(1);
    CHECK(vt_locked(1, VT_SCOPE, VT_TX) && N[1].n->vs.lost == 0);       /* kills vs-over-keeps-place */

    /* Two attempts of one lobby, both live, the first damaged; the other's exit ends (the plan saved last): the damaged
     * one is not over by it. Then its own ends. */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_profile(VT_SCOPE, VT_TX, 1, 1);
    vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
    vj_status(VT_SCOPE, tx2, GZ_FUND_ST_LIVE, 0);
    vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, tx2);
    vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, tx2);
    vj_scan(1);
    CHECK(vt_locked(1, VT_SCOPE, VT_TX) && !vt_locked(1, VT_SCOPE, tx2));   /* kills vs-ended-every-attempt, vs-ended-first-plan */
    vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
    vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, VT_TX);
    vj_scan(1);
    CHECK(!vt_locked(1, VT_SCOPE, VT_TX));

    /* an INTERIM factory's record keeps the bytes it always had, whatever is known of its tree: kills vs-interim-unsaved */
    {
        gz_outpoint_t o;
        memset(&o, 0, sizeof o);
        memcpy(o.txid, tx2, 32);
        CHECK(gz_vs_version(N[1].n, other, &o, GZ_PROFILE_INTERIM) == GZ_FUND_BUILDER_VERSION);
        CHECK(gz_vs_version(N[1].n, other, &o, GZ_PROFILE_DESIGN2) == 0);
    }
}

/* ---- a tree_profile no writer of this software made ------------------------------------------------------------------- */

/* One line of locks for the factory of VJ, and for a second one of another lobby that is as it should be: never locked. */
static int vt_alone(int n)
{
    uint8_t other[32];
    memset(other, 0x6d, 32);
    vj_status(other, VT_TX, GZ_FUND_ST_LIVE, 0);
    vj_scan(n);
    CHECK(!vt_locked(n, other, VT_TX));
    return vt_locked(n, VT_SCOPE, VT_TX);
}

static void vt_damaged(void)
{
    static const struct { int form; uint8_t profile; uint32_t version; uint8_t pin; } bad[] = {
        {VTF_INTERIM, 1, 0, 0}, {VTF_RULE1, 2, 0, 0},                               /* version 0 */
        {VTF_INTERIM, 0, 1, 0}, {VTF_INTERIM, 3, 1, 0}, {VTF_RULE1, 0, 2, 0}, {VTF_RULE1, 3, 2, 0}, {VTF_RULE1, 255, 2, 0},
        {VTF_INTERIM, 1, 1, 1}, {VTF_RULE0, 2, 1, 1}, {VTF_RULE1, 2, 2, 1}, {VTF_RULE1, 2, 1, 1}};   /* another import's pin */
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        vj_new();
        vj_form(0x11, bad[i].form);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        VJ_PIN = bad[i].pin;
        vj_profile(VT_SCOPE, VT_TX, bad[i].profile, bad[i].version);
        VJ_PIN = 0;
        CHECK(vt_alone(1));                                             /* kills vs-pin-unread, vs-pin-passed */
    }
    /* one record a factory: two that differ lock it, in either order and whatever comes between; two that are equal say
     * what one says */
    for (int i = 0; i < 8; i++) {
        static const struct { uint8_t profile[3]; uint32_t version[3]; uint8_t pin[3]; int locked; } two[8] = {
            {{2, 2, 2}, {2, 2, 2}, {0, 0, 0}, 0}, {{2, 2, 2}, {1, 1, 1}, {0, 0, 0}, 0},   /* right, and the older writer's */
            {{2, 1, 2}, {2, 2, 2}, {0, 0, 0}, 1}, {{1, 2, 2}, {2, 2, 2}, {0, 0, 0}, 1},   /* the profile, last right; first wrong */
            {{2, 2, 2}, {3, 2, 2}, {0, 0, 0}, 1}, {{2, 2, 2}, {2, 1, 2}, {0, 0, 0}, 1},   /* the version, and an older writer's between */
            {{2, 2, 2}, {2, 2, 2}, {1, 0, 0}, 1}, {{2, 2, 2}, {2, 2, 2}, {0, 1, 0}, 1}};  /* the pin */
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        for (int k = 0; k < 3; k++) {
            VJ_PIN = two[i].pin[k];
            vj_profile(VT_SCOPE, VT_TX, two[i].profile[k], two[i].version[k]);
        }
        VJ_PIN = 0;
        /* kills vs-last-record-wins, vs-doubled-passed, vs-doubled-profile, vs-doubled-version, vs-doubled-pin */
        CHECK(vt_alone(1) == two[i].locked);
    }
    /* of a shape no writer gives it: it keeps its factory to its exit as a wrong number does, whether it is the only one or
     * comes before or after a right one. kills vs-shape-order, vs-shape-cut,
     * vs-shape-unknown, vs-shape-size, vs-shape-missing, vs-unfit-passed, vs-unfit-unmarked */
    for (int s = 0; s < VTB_NAMES; s++)
        for (int with = 0; with <= 2; with++) {
            vj_new();
            vj_form(0x11, VTF_RULE1);
            vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
            if (with == 1) vj_profile(VT_SCOPE, VT_TX, 2, 2);
            vj_shape(s, VT_SCOPE, VT_TX, 2, 2);
            if (with == 2) vj_profile(VT_SCOPE, VT_TX, 2, 2);
            if (vt_alone(1) != (s > VTB_ODD)) { CHECK(0); printf("  vt_damaged: shape %d, beside %d\n", s, with); }
            CHECK(N[1].n->vs.stray == 0);                               /* kills vs-stray-known */
        }
    /* and one alone, before its funding_status says Live: it is saved with that, so the factory is live by it */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_ACKED, 1);
    vj_shape(VTB_VERSION_SHORT, VT_SCOPE, VT_TX, 2, 2);
    CHECK(vt_alone(1));                                                 /* kills vs-unfit-not-live */
    /* One that does not say whose it is. A live factory with a record of its own is as that says; one with none may be the
     * one it was: locked. It has a line, once. A factory not yet Live has no such record: not locked. */
    for (int s = VTB_NAMES; s < VTB_N; s++)
        for (int own = 0; own <= 2; own++) {
            const int lobby = s == VTB_NO_FUNDING || s == VTB_FUNDING_SHORT;   /* its lobby reads: one of that lobby's */
            size_t mark;
            vj_new();
            vj_form(0x11, VTF_RULE1);
            vj_status(VT_SCOPE, VT_TX, own == 2 ? GZ_FUND_ST_ACKED : GZ_FUND_ST_LIVE, 1);
            if (own == 1) vj_profile(VT_SCOPE, VT_TX, 2, 2);
            vj_shape(s, VT_SCOPE, VT_TX, 2, 2);
            CHECK(vt_alone(1) == (own == 0) && N[1].n->vs.stray == !lobby);  /* kills vs-stray-passed, vs-stray-locks-all, vs-stray-unseen */
            mark = h_mark(&N[1]);
            CHECK(vt_resume(1) == 1 + !lobby + (own == 0) && vt_resume(1) == 0);
            CHECK(h_said(&N[1], mark, "builder-version-stray why=names_no_factory kept=passed_over") == !lobby);   /* kills vs-stray-unsaid */
        }
    /* Two lobbies, each with a live factory that has no record of its own. One that names the first lobby and no funding is the
     * first's; one that names a lobby or a funding this wallet does not have may be either's. */
    for (int i = 0; i < 3; i++) {
        uint8_t other[32], tx2[32], none[32];
        memset(other, 0x6d, 32);
        memset(tx2, 0x6e, 32);
        memset(none, 0x6f, 32);
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_status(other, tx2, GZ_FUND_ST_LIVE, 1);
        vj_shape(i ? VTB_FIT : VTB_NO_FUNDING, i == 1 ? none : VT_SCOPE, i == 2 ? none : VT_TX, 2, 2);
        vj_scan(1);
        CHECK(vt_locked(1, VT_SCOPE, VT_TX) && N[1].n->vs.stray == (i > 0));   /* kills vs-stray-its-lobby, vs-stray-unknown */
        {
            size_t k = 0;
            while (k < GZ_VS_MAX && memcmp(N[1].n->vs.ent[k].scope, other, 32) != 0) k++;
            CHECK(k < GZ_VS_MAX && N[1].n->vs.ent[k].stray == 0);      /* kills vs-stray-every-lobby */
        }
    }
}

/* ---- newer software's --------------------------------------------------------------------------------------------------- */

/* That proposal with one record more (type 238, of no kind here), before the signature. */
static size_t vt_unknown_record(const uint8_t *msg, size_t len, uint8_t *o)
{
    static const uint8_t more[5] = {238, 3, 1, 2, 3};
    CHECK(len > 66 && msg[len - 66] == GZ_RMSG_SIG_TYPE && msg[len - 65] == 64);
    memcpy(o, msg, len - 66);
    memcpy(o + len - 66, more, sizeof more);
    memcpy(o + len - 66 + sizeof more, msg + len - 66, 66);
    return len + sizeof more;
}

static void vt_newer(void)
{
    static uint8_t msg[VT_MSG + 8];
    uint8_t tx2[32], tree2[32], none[1] = {0};
    size_t n;
    memset(tx2, 0x6e, 32);
    memset(tree2, 0x6f, 32);
    for (int h = 0; h <= 1; h++) {                                      /* the host, the member */
        for (int f = VTF_INTERIM; f <= VTF_RULE1; f++) {                /* a record no kind here has; kills vs-unknown-record-passed */
            n = vt_unknown_record(VT_P[f], VT_PL[f], msg);
            vj_new();
            vj_proposal(0x11, msg, n);
            vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
            CHECK(vt_alone(h));
        }
        n = vt_unknown_record(VT_CLOSE, VT_CLOSE_L, msg);               /* a close is not the factory's tree, newer or not */
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_proposal(0x12, msg, n);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        CHECK(!vt_alone(h));
        vj_new();                                                       /* of a round nothing came of: nobody's */
        vj_form(0x11, VTF_UNKNOWN);
        CHECK(!vt_alone(h));
        vj_status(VT_SCOPE, tx2, GZ_FUND_ST_LIVE, 0);                   /* nor the next attempt's of its lobby */
        CHECK(!vt_alone(h) && !vt_locked(h, VT_SCOPE, tx2));
        vj_new();                                                       /* as many as one likes: each alone, and a good one not */
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        for (int k = 0; k < 20; k++) {
            uint8_t *at = NULL;
            memcpy(msg, VT_P[VTF_UNKNOWN], VT_PL[VTF_UNKNOWN]);
            for (size_t i = 0; i + 36 < VT_PL[VTF_UNKNOWN] && !at; i++)
                if (msg[i] == 12 && msg[i + 1] == 36 && !memcmp(msg + i + 2, VT_TX, 32)) at = msg + i + 2;
            CHECK(at != NULL);
            memset(tx2, 0xa0 + k, 32);
            if (at) memcpy(at, tx2, 32);
            vj_proposal((uint8_t)(0x30 + k), msg, VT_PL[VTF_UNKNOWN]);
            vj_status(VT_SCOPE, tx2, GZ_FUND_ST_LIVE, 0);
        }
        CHECK(!vt_alone(h));
        for (int k = 0; k < 20; k++) {
            memset(tx2, 0xa0 + k, 32);
            CHECK(vt_locked(h, VT_SCOPE, tx2));
        }
        memset(tx2, 0x6e, 32);
    }
    /* the round the member acked decides, newer or not, whatever else was proposed on its funding */
    vj_new();                                                           /* the newer one first, and never acked */
    vj_form(0x11, VTF_UNKNOWN);
    vj_exposure(0x11, tree2);
    vj_form(0x12, VTF_RULE1);
    vj_exposure(0x12, VT_TREE);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    CHECK(!vt_alone(1));                                                /* kills vs-newer-never-acked */
    for (int acked = 0; acked <= 1; acked++) {
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_exposure(0x11, acked ? tree2 : VT_TREE);
        vj_form(0x12, VTF_UNKNOWN);
        vj_exposure(0x12, acked ? VT_TREE : tree2);
        vj_form(0x13, acked ? VTF_RULE1 : VTF_UNKNOWN);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, 2, 2);
        CHECK(vt_alone(1) == acked);
    }
    /* A proposal that reads and that the signing engine refuses all the same: its hook. The factory of the round that was
     * acked is locked; another round on its funding, one of a factory that is over and one of none change nothing. One
     * that does not read at all is known by its round and its funding alone: the same, a member's and a host's. */
    for (int over = 0; over <= 1; over++) {
        const uint8_t *scope, *recs;
        uint16_t kind;
        size_t len;
        uint8_t acked[32], other[32];
        memset(acked, 0x11, 32);
        memset(other, 0x12, 32);
        CHECK(gz_rmsg_open(VT_P[VTF_RULE1], VT_PL[VTF_RULE1], &kind, &scope, &recs, &len) == GZ_RMSG_OK);
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_exposure(0x11, VT_TREE);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, 2, 2);
        if (over) vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_DEAD, 0);
        vj_scan(1);                                     /* not vt_alone: its second factory would take the place of one that is over */
        CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
        CHECK(gz_vs_round_damaged(N[1].n, tx2, recs, len, acked) == 1 && !vt_locked(1, VT_SCOPE, VT_TX));
        CHECK(gz_vs_round_damaged(N[1].n, VT_SCOPE, recs, len, other) == 1 && !vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-damaged-any-round */
        CHECK(gz_vs_round_damaged(N[1].n, VT_SCOPE, recs, len, acked) == 1 && vt_locked(1, VT_SCOPE, VT_TX) == !over);   /* kills vs-damaged-unlocked */
        CHECK(gz_vs_round_damaged(N[1].n, VT_SCOPE, recs, 3, acked) == 0);
        for (int n = 0; n <= 1; n++) {
            vj_scan(n);
            CHECK(!vt_locked(n, VT_SCOPE, VT_TX));
            CHECK(gz_vs_round_damaged(N[n].n, NULL, tx2, 36, acked) == 1 && !vt_locked(n, VT_SCOPE, VT_TX));   /* kills vs-damaged-any-funding */
            CHECK(gz_vs_round_damaged(N[n].n, NULL, VT_TX, 36, other) == 1 && !vt_locked(n, VT_SCOPE, VT_TX));
            CHECK(gz_vs_round_damaged(N[n].n, NULL, VT_TX, 36, acked) == 1 && vt_locked(n, VT_SCOPE, VT_TX) == !over);   /* kills vs-damaged-funding, vs-damaged-over */
        }
    }
    /* a plan this software reads and payouts it does not: at the end date nothing could go out, and the line says so */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
    vj_open(GZ_XE_REC_PAYOUTS_HELD);
    gz_rmsg_put(&VW_R, 0, VT_SCOPE, 32);
    vj_op(2, VT_TX);
    gz_rmsg_put(&VW_R, 126, none, 1);
    vj_shut();
    CHECK(vt_alone(1));
    {
        const size_t mark = h_mark(&N[1]);
        (void)vt_resume(1);
        CHECK(h_said(&N[1], mark, "kept=exit_only exit=needs_newer_software"));   /* kills vs-held-unread-unsaid */
    }
    /* with every place taken by a live one, such an exit of a factory that found none is passed over too, its plan, its
     * payouts and the steps of that plan; one this software reads is the exit engine's */
    vj_new();
    for (int k = 0; k < GZ_VS_MAX + 1; k++) {
        memset(tx2, 0x40 + k, 32);
        vj_status(tx2, tx2, GZ_FUND_ST_LIVE, 0);
    }
    for (int k = 0; k < 2; k++) {
        vj_open(k ? GZ_XE_REC_PAYOUTS_HELD : GZ_XE_REC_PLAN);
        gz_rmsg_put(&VW_R, 0, tx2, 32);
        vj_op(k ? 2 : 4, tx2);
        gz_rmsg_put(&VW_R, 126, none, 1);
        vj_shut();
    }
    vj_exit(GZ_XE_REC_ENDED, tx2, tx2);
    vj_exit(GZ_XE_REC_PLAN, tx2, tx2);
    vj_scan(1);
    CHECK(N[1].n->vs.lost > 0 && vt_locked(1, tx2, tx2));
    for (int k = 0; k < 3; k++) CHECK(gz_vs_pass_exit(N[1].n, &VJ.r[GZ_VS_MAX + 1 + k]));   /* kills vs-pass-lost, vs-pass-lost-steps */
    CHECK(!gz_vs_pass_exit(N[1].n, &VJ.r[GZ_VS_MAX + 4]));
    memset(tx2, 0x40, 32);                                              /* a step of one that has its place */
    vj_exit(GZ_XE_REC_ENDED, tx2, tx2);
    CHECK(!gz_vs_pass_exit(N[1].n, &VJ.r[VJ.n - 1]));                   /* kills vs-pass-lost-any */
    memset(tx2, 0x6e, 32);
    /* an exit this library cannot read: a plan or payouts with an even field of no form, or a solo tree's */
    for (int k = 0; k < 6; k++) {
        static const struct { uint32_t type; uint64_t funding, extra; int newer, solo; } x[6] = {
            {GZ_XE_REC_PLAN, 4, 0, 0, 0}, {GZ_XE_REC_PLAN, 4, 22, 0, 1}, {GZ_XE_REC_PLAN, 4, 126, 1, 0},
            {GZ_XE_REC_PAYOUTS_HELD, 2, 10, 0, 0}, {GZ_XE_REC_PAYOUTS_HELD, 2, 0, 0, 1}, {GZ_XE_REC_PAYOUTS_HELD, 2, 126, 1, 0}};
        const int want = x[k].newer || (x[k].solo && VT_MAX < 3);
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, 2, 2);
        vj_open(x[k].type);
        gz_rmsg_put(&VW_R, 0, VT_SCOPE, 32);
        vj_op(x[k].funding, VT_TX);
        if (x[k].extra) gz_rmsg_put(&VW_R, x[k].extra, none, 1);
        vj_shut();
        /* kills vs-exit-read, vs-unread-passed, and in the exit engine xe-form-plan-fields, xe-form-plan-solo, xe-form-held-fields,
         * xe-form-held-solo */
        CHECK(vt_alone(1) == want);
        {
            const size_t mark = h_mark(&N[1]);
            CHECK(vt_resume(1) == 1 + want);                            /* the other one has no proposal and no plan: a line */
            CHECK(h_said(&N[1], mark, "kept=exit_only exit=needs_newer_software") == want);   /* kills vs-exit-unsaid */
        }
        CHECK(gz_vs_pass_exit(N[1].n, &VJ.r[3]) == want);               /* kills vs-pass-nothing */
        /* what follows such a plan is passed over with it, until the next plan of the lobby; another lobby's never */
        vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, VT_TX);
        CHECK(gz_vs_pass_exit(N[1].n, &VJ.r[VJ.n - 1]) == (want && x[k].type == GZ_XE_REC_PLAN));   /* kills vs-pass-not-its-steps */
        vj_exit(GZ_XE_REC_ENDED, tx2, VT_TX);
        CHECK(!gz_vs_pass_exit(N[1].n, &VJ.r[VJ.n - 1]));
        vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, tx2);
        CHECK(!gz_vs_pass_exit(N[1].n, &VJ.r[VJ.n - 1]));
        CHECK(!gz_vs_pass_exit(N[1].n, &VJ.r[VJ.n - 3]));               /* kills vs-pass-after-a-plan */
    }
}

/* ---- a journal copied for a start, with this factory's two records beside it ------------------------------------------ */

static struct { int on, form, runs; uint8_t profile; uint32_t version; } VT;   /* what vt_taint adds */
static int VT_SAID;                                    /* starts that said a factory is kept to its exit */
static uint64_t VT_SENT_H;                             /* every transaction the started node sent, in order, as one number */
static size_t VT_SENT_N;

/* VJ's records behind what the journal holds, as the program that wrote its last batch would have saved them: a round's
 * proposal and its round_started in one batch, every other record in one of its own. */
static void vt_add(h_t *h)
{
    for (size_t i = 0; i < VJ.n; i++) {
        const gz_batch_id_t id = h->batches[h->n_batches - 1].id;
        h_batch_t *b;
        h_add_batch(h, id.incarnation, id.sequence + 1, VJ.r[i].type, VJ.r[i].bytes.data, VJ.r[i].bytes.len);
        if (VJ.r[i].type != GZ_SIGN_REC_ROUND_STARTED) continue;
        b = &h->batches[h->n_batches - 2];
        b->recs = realloc(b->recs, 2 * sizeof *b->recs);
        if (!b->recs) abort();
        b->recs[b->n++] = b[1].recs[0];
        free(b[1].recs);
        h->n_batches--;
    }
}
static void vt_taint(h_t *h)
{
    if (!VT.on) return;
    vj_new();
    vj_form(0x11, VT.form);
    vj_started(0x11);
    vj_profile(VT_SCOPE, VT_TX, VT.profile, VT.version);
    vt_add(h);
    VT.runs++;
}
static int VT_AT = SCRATCH;                             /* the node whose transactions are counted */
static void vt_trace(const void *hv, const gz_action_t *a)
{
    const h_t *h = hv;
    gz_bytes_t b = {NULL, 0};
    if (h != &N[VT_AT]) return;
    if (a->kind == GZ_ACTION_BROADCAST) b = a->u.broadcast.tx;
    if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) b = a->u.broadcast_package.txs;
    if (a->kind == GZ_ACTION_NOTIFY && a->u.notify.code == GZ_NOTIFY_LOG) {
        char t[160];
        h_text(a->u.notify.bytes, 0, t, sizeof t);
        VT_SAID += strstr(t, "kept=exit_only") != NULL;
    }
    for (size_t i = 0; i < b.len; i++) VT_SENT_H = (VT_SENT_H ^ b.data[i]) * 1099511628211u;
    VT_SENT_N += b.len > 0;
}

/* ---- the whole end-date suites with the factory locked down ------------------------------------------------------------ */

static void (*VT_SUITE)(const ct_world_t *w);
static void vt_suite(const ct_world_t *w)
{
    sw_ledger();
    vt_forms(w);
    VT_SUITE(w);
}
/* The suite once as it is and once with the factory's tree_profile damaged: its own checks hold both times, every start
 * says so, and what goes out is the same, byte for byte. */
static void vt_exits(void (*suite)(const ct_world_t *w), uint32_t seat, int form, uint8_t profile, uint32_t version)
{
    uint64_t sent[2];
    size_t n[2];
    VT_SUITE = suite;
    CT_BODY = vt_suite;
    CT_JOURNAL = vt_taint;
    h_trace = vt_trace;
    VT.form = form;
    VT.profile = profile;
    VT.version = version;
    for (int on = 0; on <= 1; on++) {
        VT.on = on;
        VT.runs = VT_SAID = 0;
        VT_SENT_H = 14695981039346656037u;
        VT_SENT_N = 0;
        zd_gate_at(seat);
        sent[on] = VT_SENT_H;
        n[on] = VT_SENT_N;
        CHECK(on ? VT.runs > 10 && VT_SAID >= VT.runs : VT_SAID == 0);
    }
    CHECK(n[0] > 50 && n[0] == n[1] && sent[0] == sent[1]);
    printf("  locked down at seat %u: %d starts, %u transactions sent, %s\n", (unsigned)seat, VT.runs, (unsigned)n[1],
           n[0] == n[1] && sent[0] == sent[1] ? "the same as without" : "NOT the same as without");
    VT.on = 0;
    h_trace = NULL;
    CT_JOURNAL = NULL;
    CT_BODY = NULL;
}

/* ---- a folder the node wrote, from the ack to Live --------------------------------------------------------------------- */

static int VT_LOCK_FORM;

/* The journal edited as VE says: the factory's proposal as form `form`, its tree_profile (profile 0: none). */
static struct { int form; uint8_t profile; uint32_t version; int shape; } VE;   /* shape: VTB_*, the record's */
static void vt_edit(h_t *h)
{
    static uint8_t msg[VT_MSG + 64];
    for (size_t b = 0; b < h->n_batches; b++) {
        size_t to = 0;
        for (size_t i = 0; i < h->batches[b].n; i++) {
            gz_record_t *r = &h->batches[b].recs[i];
            gz_bytes_t v;
            int drop = 0;
            if (r->type == GZ_FUND_REC_PROFILE) {
                CHECK(gz_rec_find(r->bytes, 6, &v) == 1);
                *(uint8_t *)(uintptr_t)v.data = VE.profile;
                CHECK(gz_rec_find(r->bytes, 10, &v) == 1);
                gz_put_u32((uint8_t *)(uintptr_t)v.data, VE.version);
                drop = VE.profile == 0;
                if (VE.shape != VTB_FIT) {
                    vj_new();
                    vj_shape(VE.shape, VT_SCOPE, VT_TX, VE.profile, VE.version);
                    free((void *)(uintptr_t)r->bytes.data);
                    r->bytes.len = VJ.r[0].bytes.len;
                    r->bytes.data = malloc(r->bytes.len + 1);
                    memcpy((void *)(uintptr_t)r->bytes.data, VJ.r[0].bytes.data, r->bytes.len);
                }
            } else if (r->type == GZ_SIGN_REC_ROUND_PROPOSAL) {
                vj_new();
                vj_form(0x11, VE.form == VTF_NONE ? VTF_RULE1 : VE.form);
                drop = VE.form == VTF_NONE;
                CHECK(VJ.r[0].bytes.len <= sizeof msg);
                free((void *)(uintptr_t)r->bytes.data);
                r->bytes.data = malloc(VJ.r[0].bytes.len);
                memcpy((void *)(uintptr_t)r->bytes.data, VJ.r[0].bytes.data, VJ.r[0].bytes.len);
                r->bytes.len = VJ.r[0].bytes.len;
            } else if (r->type == GZ_SIGN_REC_ROUND_STARTED || r->type == GZ_SIGN_REC_ROUND_ENDED) {
                drop = VE.form == VTF_NONE;             /* the round is not in the journal at all */
            }
            if (drop) free((void *)(uintptr_t)r->bytes.data);
            else h->batches[b].recs[to++] = *r;
        }
        h->batches[b].n = to;
    }
}

static const gz_record_t *vt_last(const h_t *h, uint32_t type, size_t *count)
{
    const gz_record_t *r = NULL;
    if (count) *count = 0;
    for (size_t b = 0; b < h->n_batches; b++)
        for (size_t i = 0; i < h->batches[b].n; i++)
            if (h->batches[b].recs[i].type == type) { r = &h->batches[b].recs[i]; if (count) ++*count; }
    return r;
}
static int vt_profile_is(const h_t *h, uint8_t profile, uint32_t version)   /* one tree_profile, of this */
{
    size_t n;
    gz_bytes_t p, v;
    const gz_record_t *r = vt_last(h, GZ_FUND_REC_PROFILE, &n);
    return n == 1 && gz_rec_find(r->bytes, 6, &p) == 1 && p.data[0] == profile && gz_rec_find(r->bytes, 10, &v) == 1 && gz_get_u32(v.data) == version;
}
static int vt_state_is(const h_t *h, uint8_t state)
{
    gz_bytes_t v;
    const gz_record_t *r = vt_last(h, GZ_FUND_REC_STATUS, NULL);
    return r && gz_rec_find(r->bytes, 6, &v) == 1 && v.data[0] == state;
}
static void vt_bury(int n)                              /* the funding, three deep at height 1,005 */
{
    gz_event_t ev;
    w_tip(n, 1005);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    ev.u.chain.is_tx = 1;
    memcpy(ev.u.chain.txid, VT_TX, 32);
    ev.u.chain.confirmations = gz_exit_signet().B;
    ev.u.chain.height = 1006 - gz_exit_signet().B;
    CHECK(w_event(n, &ev) == GZ_OK);
    w_run(2000, 100);                                   /* the funding engine takes one step a tick */
    for (uint32_t h = 1006; h < 1010; h++) w_tip(n, h);
}

/* The kept folder of the software before this one (verstart_old.h), into h in place of what it holds: row e. */
#include "verstart_old.h"
#include "verstart_solo.h"
static uint8_t VT_BYTES[(sizeof VT_OLD_HEX > sizeof VT_SOLO_HEX ? sizeof VT_OLD_HEX : sizeof VT_SOLO_HEX) / 2];
static void vt_unpack(h_t *h, const char *hex, int keep)   /* keep 1: behind what it holds, numbered on */
{
    size_t at = 0, n = 0;
    for (size_t i = 0; hex[i]; i += 2) {
        unsigned b;
        CHECK(sscanf(hex + i, "%2x", &b) == 1);
        VT_BYTES[n++] = (uint8_t)b;
    }
    size_t had;
    for (size_t b = 0; !keep && b < h->n_batches; b++) {
        for (size_t i = 0; i < h->batches[b].n; i++) free((void *)(uintptr_t)h->batches[b].recs[i].bytes.data);
        free(h->batches[b].recs);
    }
    if (!keep) h->n_batches = 0;
    had = h->n_batches;
    while (at + 12 <= n) {
        const uint32_t inc = gz_get_u32(VT_BYTES + at), seq = gz_get_u32(VT_BYTES + at + 4), recs = gz_get_u32(VT_BYTES + at + 8);
        h_batch_t *d = &h->batches[h->n_batches++];
        at += 12;
        memset(d, 0, sizeof *d);
        d->id.incarnation = had ? h->batches[had - 1].id.incarnation : inc;
        d->id.sequence = had ? h->batches[had - 1].id.sequence + seq : seq;
        d->injected = 1;
        d->recs = calloc(recs ? recs : 1, sizeof *d->recs);
        for (; d->n < recs && at + 8 <= n; d->n++) {
            const size_t len = gz_get_u32(VT_BYTES + at + 4);
            if (len > n - at - 8) break;
            d->recs[d->n].type = gz_get_u32(VT_BYTES + at);
            d->recs[d->n].bytes.data = malloc(len + 1);
            d->recs[d->n].bytes.len = len;
            memcpy((void *)(uintptr_t)d->recs[d->n].bytes.data, VT_BYTES + at + 8, len);
            if (d->recs[d->n].type == GZ_SIGN_REC_ROUND_PROPOSAL) vj_names_round((uint8_t *)(uintptr_t)d->recs[d->n].bytes.data, len);
            at += 8 + len;
        }
        CHECK(d->n == recs);
    }
    CHECK(at == n && h->n_batches > had + 10);
}
static void vt_old(h_t *h) { vt_unpack(h, VT_OLD_HEX, 0); }
static void vt_solo(h_t *h) { vt_unpack(h, VT_SOLO_HEX, 0); }
/* 1 when x is y and one field more: a channel_open's field 35, the channel's slot (journal.md, 2027-01-01), which the
 * software that wrote the kept folders did not save yet. */
static int vt_slot_more(const gz_record_t *x, const gz_record_t *y)
{
    const uint8_t *a = x->bytes.data, *b = y->bytes.data;
    const size_t n = y->bytes.len;
    size_t at = 0;
    if (x->type != 0x00050002u || x->bytes.len != n + 3) return 0;
    while (at < n && a[at] == b[at]) at++;
    return a[at] == 35 && a[at + 1] == 1 && a[at + 2] < GZ_NODE_MAX_CHANNELS && !memcmp(a + at + 3, b + at, n - at);
}
/* Every record this version writes on the way to Live is what that one wrote, byte for byte, but for the number in
 * tree_profile, 2 now, 1 then (`want` 1; 0: no byte differs), and the slot of its one channel. */
static h_t VT_THEN;
static void vt_same_bytes(const h_t *now, const h_t *then, size_t want)
{
    size_t differ = 0, slots = 0;
    CHECK(now->n_batches == then->n_batches);
    for (size_t b = 0; b < now->n_batches && b < then->n_batches; b++) {
        CHECK(now->batches[b].n == then->batches[b].n);
        for (size_t i = 0; i < now->batches[b].n && i < then->batches[b].n; i++) {
            const gz_record_t *x = &now->batches[b].recs[i], *y = &then->batches[b].recs[i];
            if (x->type == y->type && vt_slot_more(x, y)) { slots++; continue; }
            CHECK(x->type == y->type && x->bytes.len == y->bytes.len);
            if (x->type != y->type || x->bytes.len != y->bytes.len) return;
            for (size_t k = 0; k < x->bytes.len; k++)
                if (x->bytes.data[k] != y->bytes.data[k]) {
                    CHECK(x->type == GZ_FUND_REC_PROFILE && x->bytes.data[k] == 2 && y->bytes.data[k] == 1);
                    differ++;
                }
        }
    }
    CHECK(differ == want && slots == 1);
}

static void vt_chain(const gz_chain_event_t *c)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain = *c;
    CHECK(w_event(VT_AT, &ev) == GZ_OK);
}
/* What the started node sends at the end date of its factory, as one number; 0: nothing. Its exit begins there by itself,
 * from the transactions its plan and its payouts hold. */
static uint64_t vt_at_end(const ct_world_t *w)
{
    const gz_xe_t *x = gz_xs_find(N[VT_AT].n, w->scope);
    gz_chain_event_t t;
    uint32_t e;
    if (!x || !x->have_plan) return 0;
    e = x->plan.end_height;
    VT_SENT_H = 14695981039346656037u;
    VT_SENT_N = 0;
    h_trace = vt_trace;
    for (uint32_t h = e - 1; h < e + 2; h++) {
        const size_t mark = h_mark(&N[VT_AT]);
        w_tip(VT_AT, h);
        memset(&t, 0, sizeof t);
        t.kind = GZ_CHAIN_TIP_SYNCED;
        t.height = h;
        vt_chain(&t);
        for (size_t i = mark; i < N[VT_AT].n_log; i++) {   /* the chain view's first answer to each watch of the exit: unspent */
            gz_chain_event_t c;
            if (N[VT_AT].log[i].a.kind != GZ_ACTION_WATCH_OUTPOINT) continue;
            memset(&c, 0, sizeof c);
            c.kind = GZ_CHAIN_WATCH_SYNCED;
            c.outpoint = N[VT_AT].log[i].a.u.watch_outpoint.outpoint;
            vt_chain(&c);
        }
    }
    h_trace = NULL;
    return VT_SENT_N ? VT_SENT_H : 0;
}

/* Newer software's folder (a live solo-tree factory) in the hands of this library, alone and behind a live factory of its
 * own (VT_BESIDE: that one keeps its lobby, the solo one gets another). The library that knows a solo tree loads
 * it as it is. A release starts all the same: that factory locked down and the person told that it needs the newer
 * software, its exit's records left in the journal, nothing sent for it; the other factory goes on, and its end date
 * comes as ever. */
static int VT_BESIDE;
static uint8_t VT_SCOPE2[32], VT_SCOPE3[32], VT_TX3[32];
static void vt_rename(uint8_t *b, size_t len, const uint8_t from[32], const uint8_t to[32])
{
    for (size_t i = 0; i + 32 <= len; i++) if (!memcmp(b + i, from, 32)) memcpy(b + i, to, 32);
}
static void vt_solo_in(h_t *h)
{
    static uint8_t round[32], round2[32];
    const size_t own = h->n_batches;
    vt_unpack(h, VT_SOLO_HEX, VT_BESIDE);
    {                                                   /* its lobby and its funding, as its tree_profile names them */
        gz_bytes_t v;
        const gz_record_t *r = vt_last(h, GZ_FUND_REC_PROFILE, NULL);
        CHECK(gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 32);
        memcpy(VT_SCOPE3, v.data, 32);
        CHECK(gz_rec_find(r->bytes, 4, &v) == 1 && v.len == 36);
        memcpy(VT_TX3, v.data, 32);
    }
    if (!VT_BESIDE) return;
    memset(round, 0x11, 32);
    memset(round2, 0x12, 32);
    for (size_t b = own; b < h->n_batches; b++) {
        size_t to = 0;
        for (size_t i = 0; i < h->batches[b].n; i++) {
            gz_record_t *r = &h->batches[b].recs[i];
            uint8_t *p = (uint8_t *)(uintptr_t)r->bytes.data;
            const uint32_t t = r->type;
            /* its tree alone: the round, the exit and the funding (its lobby and its channel are another day's) */
            if (t == GZ_SIGN_REC_ROUND_PROPOSAL || t == GZ_SIGN_REC_EXPOSURE || t == GZ_XE_REC_PLAN || t == GZ_XE_REC_PAYOUTS_HELD ||
                t == GZ_FUND_REC_STATUS || t == GZ_FUND_REC_PROFILE || t == GZ_SIGN_REC_ROUND_STARTED) {
                vt_rename(p, r->bytes.len, VT_SCOPE3, VT_SCOPE2);
                vt_rename(p, r->bytes.len, round, round2);
                h->batches[b].recs[to++] = *r;
            } else {
                free(p);
            }
        }
        h->batches[b].n = to;
    }
}
static void vt_solo_kept(const ct_world_t *w)
{
    memset(VT_SCOPE2, 0x4a, 32);
    for (VT_BESIDE = 0; VT_BESIDE <= !ZD_SOLO; VT_BESIDE++) {
        const uint8_t *sc = VT_BESIDE ? VT_SCOPE2 : VT_SCOPE3, *tx = VT_TX3;
        const int kept = VT_MAX < 3;
        const gz_xe_t *x;
        chp_chan_t *k;
        size_t plans, held;
        const int fails = check_failures;
        if (!kept && !ZD_SOLO) continue;                /* the solo library: its own folder, in its own world */
        CT_JOURNAL = vt_solo_in;
        sw_ledger();
        CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK);
        CT_JOURNAL = NULL;
        x = gz_xs_find(N[SCRATCH].n, sc);
        CHECK(vt_locked(SCRATCH, sc, tx) == kept);
        CHECK(h_said(&N[SCRATCH], 0, "kept=exit_only exit=needs_newer_software") == kept);
        CHECK((view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_of(tx)) != NULL) == kept);
        CHECK((x && x->have_plan) == !kept);            /* kills exit-unread-passed */
        CHECK(vt_last(&N[SCRATCH], GZ_XE_REC_PLAN, &plans) && vt_last(&N[SCRATCH], GZ_XE_REC_PAYOUTS_HELD, &held) &&
              plans == 1u + (size_t)VT_BESIDE && held == 1u + (size_t)VT_BESIDE);
        if (VT_BESIDE) {
            CHECK(!vt_locked(SCRATCH, VT_SCOPE, VT_TX) && k && k->active && !gz_che_frozen(&k->e));
            CHECK(!view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()) && vt_at_end(w) != 0);
        } else if (kept) {
            for (uint32_t t = 1399; t < 1403; t++) { ea_tip(t); ea_answered(t); }
            CHECK(!h_count(&N[SCRATCH], 0, GZ_ACTION_BROADCAST) && !h_count(&N[SCRATCH], 0, GZ_ACTION_BROADCAST_PACKAGE));
        }
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        if (check_failures > fails) {
            printf("  vt_solo_kept: beside %d\n", VT_BESIDE);
            for (size_t i = 0; i < N[SCRATCH].n_log; i++) if (N[SCRATCH].log[i].text[0]) printf("  | %s\n", N[SCRATCH].log[i].text);
        }
        op_replay_end();
    }
    VT_BESIDE = 0;
}

/* ---- one record of one factory, damaged, beside a whole one (rev474b H-1b) ------------------------------------------------ */

/* The node's own live folder, and behind it its tree again under another lobby: a second live factory. One record of the
 * second is then damaged in one way, for every record a start reads of one factory and need not stop at. */
enum { VTD_NONE = 0, VTD_PROFILE,                       /* tree_profile, a shape of VTB_* (`how`) */
       VTD_PROPOSAL, VTD_PLAN, VTD_HELD,                /* round_proposal, exit_plan, payouts_held, a damage of VTH_* */
       VTD_LIVE, VTD_GUARD,                             /* exit_live, funding_guard, the same damages */
       VTD_EARLIER, VTD_LATER, VTD_PLANLESS, VTD_OTHERS,   /* round_proposal cut: with another round's whole on the same funding before it, or
                                                         * behind it; with no plan and no payouts saved; or that other round's, its own whole */
       VTD_STEP, VTD_STARTED, VTD_ENDED, VTD_SPEND, VTD_SEEN,   /* a step of the exit with its lobby alone in it, behind the rest: a field
                                                         * begun and not there, or no other field at all */
       VTD_N };
enum { VTH_CUT = 0, VTH_TAIL, VTH_SHORT, VTH_HALF, VTH_TWICE, VTH_UNFIT, VTH_N };   /* the last byte lost; one more; its scope or id and no more; half of
                                                         * it; the record again; payouts of another member's path, or a proposal without its terms digest */
static struct { int what, how; } VD;
static void vd_set(gz_record_t *r, const uint8_t *b, size_t n)
{
    uint8_t *p = malloc(n + 1);
    if (!p) abort();
    memcpy(p, b, n);
    free((void *)(uintptr_t)r->bytes.data);
    r->bytes.data = p;
    r->bytes.len = n;
}
static void vd_damage(h_t *h, size_t b, size_t i)
{
    gz_record_t *r = &h->batches[b].recs[i];
    const size_t n = r->bytes.len;
    uint8_t *p = malloc(n + 1);
    size_t to = n;
    if (!p) abort();
    memcpy(p, r->bytes.data, n);
    p[n] = 0;
    if (VD.how == VTH_CUT) to = n - 1;
    if (VD.how == VTH_TAIL) to = n + 1;
    if (VD.how == VTH_SHORT) to = 34;
    if (VD.how == VTH_HALF) to = n / 2;
    if (VD.how == VTH_UNFIT && r->type == GZ_SIGN_REC_ROUND_PROPOSAL) {
        gz_bytes_t m, rs, v;                            /* its terms digest under an odd number: a record it must have is gone */
        const uint8_t *scope, *recs;
        uint16_t kind;
        size_t len;
        CHECK(gz_rec_find(r->bytes, 4, &m) == 1 && gz_rmsg_open(m.data, m.len, &kind, &scope, &recs, &len) == GZ_RMSG_OK);
        rs.data = recs;
        rs.len = len;
        CHECK(gz_rec_find(rs, 10, &v) == 1 && v.len == 32 && v.data[-2] == 10);
        p[(size_t)(v.data - r->bytes.data) - 2] = 11;
    } else if (VD.how == VTH_UNFIT) {
        gz_bytes_t v;
        CHECK(gz_rec_find(r->bytes, r->type == GZ_XE_REC_PLAN ? 8 : 6, &v) == 1 && v.len == 4);
        p[(size_t)(v.data - r->bytes.data) + 3] ^= 1;
    }
    if (VD.how == VTH_TWICE) {
        const gz_batch_id_t id = h->batches[h->n_batches - 1].id;
        h_add_batch(h, id.incarnation, id.sequence + 1, r->type, p, n);
    } else {
        vd_set(r, p, to);
    }
    free(p);
}
static void vt_cut(h_t *h)
{
    memset(&VD, 0, sizeof VD);
    for (size_t k = 0; k < h->n_batches; k++)
        for (size_t i = 0; i < h->batches[k].n; i++)
            if (h->batches[k].recs[i].type == GZ_SIGN_REC_ROUND_PROPOSAL) { vd_damage(h, k, i); return; }
    CHECK(0);
}
/* Its partial signatures out, whole as the signing engine saves it: with the tree its funding_status names, the round acked. */
static void vd_exposed(uint8_t round, const uint8_t scope[32])
{
    uint8_t id[32], tx[64] = {2}, item[72] = {0}, at[8] = {0}, msg[GZ_RMSG_HEADER + 8];
    const size_t n = gz_rmsg_header(msg, sizeof msg, GZ_KIND_ROUND_PARTIAL_SIGS, scope);
    memset(id, round, 32);
    CHECK(n == GZ_RMSG_HEADER);
    vj_open(GZ_SIGN_REC_EXPOSURE);
    gz_rmsg_put(&VW_R, 2, id, 32);
    vj_u8(4, 0);
    vj_op(6, VT_TX);
    gz_rmsg_put(&VW_R, 8, tx, sizeof tx);
    gz_rmsg_put(&VW_R, 10, VT_TREE, 32);
    gz_rmsg_put(&VW_R, 12, item, 72);
    gz_rmsg_put(&VW_R, 14, at, 8);
    gz_rmsg_put(&VW_R, 16, msg, n);
    vj_shut();
}
static void vt_second(h_t *h)
{
    static uint8_t round[32], round2[32], b[40];
    const size_t own = h->n_batches;
    memset(round, 0x11, 32);
    memset(round2, 0x12, 32);
    for (size_t k = 0; k < own; k++)
        for (size_t i = 0; i < h->batches[k].n; i++) {
            const gz_record_t *r = &h->batches[k].recs[i];
            const gz_batch_id_t id = h->batches[h->n_batches - 1].id;
            const uint32_t t = r->type;
            uint8_t *p;
            if (t != GZ_SIGN_REC_EXPOSURE && t != GZ_XE_REC_PLAN && t != GZ_XE_REC_PAYOUTS_HELD && t != GZ_FUND_REC_STATUS && t != GZ_FUND_REC_PROFILE &&
                t != GZ_XS_REC_LIVE && t != GZ_FUND_REC_GUARD) continue;
            if (VD.what == VTD_PLANLESS && (t == GZ_XE_REC_PLAN || t == GZ_XE_REC_PAYOUTS_HELD)) continue;
            p = malloc(r->bytes.len + 1);
            if (!p) abort();
            memcpy(p, r->bytes.data, r->bytes.len);
            vt_rename(p, r->bytes.len, VT_SCOPE, VT_SCOPE2);
            vt_rename(p, r->bytes.len, round, round2);
            h_add_batch(h, id.incarnation, id.sequence + 1, t, p, r->bytes.len);
            free(p);
        }
    /* its round, under a key this seat no longer has (vj_started); another attempt's beside it, which it never acked */
    for (int o = 0; o < 3; o++) {
        const int other = o != 1, cut = other ? VD.what == VTD_OTHERS : VD.what == VTD_EARLIER || VD.what == VTD_LATER || VD.what == VTD_PLANLESS;
        if (o == 0 && VD.what != VTD_EARLIER) continue;
        if (o == 2 && VD.what != VTD_LATER && VD.what != VTD_OTHERS) continue;
        vj_new();
        vj_form(other ? 0x13 : 0x12, VTF_RULE1);   /* each fits the tree_profile: nothing else locks it */
        vt_rename((uint8_t *)(uintptr_t)VJ.r[0].bytes.data, VJ.r[0].bytes.len, VT_SCOPE, VT_SCOPE2);
        if (cut) VJ.r[0].bytes.len--;
        vj_started(other ? 0x13 : 0x12);
        vt_add(h);
    }
    vj_new();
    vd_exposed(0x11, VT_SCOPE);
    vd_exposed(0x12, VT_SCOPE2);
    vt_add(h);
    if (VD.what >= VTD_EARLIER && VD.what <= VTD_OTHERS) return;
    if (VD.what >= VTD_STEP) {
        static const uint32_t type[] = {GZ_XE_REC_STEP, GZ_XE_REC_STARTED, GZ_XE_REC_ENDED, GZ_XE_REC_SPEND, GZ_XE_REC_SEEN};
        const gz_batch_id_t id = h->batches[h->n_batches - 1].id;
        b[0] = 0;
        b[1] = 32;
        memcpy(b + 2, VT_SCOPE2, 32);
        b[34] = 2;                                      /* a field begun and not there */
        h_add_batch(h, id.incarnation, id.sequence + 1, type[VD.what - VTD_STEP], b, VD.how ? 34 : 35);
        return;
    }
    for (size_t k = own; VD.what && k < h->n_batches; k++)
        for (size_t i = 0; i < h->batches[k].n; i++) {
            gz_record_t *r = &h->batches[k].recs[i];
            if (VD.what == VTD_PROFILE && r->type == GZ_FUND_REC_PROFILE) {
                vj_new();
                vj_shape(VD.how, VT_SCOPE2, VT_TX, 2, 2);
                vd_set(r, VJ.r[0].bytes.data, VJ.r[0].bytes.len);
                return;
            }
            if ((VD.what == VTD_PROPOSAL && r->type == GZ_SIGN_REC_ROUND_PROPOSAL) || (VD.what == VTD_PLAN && r->type == GZ_XE_REC_PLAN) ||
                (VD.what == VTD_HELD && r->type == GZ_XE_REC_PAYOUTS_HELD) || (VD.what == VTD_LIVE && r->type == GZ_XS_REC_LIVE) ||
                (VD.what == VTD_GUARD && r->type == GZ_FUND_REC_GUARD)) {
                vd_damage(h, k, i);
                return;
            }
        }
    CHECK(!VD.what);
}
/* Each of them: the wallet starts, that one is kept to its exit and said, the first works as before, and so again at the
 * next start. At the end date the first's transactions go out, and the second's too wherever its exit can be read. */
static void vt_beside(const ct_world_t *w)
{
    enum { LG_TWICE_QUIET = 1000 };
    uint64_t both = 0, one;
    int twice = 0;
    chp_chan_t *k;
    memset(VT_SCOPE2, 0x4a, 32);
    CT_JOURNAL = NULL;
    sw_ledger();
    CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK);
    one = vt_at_end(w);
    CHECK(one != 0);
    op_replay_end();
    for (VD.what = 0; VD.what < VTD_N; VD.what++) {
        const int hows = VD.what == VTD_PROFILE ? VTB_N : VD.what >= VTD_PROPOSAL && VD.what <= VTD_HELD ? VTH_N :
                         VD.what == VTD_LIVE || VD.what == VTD_GUARD ? VTH_UNFIT : VD.what >= VTD_STEP ? 2 : 1;
        for (VD.how = 0; VD.how < hows; VD.how++) {
            const int fails = check_failures, no_exit = VD.what == VTD_PLAN || VD.what == VTD_HELD, none = no_exit || VD.what == VTD_PLANLESS;
            const int round = VD.what == VTD_PROPOSAL || (VD.what >= VTD_EARLIER && VD.what <= VTD_PLANLESS);
            const int bad = VD.what && VD.what != VTD_OTHERS && !(VD.what == VTD_PROFILE && VD.how <= VTB_ODD);
            const h_t *h = &N[SCRATCH];
            gz_status_t st;
            uint64_t ends;
            if (VD.what == VTD_PLAN && VD.how == VTH_TWICE) continue;        /* a later plan replaces an earlier one: no damage */
            if (VD.what == VTD_PROPOSAL && VD.how == VTH_TWICE) continue;    /* without its round_started: a broken batch, not a record */
            if (VD.what == VTD_LIVE && (VD.how == VTH_SHORT || VD.how == VTH_TWICE)) continue;   /* its funding not said, or said again: none either */
            CT_JOURNAL = vt_second;
            sw_ledger();
            st = op_replay(1, N[1].n_batches, &k);
            CT_JOURNAL = NULL;
            CHECK(st == GZ_OK);                         /* kills vs-exit-not-dropped, vs-damaged-hook, vs-guard-not-dropped, vs-live-refused */
            if (st == GZ_OK) {
                CHECK(vt_locked(SCRATCH, VT_SCOPE2, VT_TX) == bad && !vt_locked(SCRATCH, VT_SCOPE, VT_TX));   /* kills vs-drop-every-lobby */
                CHECK(k && k->active && !gz_che_frozen(&k->e));
                CHECK(h_said(h, 0, " scope=4a4a4a4a kept=exit_only") == bad);
                CHECK(h_said(h, 0, "kept=exit_only exit=unreadable") == no_exit);
                CHECK(h_said(h, 0, "exit-records-damaged") == (no_exit || VD.what == VTD_LIVE || VD.what >= VTD_STEP));      /* kills vs-drop-unlocked, vs-step-unlocked */
                CHECK(h_said(h, 0, "funding-guard-damaged") == (VD.what == VTD_GUARD));
                CHECK(h_said(h, 0, "kept=exit_only exit=none_saved") == (VD.what == VTD_PLANLESS));   /* kills vs-none-saved-unsaid */
                CHECK(h_said(h, 0, "builder-version-no-records") == round);   /* kills vs-damaged-proposal-newer */
                CHECK((view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()) != NULL) == bad);
                CHECK((gz_xs_find(N[SCRATCH].n, VT_SCOPE2) != NULL) == !none);   /* kills vs-drop-keeps, vs-dropped-read */
                sw_ledger();
                ea_restart();
                CHECK(vt_locked(SCRATCH, VT_SCOPE2, VT_TX) == bad && !vt_locked(SCRATCH, VT_SCOPE, VT_TX));
                CHECK(gz_node_error_status(h->n) == GZ_OK);
                {   /* two exits of one tree send the same transactions, which the ledger of acts (by txid) takes for one
                     * act entered twice: not counted where both run, and there alone */
                    const int lg = LG_ERRORS;
                    if (!none) LG_ERRORS = LG_TWICE_QUIET;
                    ends = vt_at_end(w);
                    if (!none) {
                        if (!VD.what) twice = LG_ERRORS - LG_TWICE_QUIET;
                        CHECK(twice > 0 && LG_ERRORS - LG_TWICE_QUIET == twice);   /* as many as with nothing damaged, and no other */
                        LG_ERRORS = lg;
                    }
                }
                if (!VD.what) { both = ends; CHECK(both != one); }
                CHECK(ends == (none ? one : both));
                CHECK((gz_xs_find(N[SCRATCH].n, VT_SCOPE2) != NULL) == !none);
                CHECK(gz_node_error_status(h->n) == GZ_OK);
            }
            op_replay_end();
            if (check_failures > fails) {
                printf("  vt_beside: record %d, damage %d\n", VD.what, VD.how);
                for (size_t i = 0; i < h->n_log; i++) if (strstr(h->log[i].text, "scope=4a4a")) printf("  | %s\n", h->log[i].text);
            }
        }
    }
    memset(&VD, 0, sizeof VD);
}

/* A host whose factory's proposal is newer software's, or cannot be read in any way, or whose exit_live cannot: it starts, says
 * so, and sets the channel over that tree not up. As it was, the channel is there. Its funding is the member's, planned and awaited. */
static int vw_plan(void *c, uint64_t a, const uint8_t sc[34], uint64_t fr, const gz_outpoint_t *ms, uint8_t *tx, size_t cap,
                   size_t *tl, gz_fund_prevout_t *pv, size_t mp, size_t *np)
{ (void)c; (void)a; (void)sc; (void)fr; (void)ms; (void)tx; (void)cap; (void)tl; (void)pv; (void)mp; (void)np; return 0; }
static int vw_sign(void *c, const uint8_t t[32], uint8_t *o, size_t cap, size_t *ol) { (void)c; (void)t; (void)o; (void)cap; (void)ol; return 0; }
static int vw_adopt(void *c, const uint8_t *t, size_t l, const uint8_t s[34], uint64_t a) { (void)c; (void)t; (void)l; (void)s; (void)a; return 1; }
static void vw_release(void *c, const uint8_t *t, size_t l) { (void)c; (void)t; (void)l; }
static int vw_back(void *c, const uint8_t t[32], uint32_t i, uint64_t f, uint8_t *o, size_t cap, size_t *ol)
{ (void)c; (void)t; (void)i; (void)f; (void)o; (void)cap; (void)ol; return 0; }
static gz_wallet_port_t VT_WALLET;                      /* whole, so that this host has its funding engine; never asked to plan */
static int VT_HOW = VTH_N;                              /* a damage of its proposal; VTH_TAIL: empty */
static void vt_add_host(h_t *h)
{
    static const uint8_t check[32] = {1};
    uint8_t prev[43] = {0};
    gz_bytes_t tx;
    /* the engine's rounds are the test's own, so its journal cannot know one that has ended (rd_kill) */
    for (size_t b = 0; b < h->n_batches; b++)
        if (h->batches[b].n == 1 && h->batches[b].recs[0].type == GZ_SIGN_REC_ROUND_ENDED) {
            free((void *)(uintptr_t)h->batches[b].recs[0].bytes.data);
            h->batches[b].n = 0;
        }
    for (size_t b = 0; b < N[1].n_batches; b++)         /* the member's first funding_status has it */
        for (size_t i = 0; i < N[1].batches[b].n; i++)
            if (N[1].batches[b].recs[i].type == GZ_FUND_REC_STATUS && gz_rec_find(N[1].batches[b].recs[i].bytes, 12, &tx) == 1) goto found;
    CHECK(0);
    return;
found:
    VT_WALLET = WWALLET[SCRATCH];
    VT_WALLET.plan = vw_plan; VT_WALLET.sign_plan = vw_sign; VT_WALLET.adopt = vw_adopt; VT_WALLET.release = vw_release;
    VT_WALLET.spend_back = vw_back;
    h->cfg.wallet = &VT_WALLET;
    gz_put_u64(prev, 1000000);
    prev[8] = 34;
    prev[9] = 0x51;
    prev[10] = 0x20;
    vj_new();
    vj_open(GZ_FUND_REC_PLAN);
    gz_rmsg_put(&VW_R, 2, VT_SCOPE, 32);
    gz_rmsg_put(&VW_R, 4, check, 32);
    gz_rmsg_put(&VW_R, 6, "\0\1", 2);
    vj_u8(8, 0);
    gz_rmsg_put(&VW_R, 10, "\0\0\0\0\0\0\0\144", 8);
    gz_rmsg_put(&VW_R, 12, tx.data, tx.len);
    gz_rmsg_put(&VW_R, 14, prev, sizeof prev);
    vj_u32(16, 0);
    vj_shut();
    vj_open(GZ_FUND_REC_STATUS);
    gz_rmsg_put(&VW_R, 2, VT_SCOPE, 32);
    gz_rmsg_put(&VW_R, 4, VT_TX, 32);
    vj_u8(6, GZ_FUND_ST_AWAITING);
    vj_u32(8, 1000);
    vj_u32(10, 2000);
    vj_shut();
    vj_form(0x11, VT.form);
    if (VT_HOW < VTH_N) VJ.r[VJ.n - 1].bytes.len = VT_HOW == VTH_CUT ? VJ.r[VJ.n - 1].bytes.len - 1 : VT_HOW == VTH_SHORT ? 34 :
                                                   VT_HOW == VTH_HALF ? VJ.r[VJ.n - 1].bytes.len / 2 : 0;
    vj_started(0x11);
    vj_profile(VT_SCOPE, VT_TX, 1, 1);                  /* no host writes one: a line, and nothing else */
    vt_add(h);
}
/* Whose exit a damaged record is, and whose start is refused all the same: a host's, a record that is not an exit's of a
 * member, one that does not say its lobby, and one lobby more than the exits this node holds. Kills vs-drop-host. */
static void vt_drops(void)
{
    uint8_t b[36] = {0, 32};
    gz_record_t r = {GZ_XE_REC_STEP, {b, 35}};
    static vs_t was[2];
    for (int n = 0; n <= 1; n++) { was[n] = N[n].n->vs; memset(&N[n].n->vs, 0, sizeof N[n].n->vs); }
    memset(b + 2, 0x70, 32);
    CHECK(!gz_vs_drop_exit(N[0].n, &r));
    r.type = GZ_XE_REC_RELEASE;
    CHECK(!gz_vs_drop_exit(N[1].n, &r));
    r.type = GZ_XE_REC_STEP;
    r.bytes.len = 33;
    CHECK(!gz_vs_drop_exit(N[1].n, &r));
    r.bytes.len = 35;
    for (int k = 0; k <= GZ_NODE_EXIT_PLANS; k++) {
        b[2] = (uint8_t)k;
        CHECK(gz_vs_drop_exit(N[1].n, &r) == (k < GZ_NODE_EXIT_PLANS) && gz_vs_dropped(N[1].n, b + 2) == (k < GZ_NODE_EXIT_PLANS));
    }
    b[2] = 0;
    CHECK(gz_vs_drop_exit(N[1].n, &r) && gz_vs_pass_exit(N[1].n, &r) && N[1].n->vs.n_dropped == GZ_NODE_EXIT_PLANS);
    /* the same node as a host: no step of an exit is passed over */
    N[1].n->vs = was[1];
    N[1].n->cfg.host = 1;
    memcpy(b + 2, VT_SCOPE, 32);
    CHECK(!gz_vs_drop_exit(N[1].n, &r));
    N[1].n->cfg.host = 0;
    for (int n = 0; n <= 1; n++) N[n].n->vs = was[n];
}
static void vt_host(void)
{
    chp_chan_t *k;
    void *const mem = CT_XMEM;
    CT_XMEM = NULL;
    for (int i = 0; i < 6; i++) {
        static const uint8_t how[6] = {VTH_N, VTH_N, VTH_CUT, VTH_TAIL, VTH_SHORT, VTH_HALF};
        const int newer = i == 1, bad = i > 0;
        VT.form = newer ? VTF_UNKNOWN : VTF_RULE1;
        VT_HOW = how[i];
        CT_JOURNAL = vt_add_host;
        sw_ledger();
        CHECK(op_replay(0, N[0].n_batches, &k) == GZ_OK);
        CT_JOURNAL = NULL;
        CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == bad && k && k->active == !bad);   /* kills vs-host-set-up */
        CHECK(h_said(&N[SCRATCH], 0, "chan-terms-refused") == bad);
        CHECK(h_said(&N[SCRATCH], 0, "builder-version-no-records") == (bad && !newer));   /* kills vs-damaged-host */
        CHECK(h_said(&N[SCRATCH], 0, "builder-version-stray"));          /* kills vs-stray-host */
        CHECK(h_said(&N[SCRATCH], 0, "builder-version-newer") == newer);
        CHECK((view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()) != NULL) == bad);
        CHECK(!h_said(&N[SCRATCH], 0, "needs_newer") && !h_said(&N[SCRATCH], 0, "none_saved"));   /* its way out is its own recovery's records; kills vs-host-said-unread */
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
    }
    VT_HOW = VTH_N;
    CT_XMEM = mem;
}

/* What a start makes of one damaged record, asked of node 1, which holds this factory's plan and payouts. */
static void vt_kept(void)
{
    gz_node_t *n = N[1].n;
    gz_xe_t *x = gz_xs_find(n, VT_SCOPE);
    const size_t cap = n->xs_cap, atts = n->xs_att_cap;
    static vs_t was;
    uint8_t b[40] = {0, 32}, other[32], tx2[32];
    gz_record_t r = {GZ_XS_REC_LIVE, {b, 34}};
    const gz_batch_id_t at = {1, 9999};
    gz_bytes_t rs;
    int k = 0;
    was = n->vs;
    memset(other, 0x6d, 32);
    memset(tx2, 0x6e, 32);
    CHECK(x && x->have_plan && atts > 0);
    if (!x) return;
    while (k < (int)(sizeof n->xs_live / sizeof n->xs_live[0]) && !(n->xs_live[k].used && !memcmp(n->xs_live[k].scope, VT_SCOPE, 32))) k++;
    CHECK(k < (int)(sizeof n->xs_live / sizeof n->xs_live[0]));
    if (k == (int)(sizeof n->xs_live / sizeof n->xs_live[0])) return;
    /* exit_live: which funding went live is taken from its status and from the plan or the payouts held for it; with two live
     * ones, none, or one nothing is held for, it is not known, and what an earlier record said is not relied on */
    for (int i = 0; i < 6; i++) {
        const int known = i < 2 || i == 5;
        vj_new();
        if (i == 2) vj_status(VT_SCOPE, tx2, GZ_FUND_ST_LIVE, 0);
        vj_status(VT_SCOPE, VT_TX, i == 3 ? GZ_FUND_ST_ACKED : GZ_FUND_ST_LIVE, 1);
        if (i == 5) vj_status(VT_SCOPE, tx2, GZ_FUND_ST_ACKED, 0);
        vj_scan(1);
        memcpy(b + 2, VT_SCOPE, 32);
        memset(&n->xs_live[k].funding, 0x77, sizeof n->xs_live[k].funding);
        n->xs_live[k].has_funding = 1;
        if (i == 1 || i == 4) x->plan.funding.txid[0] ^= 1;             /* the plan is another attempt's */
        if (i == 4) n->xs_att_cap = 0;
        CHECK(gz_vs_drop_exit(n, &r) == 1);
        n->xs_att_cap = atts;
        if (i == 1 || i == 4) x->plan.funding.txid[0] ^= 1;
        /* kills vs-live-not-again, vs-live-two, vs-live-acked, vs-live-other-plan, vs-live-no-attempt, vs-live-stale */
        CHECK(n->xs_live[k].has_funding == known && (!known || (!memcmp(n->xs_live[k].funding.txid, VT_TX, 32) && n->xs_live[k].funding.vout == x->plan.funding.vout)));
        CHECK(vt_locked(1, VT_SCOPE, VT_TX) && gz_xs_find(n, VT_SCOPE) == x && !n->vs.n_dropped);
        n->xs_live[k].has_funding = 1;
        n->xs_live[k].funding = x->plan.funding;
    }
    /* one of a lobby this wallet does not have, or that names none: whose it is is not known. kills vs-drop-nobody */
    memcpy(b + 2, other, 32);
    CHECK(!gz_vs_drop_exit(n, &r));
    r.type = GZ_FUND_REC_GUARD;
    b[0] = 2;
    CHECK(!gz_vs_guard_damaged(n, &r));
    memcpy(b + 2, VT_SCOPE, 32);
    for (int i = 0; i < 4; i++) {                       /* whole; cut; another field first; another record of the funding's */
        vj_new();
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_scan(1);
        r.bytes.len = i == 1 ? 33 : 34;
        b[0] = i == 2 ? 4 : 2;
        r.type = i == 3 ? GZ_FUND_REC_STATUS : GZ_FUND_REC_GUARD;
        CHECK(gz_vs_guard_damaged(n, &r) == !i && vt_locked(1, VT_SCOPE, VT_TX) == !i);   /* kills vs-guard-any */
    }
    /* exit_ended, its plan held: taken for no end, but a factory whose funding is dead stays over, and is not locked */
    for (int dead = 0; dead <= 1; dead++) {
        vj_new();
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
        if (dead) vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_DEAD, 0);
        vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, VT_TX);
        vj_scan(1);
        CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
        CHECK(gz_vs_drop_exit(n, &VJ.r[VJ.n - 1]) == 1 && vt_locked(1, VT_SCOPE, VT_TX) == !dead);   /* kills vs-end-unread, vs-end-unread-dead, vs-drop-over */
        CHECK(gz_xs_find(n, VT_SCOPE) == x && !n->vs.n_dropped);        /* kills vs-step-drops-exit */
    }
    /* no place for one more: no damage of this one, so nothing of it is dropped (rev474d L-16) */
    vj_new();
    vj_exit(GZ_XE_REC_PLAN, other, tx2);
    n->xs_cap = 0;
    CHECK(gz_xs_load(n, &VJ.r[0], at) == GZ_ERR_NO_SPACE);              /* kills vs-full-is-damage */
    n->xs_cap = cap;
    n->xs_att_cap = 1;
    vj_new();
    vj_exit(GZ_XE_REC_PAYOUTS_HELD, VT_SCOPE, tx2);
    CHECK(op_att(1, VT_TX[0]) != NULL);                                    /* the one place is taken */
    CHECK(gz_xs_load(n, &VJ.r[0], at) == GZ_ERR_NO_SPACE);              /* kills vs-attempts-full-is-damage */
    n->xs_att_cap = atts;
    /* a damaged close on the factory's funding locks it, whichever round was acked. kills vs-damaged-close */
    {
        const uint8_t *scope, *recs;
        uint16_t kind;
        size_t len;
        memset(tx2, 0x12, 32);
        CHECK(gz_rmsg_open(VT_CLOSE, VT_CLOSE_L, &kind, &scope, &recs, &len) == GZ_RMSG_OK);
        rs.data = recs;
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_exposure(0x11, VT_TREE);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, 2, 2);
        CHECK(!vt_alone(1));
        CHECK(gz_vs_round_damaged(n, VT_SCOPE, rs.data, len, tx2) == 1 && vt_locked(1, VT_SCOPE, VT_TX));
    }
    n->vs = was;
}

static void vt_live(const ct_world_t *w)
{
    const uint8_t form = ZD_SOLO ? VTF_SOLO : VTF_RULE1;
    const uint32_t own = ZD_SOLO ? 3 : 2;
    gz_sign_round_t *r;
    chp_chan_t *k;
    size_t mark, from, n;
    uint64_t ends;
    int fails = check_failures;
    vt_forms(w);
    memset(w->r->id, 0x11, 32);                         /* the round its records name */
    if (ZD_SOLO) {
        gz_outpoint_t fo;
        uint32_t vout = 0;
        uint64_t amount = 0;
        uint8_t chan[32];
        if (!sc_setup(w)) return;
        for (int n = 0; n <= 1; n++) {                  /* the round is this seat's: its keys, as op_rounds gives them */
            memcpy(op_round(n)->def.participants[0].contribution_key, CT_LINK[1].remote.key, 33);
            memcpy(op_round(n)->def.participants[w->seat].contribution_key, CT_LINK[1].local.key, 33);
        }
        N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
        N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
        CHECK(gz_xs_init(N[1].n) == GZ_OK);
        CHECK(gz_tree_solo_channel(&ZD_T, w->seat - 1u, chan, &vout, &amount) == 1);
        sc_id(chan, vout, CT_ID);
        memcpy(fo.txid, w->r->def.funding_txid, 32);
        fo.vout = 0;
        CHECK(ct_reserve(0, w, 0, &CT_C[0]) == 200 && ct_reserve(1, w, w->prm->depth[w->seat - 1u], &CT_C[1]) == 200);
        CHECK(ct_open(1, w, &fo) == 200 && ct_open(0, w, &fo) == 200);
        for (int i = 0; i < 12; i++) w_turn();
        OP_HR = *op_round(0);
        OP_MR = *op_round(1);
    } else {
        op_world(w);
        N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = calloc(1, gz_node_exit_size());
        N[1].cfg.exit_mem_size = N[1].n->cfg.exit_mem_size = gz_node_exit_size();
        CHECK(gz_xs_init(N[1].n) == GZ_OK);
        op_start();
        for (int i = 0; i < 8; i++) w_turn();
    }
    CT_XMEM = calloc(1, gz_node_exit_size());
    CT_XSOLO = &SW_PORT;
    N[1].n->xs_att_cap = GZ_NODE_MAX_CHANNELS;
    /* what its signing engine saved before its first nonce: the proposal it signed, and the round */
    vj_new();
    vj_form(0x11, form);
    vj_started(0x11);
    j_batch2(1, VJ.r[0].type, VJ.r[0].bytes.data, VJ.r[0].bytes.len, VJ.r[1].type, VJ.r[1].bytes.data, VJ.r[1].bytes.len);
    CHECK(op_complete(w, 1) == 1);
    r = op_round(1);
    memcpy(r->def.funding_script, w->pr->funding_script, 34);
    memcpy(r->def.tree_digest, VT_TREE, 32);
    r->ack_tip = 1000;
    r->has_ack_depth = 1;
    r->ack_depth = (uint8_t)w->prm->depth[w->seat - 1];
    if (ZD_SOLO) {
        /* with no profile for it (here the gate cannot ask its library) a solo tree is not followed to Live: a folder that
         * says Live and not which tree is the damage of row k. Asked again, as ever, and followed once there is one. */
        const void *held = N[1].n->cfg.tree_crypto;
        mark = h_mark(&N[1]);
        N[1].n->cfg.tree_crypto = NULL;
        gz_fd_acked_arm(N[1].n);
        op_own_key(w, 1);
        for (uint32_t h = 1001; h < 1003; h++) w_tip(1, h);
        op_own_key(w, 1);
        CHECK(h_said(&N[1], mark, "fund-acked-no-profile") && !vt_last(&N[1], GZ_FUND_REC_STATUS, NULL));   /* kills vs-solo-unsaved-live */
        N[1].n->cfg.tree_crypto = held;
    }
    mark = h_mark(&N[1]);
    gz_fd_acked_arm(N[1].n);                            /* the node's own pass: an acked round nothing follows yet */
    op_own_key(w, 1);                                   /* the world's round is signed by keys of its own: the seat's, here */
    for (uint32_t h = ZD_SOLO ? 1003 : 1001; h < (ZD_SOLO ? 1005u : 1004u); h++) w_tip(1, h);
    op_own_key(w, 1);
    from = N[1].n_batches;
    CHECK(vt_state_is(&N[1], GZ_FUND_ST_ACKED) && !vt_last(&N[1], GZ_FUND_REC_PROFILE, NULL));   /* kills vs-solo-no-profile */
    vt_bury(1);
    /* the running node: Live, and the record says which tree this is */
    CHECK(vt_state_is(&N[1], GZ_FUND_ST_LIVE) && vt_profile_is(&N[1], 2, own));   /* kills vs-ack-not-noted, vs-ack-version-lost */
    CHECK(!vt_locked(1, VT_SCOPE, VT_TX));
    if (check_failures > fails) { printf("  vt_live: no Live folder\n"); for (size_t i = mark; i < N[1].n_log; i++) if (N[1].log[i].text[0]) printf("  | %s\n", N[1].log[i].text); return; }

    /* stopped after each of its saves since the ack, and started again: the same record, and nothing locked */
    for (size_t upto = from; upto <= N[1].n_batches; upto++) {
        sw_ledger();                                    /* another journal: its own numbers and acts */
        CHECK(op_replay(1, upto, &k) == GZ_OK);
        vt_bury(SCRATCH);
        CHECK(vt_state_is(&N[SCRATCH], GZ_FUND_ST_LIVE) && vt_profile_is(&N[SCRATCH], 2, own));   /* kills vs-load-not-judged */
        CHECK(!vt_locked(SCRATCH, VT_SCOPE, VT_TX) && !view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()));
        sw_ledger();
        ea_restart();
        CHECK(vt_profile_is(&N[SCRATCH], 2, own) && !vt_locked(SCRATCH, VT_SCOPE, VT_TX));
        CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
    }
    /* stopped before Live and its proposal gone: nothing says which tree, so no record makes one up */
    VE.form = VTF_NONE;
    CT_JOURNAL = vt_edit;
    sw_ledger();
    CHECK(op_replay(1, from, &k) == GZ_OK);
    vt_bury(SCRATCH);
    CHECK(vt_state_is(&N[SCRATCH], GZ_FUND_ST_LIVE) && !vt_last(&N[SCRATCH], GZ_FUND_REC_PROFILE, NULL));   /* kills vs-version-made-up */
    op_replay_end();

    /* the same with that proposal there and damaged: it goes Live locked down, and the person was told at the start */
    CT_JOURNAL = vt_cut;
    sw_ledger();
    CHECK(op_replay(1, from, &k) == GZ_OK);
    CT_JOURNAL = vt_edit;
    CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) && view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()));   /* kills vs-damaged-funding */
    vt_bury(SCRATCH);
    CHECK(vt_state_is(&N[SCRATCH], GZ_FUND_ST_LIVE) && !vt_last(&N[SCRATCH], GZ_FUND_REC_PROFILE, NULL));
    CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) && (!k || !k->active || gz_che_frozen(&k->e)));
    sw_ledger();
    ea_restart();
    CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) && gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    op_replay_end();

    /* row e: the folder of the software before this one. It loads, nothing is locked, its record stays as it is, and the log
     * says an older writer made it. */
    if (!ZD_SOLO) {
        CT_JOURNAL = vt_old;
        sw_ledger();
        CHECK(op_replay(1, N[1].n_batches, &k) == GZ_OK);
        CHECK(vt_profile_is(&N[SCRATCH], 2, 1) && !vt_locked(SCRATCH, VT_SCOPE, VT_TX));
        /* kills vs-findings-unsaid */
        CHECK(h_said(&N[SCRATCH], 0, "builder-version-old-writer") && h_said(&N[SCRATCH], 0, "kept=loaded"));
        CHECK(!view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()) && gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        op_replay_end();
        memset(&VT_THEN, 0, sizeof VT_THEN);
        VT_THEN.batches = calloc(H_MAX_BATCHES, sizeof *VT_THEN.batches);
        vt_old(&VT_THEN);
        vt_same_bytes(&N[1], &VT_THEN, 1);
        CT_JOURNAL = NULL;
    }

    if (ZD_SOLO) {                                      /* the folder kept for the programs that cannot read it */
        memset(&VT_THEN, 0, sizeof VT_THEN);
        VT_THEN.batches = calloc(H_MAX_BATCHES, sizeof *VT_THEN.batches);
        vt_solo(&VT_THEN);
        vt_same_bytes(&N[1], &VT_THEN, 0);
    }
    vt_solo_kept(w);
    /* the folder in every form of section 9's table, each started for good: as it is first, then whatever its records say
     * the exit at the end date is the same, byte for byte */
    n = N[1].n_batches;
    CT_JOURNAL = NULL;
    sw_ledger();
    CHECK(op_replay(1, n, &k) == GZ_OK);
    ends = vt_at_end(w);
    CHECK(ends != 0);
    op_replay_end();
    for (int f = 0; f < VTF_N; f++)
        for (uint8_t p = 0; p <= 3; p++)
            for (uint32_t v = 0; v <= (p ? 4u : 0u); v++) {
                const int want = vt_row(0, f, VTS_LIVE, p, v, 1);
                const wview_t *a;
                const h_t *h = &N[SCRATCH];
                const int newer = f == VTF_UNKNOWN || (f == VTF_SOLO && VT_MAX < 3);
                gz_bytes_t b;
                gz_status_t st;
                VE.form = f;
                VE.profile = p;
                VE.version = v;
                fails = check_failures;
                CT_JOURNAL = vt_edit;
                sw_ledger();
                st = op_replay(1, n, &k);
                CT_JOURNAL = NULL;
                CHECK(st == GZ_OK);                          /* the owner's rule: started, whatever they say */
                CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == (want == VTO_LOCKED));
                CHECK(vt_last(h, GZ_FUND_REC_PROFILE, NULL) == NULL || vt_profile_is(h, p, v));   /* the record as it was: none added */
                /* kills vs-not-frozen */
                CHECK((k && k->active && gz_che_frozen(&k->e)) == (k && want == VTO_LOCKED));
                /* the lines, by name and with what becomes of the factory */
                CHECK(h_said(h, 0, "builder-version-mismatch") == (want == VTO_LOCKED && f != VTF_NONE && !newer));
                CHECK(h_said(h, 0, "builder-version-newer") == newer);
                CHECK(h_said(h, 0, "builder-version-no-records") == (want == VTO_LOCKED && f == VTF_NONE));
                CHECK(h_said(h, 0, "kept=exit_only") == (want == VTO_LOCKED) && !h_said(h, 0, "needs_newer"));   /* kills vs-exit-said-unread */
                /* kills vs-old-writer-any-form */
                CHECK(h_said(h, 0, "builder-version-old-writer") == (f == VTF_RULE1 && p == 2 && v == 1));
                /* the person's notice, and no exit begun, nothing sent for it */
                a = view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id());
                CHECK((a != NULL) == (want == VTO_LOCKED));         /* kills vs-not-told */
                if (a) CHECK(!a->gone && vf8(a, GZ_VAT_CODE) == GZ_ATT_FACTORY_EXIT_ONLY && vf(a, GZ_VAT_FUNDING_TXID, &b) &&
                             b.len == 32 && !memcmp(b.data, VT_TX, 32) && vf(a, GZ_VAT_FACTORY_ID, &b) && b.len > 0);
                for (uint32_t t = 1010; t < 1013; t++) w_tip(SCRATCH, t);
                /* kills vs-left-by-itself */
                CHECK(!vt_last(h, GZ_XE_REC_STARTED, NULL) && h_count(h, 0, GZ_ACTION_BROADCAST) == 0 &&
                      h_count(h, 0, GZ_ACTION_BROADCAST_PACKAGE) == 0);
                CHECK(!h_said(h, 0, "gate_failed") && !h_said(h, 0, "gate failed"));
                CHECK(gz_node_error_status(h->n) == GZ_OK);
                /* found again at the next start from the same records */
                sw_ledger();
                ea_restart();
                CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == (want == VTO_LOCKED));
                /* and at its end date its saved transactions go out, as the undamaged folder's do */
                CHECK(vt_at_end(w) == ends);
                op_replay_end();
                if (check_failures > fails) printf("  vt_live: proposal form %d, profile %u, version %u\n", f, (unsigned)p, (unsigned)v);
            }
    /* and with that record in every shape no writer gives it (rev474b H-1b): started, the factory locked down, told, the
     * same at the next start, and its end date the same. */
    for (int s = VTB_ODD; s < VTB_N; s++) {
        const int bad = s > VTB_ODD;
        VE.form = form;
        VE.profile = 2;
        VE.version = own;
        VE.shape = s;
        fails = check_failures;
        CT_JOURNAL = vt_edit;
        sw_ledger();
        CHECK(op_replay(1, n, &k) == GZ_OK);
        CT_JOURNAL = NULL;
        VE.shape = VTB_FIT;
        CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == bad && h_said(&N[SCRATCH], 0, "builder-version-mismatch") == bad);
        CHECK(h_said(&N[SCRATCH], 0, "builder-version-stray") == (s >= VTB_NAMES && s != VTB_NO_FUNDING && s != VTB_FUNDING_SHORT));   /* kills vs-stray-its-lobby */
        CHECK((view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()) != NULL) == bad);
        CHECK(k && k->active && gz_che_frozen(&k->e) == bad && gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        sw_ledger();
        ea_restart();
        CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == bad && gz_node_error_status(N[SCRATCH].n) == GZ_OK);
        CHECK(vt_at_end(w) == ends);
        op_replay_end();
        if (check_failures > fails) printf("  vt_live: record shape %d\n", s);
    }
    /* a folder restored from a backup is compared as any other: one factory locked down and said, or none (its records are
     * the whole judgement). kills vs-restored-uncompared */
    for (int bad = 0; bad <= 1; bad++) {
        VE.form = form;
        VE.profile = 2;
        VE.version = bad ? 1 + (own == 2) * 3 : own;
        CT_JOURNAL = vt_edit;
        CT_RESTORED = 1;
        sw_ledger();
        CHECK(op_replay(1, n, &k) == GZ_OK);
        CT_RESTORED = 0;
        CT_JOURNAL = NULL;
        CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == bad && h_said(&N[SCRATCH], 0, "builder-version-mismatch") == bad);
        CHECK((view_of(SCRATCH, GZ_VIEW_ATTENTION, vt_att_id()) != NULL) == bad);
        CHECK(!bad || (k && gz_che_frozen(&k->e)));
        op_replay_end();
    }
    CT_JOURNAL = NULL;
    if (!ZD_SOLO) {
        vt_beside(w);
        vt_drops();
        vt_host();
    }
    vt_kept();
    /* an exit that was dropped is not planned again, at no tip: what it did before is not known. One that is only missing is
     * tried (and here says that this world's round, placed by hand, lacks what a plan takes) */
    for (int drop = 1; drop >= 0; drop--) {
        static uint8_t b[35] = {0, 32};
        const gz_record_t r = {GZ_XE_REC_PLAN, {b, 35}};
        memcpy(b + 2, VT_SCOPE, 32);
        N[1].n->vs.n_dropped = 0;
        if (drop) CHECK(gz_vs_drop_exit(N[1].n, &r));
        else gz_xs_forget(N[1].n, VT_SCOPE);
        CHECK(!gz_xs_find(N[1].n, VT_SCOPE));
        mark = h_mark(&N[1]);
        gz_xs_want_plan(N[1].n, VT_SCOPE);
        for (uint32_t t = 1020; t < 1023; t++) w_tip(1, t + (drop ? 0 : 10));
        CHECK(h_said(&N[1], mark, "exit-no-tree") == !drop && !gz_xs_find(N[1].n, VT_SCOPE));   /* kills vs-planned-again */
    }
    CT_XSOLO = NULL;
    free(CT_XMEM);
    CT_XMEM = NULL;
    free(N[1].cfg.exit_mem);
    N[1].cfg.exit_mem = N[1].n->cfg.exit_mem = N[1].n->xs_mem = NULL;
    N[1].n->xs_cap = N[1].n->xs_att_cap = 0;
    memset(N[1].n->xs_used, 0, sizeof N[1].n->xs_used);
}

/* ---- beside its live host ------------------------------------------------------------------------------------------------ */

/* A host and a member whose channel carried a payment; the member starts again, as it was, locked down (VT_LOCK_FORM 1)
 * or locked down with its gate failed (2).
 * As it was, nothing of it is frozen (what it pays then: vt_pays). Locked down, the host's offer gets no signature, no revocation and no new state
 * from it, its own payment and its invoice are refused, and the host's old state is punished all the same, at every
 * tip. */
static void vt_pair(const ct_world_t *w)
{
    const gz_chw_entry_t *e;
    chp_chan_t *k;
    size_t s0, all;
    uint32_t signs, state;
    const void *const crypto = N[1].n->cfg.tree_crypto;
    vt_forms(w);
    rd_open(w);
    N[0].n->cfg.test_pay_live = N[1].n->cfg.test_pay_live = 1;
    N[1].cfg.test_pay_live = N[SCRATCH].cfg.test_pay_live = 1;
    rd_live(0, w, 0x3d);
    rd_live(1, w, 0x3d);
    rd_pump();
    rd_let_host(0);
    rd_let(1);
    CHECK(rd_pay_at(0, 0x74) == 200);
    rd_pump();
    CHECK(rd_settled());
    if (VT_LOCK_FORM == 2) {                            /* one more on its way, in the member's commitment: it is owed that */
        CHECK(rd_pay_at(0, 0x76) == 200);
        while (ct_chan(1)->e.p.own_state.n_htlcs == 0 && ct_deliver()) { }
        CHECK(ct_chan(1)->e.p.own_state.n_htlcs == 1);
    }
    rd_down();
    sw_ledger();
    VT.on = VT_LOCK_FORM;
    VT.form = VTF_RULE1;
    VT.profile = 1;
    VT.version = 1;
    CT_JOURNAL = vt_taint;
    VT_PAY_LIVE = VT_LOCK_FORM != 2;
    N[1].cfg.test_pay_live = N[SCRATCH].cfg.test_pay_live = VT_PAY_LIVE;
    if (VT_LOCK_FORM == 2) N[1].n->cfg.tree_crypto = NULL;   /* the gate cannot tell which tree it is: failed, with a payment owed */
    if (!rd_kill(1, N[1].n_batches)) return;
    N[1].n->cfg.tree_crypto = crypto;
    VT_PAY_LIVE = 0;
    N[1].cfg.test_pay_live = N[SCRATCH].cfg.test_pay_live = 0;
    CT_JOURNAL = NULL;
    VT.on = 0;
    k = ct_chan(SCRATCH);
    CHECK(k && k->active && gz_che_frozen(&k->e) == (VT_LOCK_FORM != 0) && k->file->n_entries >= 2);
    if (!k || k->file->n_entries < 2) return;
    rd_guard(SCRATCH, w, 0x3d, GZ_FUND_G_LIVE);
    w_tip(SCRATCH, 1002);
    /* a gate that failed with a balance held is that, locked down or not: said, and the factory left (CN-18). Locked down
     * alone it is neither. kills vs-gate-failed-hidden, chp-cn18-start, chp-open-held-zero */
    CHECK(h_said(&N[SCRATCH], 0, "chan-gate-failed") == (VT_LOCK_FORM == 2) && k->vs_only == (VT_LOCK_FORM == 1));
    CHECK(h_said(&N[SCRATCH], 0, "kept=exit_only") == (VT_LOCK_FORM != 0));
    if (VT_LOCK_FORM == 2) {
        rd_end();
        return;
    }
    rd_up();
    rd_pump();
    k->lv_sync = 1;
    signs = CT_SG[1].signed_other;
    state = k->e.p.own_n;
    s0 = NSENT;
    (void)rd_pay_at(0, 0x75);
    rd_pump();
    if (VT_LOCK_FORM) {
        CHECK(CT_SG[1].signed_other == signs && k->e.p.own_n == state && !k->e.p.failed);
        CHECK(sent_count(SCRATCH, s0, 1034) == 0 && sent_count(SCRATCH, s0, 1036) == 0 && sent_count(SCRATCH, s0, 1038) == 0);
    }
    if (VT_LOCK_FORM) CHECK(rd_invoice(SCRATCH, "not_live") == 1);   /* no invoice over it */
    /* the host's state before its last one that this member holds penalties for */
    e = &k->file->e[1];
    all = e->count;
    rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_SPENT, k->chan_txid, k->chan_vout, e->txid, 1);
    CHECK(k->n_breach == 1 && all > 0);
    for (uint32_t t = 1003; t < 1006; t++) CHECK(rd_tip_sends(SCRATCH, t) == all);
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    rd_end();
}

#if SC_ON
/* The same where payments are really open: two members of one solo tree (chan_pay_on.h, no --test-pay-live), each with a
 * balance the real gate let it have. Member A starts again, as it was or with one tree_profile too many behind its journal
 * (VT_LOCK_FORM 1). As it was, it pays and is paid. Locked down, its gate would say yes as before, and all the same no
 * payment goes in or out, at the start or at a later tip, and its balance stays; its neighbour pays and is paid. */
static void vt_pays(const ct_world_t *w)
{
    uint8_t a[GZ_PAY_CMD_INVOICE_LEN], b[GZ_PAY_CMD_INVOICE_LEN], x[GZ_PAY_CMD_INVOICE_LEN];
    const int locked = VT_LOCK_FORM != 0;
    gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
    const chp_chan_t *k;
    uint32_t signs;
    uint64_t state;
    if (!po_ready(w)) return;
    CHECK(po_give(PO_A, 300, "before") && po_invoice(PO_A, 40, a) == 201 && po_invoice(PO_B, 20, b) == 201);
    vt_forms(w);
    k = po_ch(PO_A, PO_A);
    memcpy(VT_TX, k->fund_op.txid, 32);
    if (locked) {
        vj_new();
        vj_profile(VT_SCOPE, VT_TX, GZ_PROFILE_DESIGN2, 2);
        vt_add(&N[PO_A]);
    }
    if (!po_restart(PO_A, N[PO_A].n_batches)) { CHECK(0); return; }
    for (uint32_t t = 1001; t < 1004; t++) w_tip(PO_A, t);
    po_turns();
    k = po_ch(PO_A, PO_A);
    CHECK(vt_locked(PO_A, VT_SCOPE, VT_TX) == locked && h_said(&N[PO_A], 0, "kept=exit_only") == locked);
    CHECK(k->vs_only == locked && gz_che_frozen(&k->e) == locked && po_bal(PO_A) == 300);
    /* the gate itself says yes both times: only the lock shuts it. kills vs-not-frozen, vs-payments-over-a-lock */
    CHECK(gz_c_zb_credit(N[PO_A].n, VT_SCOPE, &k->fund_op, 300, 301, &p) == GZ_ZB_OK && p == GZ_PROFILE_SOLO);
    CHECK(k->pay_open == !locked && k->e.cfg.gate_passed == !locked);
    CHECK((k->e.cfg.host_stop_credit == gz_ct_stop(&k->ct, 1)) == !locked);
    signs = CT_SG[1].signed_other;
    state = k->e.p.own_n;
    /* kills chp-open-no-callback, chp-cn18-start */
    CHECK(po_invoice(PO_A, 5, x) == (locked ? 409 : 201));
    (void)po_hostpay(PO_A, a, "a-after");
    po_turns();
    if (locked) {
        CHECK(k->e.p.own_n == state && CT_SG[1].signed_other == signs && !k->e.p.failed);
        CHECK(k->e.p.own_state.member_balance == 300 && k->e.p.other_state.member_balance == 300);
        CHECK(po_send(PO_A, b, 20, "a-sends") == 409);
    } else {
        CHECK(k->e.p.own_n > state && CT_SG[1].signed_other > signs && po_bal(PO_A) == 340);
        CHECK(po_send(PO_A, b, 20, "a-sends") == 202);
    }
    po_turns();
    CHECK(k->e.p.own_state.member_balance == (locked ? 300 : 320));
    CHECK(po_bal(PO_B) == (locked ? 0 : 20));
    /* its neighbour's channel over the same tree is whole */
    CHECK(po_give(PO_B, 30, "neighbour"));
    /* and at the end date its saved payouts go out, the same bytes both times */
    {
        static uint64_t ends;
        uint64_t sent;
        VT_AT = PO_A;
        sent = vt_at_end(w);
        VT_AT = SCRATCH;
        CHECK(sent != 0 && (!locked || sent == ends));
        ends = sent;
    }
    no_errors(0);
}
#endif

/* ---- all of it ------------------------------------------------------------------------------------------------------------ */

static void vt_tables(const ct_world_t *w)
{
    static vs_t was[2];
    for (int n = 0; n <= 1; n++) was[n] = N[n].n->vs;
    vt_forms(w);
    vt_table();
    vt_hostile();
    vt_damaged();
    vt_newer();
    for (int n = 0; n <= 1; n++) N[n].n->vs = was[n];
}
static void vt_run(void (*body)(const ct_world_t *w), uint32_t seat, int solo)
{
    ZD_SOLO = solo;
    CT_BODY = body;
    zd_gate_at(seat);
    CT_BODY = NULL;
    ZD_SOLO = 0;
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);               /* the next world's member has a payout script of its own */
}

/* `test_node_lobby verstart` and `test_node_solo verstart` */
static void test_version_start(void)
{
    vt_run(vt_tables, 2, 0);
    ZD_REAL = 1;
    vt_run(vt_live, 2, 0);
    if (SC_ON) vt_run(vt_live, 2, 1);
    ZD_REAL = 0;
    for (VT_LOCK_FORM = 0; VT_LOCK_FORM <= 2; VT_LOCK_FORM++) vt_run(vt_pair, 2, 0);
#if SC_ON
    for (VT_LOCK_FORM = 0; VT_LOCK_FORM <= 1; VT_LOCK_FORM++) po_run(vt_pays);
#endif
    VT_LOCK_FORM = 0;
    if (!SC_ON) {
        vt_exits(ea_body, 2, VTF_RULE1, 1, 1);                          /* row g */
    } else {
        ZD_SOLO = 1;
        vt_exits(sw_body, 2, VTF_SOLO, 2, 2);                           /* row j */
        ZD_SOLO = 0;
    }
    memset(CT_K_SPK, 0, sizeof CT_K_SPK);
}
