/* The builder version at a start (spec/journal.md 9.4; docs/design-2026-12/SOLO-SWITCHES.md 9, row 22; THREAT-MODEL-2
 * HH-49; core/node/verstart.c). Included by test_node_lobby.c after solo_walk.h; run over both libraries, the one every
 * program links (versions to 2) and the solo test library (to 3):
 *
 *   vt_table    every row of section 9's table, from records as their writers make them: each proposal form, with each
 *               tree_profile, in each state of the funding, for a member and a host, written again here by hand;
 *   vt_hostile  damage between factories: a proposal of another factory, a later round on one funding, a close, a full
 *               table, rounds that are over;
 *   vt_live     a folder the node itself wrote, from its ack to Live, started again in every form, and after a stop at
 *               each of its saves; and the same folder as the software before this one wrote it (verstart_old.h);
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

static void vj_proposal(uint8_t round, const uint8_t *msg, size_t len)
{
    uint8_t id[32];
    memset(id, round, 32);
    vj_open(GZ_SIGN_REC_ROUND_PROPOSAL);
    gz_rmsg_put(&VW_R, 2, id, 32);
    gz_rmsg_put(&VW_R, 4, msg, len);
    vj_shut();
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
static void vj_round_ended(uint8_t round, uint8_t outcome)
{
    uint8_t id[32];
    memset(id, round, 32);
    vj_open(GZ_SIGN_REC_ROUND_ENDED);
    gz_rmsg_put(&VW_R, 2, id, 32);
    vj_u8(4, outcome);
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
static void vj_profile(const uint8_t scope[32], const uint8_t txid[32], uint8_t profile, uint32_t version)
{
    static const uint8_t pin[20] = {0x50, 0xf7, 0xfa, 0x13, 0x8b, 0x43, 0x7a, 0xf9, 0xb7, 0xa1,
                                    0x0a, 0xca, 0xe8, 0xcd, 0x65, 0x98, 0x63, 0x56, 0x81, 0x0f};
    vj_open(GZ_FUND_REC_PROFILE);
    gz_rmsg_put(&VW_R, 2, scope, 32);
    vj_op(4, txid);
    vj_u8(6, profile);
    gz_rmsg_put(&VW_R, 8, pin, 20);
    vj_u32(10, version);
    vj_u32(12, 1005);
    vj_shut();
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

/* What node n makes of that journal before it loads a record of it: its status, and the finding's name and version when
 * the start is refused. gz_vs_locked then says which factories it locks. */
static gz_status_t vj_scan(int n, const char **name, uint32_t *version)
{
    gz_storage_reader_t rd;
    gz_status_t st;
    const size_t log = N[n].n_log, batches = N[n].n_batches;
    uint8_t scope[32];
    memset(&rd, 0, sizeof rd);
    rd.next = vj_next;
    rd.rewind = vj_rewind;
    memset(scope, 0xee, 32);
    *version = 0;
    st = gz_node_version_scan(N[n].n, &rd);
    *name = gz_node_version_factory(N[n].n, scope, version);
    CHECK((*name != NULL) == (st == GZ_ERR_VERSION));
    CHECK(!*name || !memcmp(scope, VT_SCOPE, 32));
    CHECK(N[n].n_log == log && N[n].n_batches == batches && VJ.at == 0);   /* kills vs-reader-left; nothing said, saved or sent; to be read again whole */
    return st;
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
enum { VTO_LOADS = 0, VTO_LOCKED, VTO_NEWER };
static const uint8_t VTS_STATE[VTS_N] = {GZ_FUND_ST_ACKED, GZ_FUND_ST_ABANDONED, GZ_FUND_ST_LIVE, GZ_FUND_ST_LIVE_LATE, GZ_FUND_ST_DEAD,
                                         GZ_FUND_ST_FAILED, GZ_FUND_ST_DROPPED, GZ_FUND_ST_NOT_LIVE, GZ_FUND_ST_LIVE};

/* Section 9's table, read again from the document: rows a to o. */
static int vt_row(int host, int form, int state, int profile, uint32_t version, int plan)
{
    const int newer = form == VTF_UNKNOWN || (form == VTF_SOLO && VT_MAX < 3);
    if (state >= VTS_DEAD) return VTO_LOADS;                            /* n: over, never compared */
    if (newer || (profile && version > VT_MAX)) return VTO_NEWER;       /* h, m */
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
    static const uint32_t vers[5] = {1, 2, 3, 4, UINT32_MAX};
    uint32_t cells = 0, got[3] = {0, 0, 0};
    for (int host = 0; host <= 1; host++)
        for (int form = 0; form < VTF_N; form++)
            for (int state = 0; state < VTS_N; state++)
                for (int profile = 0; profile <= (host ? 0 : 2); profile++)
                    for (int v = 0; v < (profile ? 5 : 1); v++)
                        for (int plan = 0; plan <= 1 - host; plan++)
                            for (int late = 0; late <= 1; late++) {     /* the proposal after the rest: no order is relied on */
                                const int want = vt_row(host, form, state, profile, vers[v], plan);
                                const char *name;
                                uint32_t version;
                                gz_status_t st;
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
                                st = vj_scan(1 - host, &name, &version);
                                is = st == GZ_ERR_VERSION ? VTO_NEWER : st != GZ_OK ? -1 :
                                     vt_locked(1 - host, VT_SCOPE, VT_TX) ? VTO_LOCKED : VTO_LOADS;
                                /* kills vs-choice-never, vs-choice-mismatch, vs-choice-no-records, vs-locks-mismatch,
                                 * vs-locks-no-records, vs-locks-old-writer, vs-newer-dead-stays, vs-dead-compared,
                                 * vs-newer-exited-stays, vs-ended-compared, vs-newer-records-read, vs-unknown-records-passed,
                                 * vs-newer-saved-read, vs-judged-before-due, vs-no-plan-locked, vs-no-records-passed,
                                 * vs-without-locked, vs-profile-unread, vs-old-writer-locked, vs-not-compared, vs-one-walk,
                                 * vs-pass-not-judged; to version 3 vs-solo-number-taken and vs-solo-without-loads */
                                CHECK(is == want);
                                if (is != want) printf("  table: host %d form %d state %d profile %d version %u plan %d late %d: %d, not %d\n",
                                                       host, form, state, profile, (unsigned)vers[v], plan, late, is, want);
                                if (is == VTO_NEWER) CHECK(!strcmp(name, "builder-version-newer") && (version > VT_MAX || (form == VTF_UNKNOWN && version == 0)));   /* 0: no number known */
                                cells++;
                                if (want >= 0) got[want]++;
                            }
    printf("  the table to version %u: %u cells, %u load, %u kept to their exit, %u refused\n", (unsigned)VT_MAX,
           (unsigned)cells, (unsigned)got[0], (unsigned)got[1], (unsigned)got[2]);
    CHECK(got[0] && got[1] && got[2]);
}

/* ---- damage between factories ---------------------------------------------------------------------------------------- */

static void vt_hostile(void)
{
    const char *name;
    uint32_t v;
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
        CHECK(vj_scan(1, &name, &v) == GZ_OK);
        /* its proposal is missing, and a plan is there: row o. kills vs-by-lobby-only, vs-by-funding-only, vs-locks-the-lobby */
        CHECK(!vt_locked(1, VT_SCOPE, VT_TX) && vt_locked(1, s2, t2));
        CHECK(!vt_locked(1, other, tx2));                               /* kills vs-locks-the-funding */
    }
    /* the exit of another lobby ends nothing here; this one's ends it */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_profile(VT_SCOPE, VT_TX, 1, 1);
    vj_exit(GZ_XE_REC_ENDED, other, VT_TX);
    CHECK(vj_scan(1, &name, &v) == GZ_OK && vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-ended-any-lobby */
    vj_exit(GZ_XE_REC_ENDED, VT_SCOPE, VT_TX);
    CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));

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
        CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));
        /* kills vs-acked-round-replaced, vs-acked-any-tree */
        vj_form(0x21, form[(acked + 1) % 3]);                           /* never acked, and too late to be this factory's */
        CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));
    }
    /* an exposure of a round this journal holds no proposal of says nothing of the one that stands here: kills vs-acked-any-round */
    vj_new();
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    vj_form(0x11, VTF_INTERIM);
    vj_exposure(0x31, VT_TREE);
    vj_form(0x12, VTF_RULE1);
    vj_exposure(0x12, VT_TREE);
    CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));
    /* no exposure: the newest proposal on the funding, and never one of another funding or lobby */
    vj_new();
    vj_form(0x11, VTF_INTERIM);
    vj_form(0x12, VTF_RULE1);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));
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
            CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));
            vj_exit(GZ_XE_REC_PLAN, VT_SCOPE, VT_TX);
            CHECK(vj_scan(1, &name, &v) == GZ_OK && vt_locked(1, VT_SCOPE, VT_TX));
        }
    }
    /* a close shares the funding and builds no tree: not taken for one, before or after the factory's own */
    vj_new();
    vj_form(0x11, VTF_RULE1);
    vj_proposal(0x12, VT_CLOSE, VT_CLOSE_L);
    vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
    vj_profile(VT_SCOPE, VT_TX, 2, 2);
    CHECK(vj_scan(1, &name, &v) == GZ_OK && !vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-close-taken */

    /* a round newer than this software refuses the start while anything can come of it: not once it ended for good or its
     * funding did; given up (it may still complete) or Live, it does. Member and host. */
    for (int n = 0; n <= 1; n++) {
        static const struct { uint8_t end; int stays; } e[] = {
            {GZ_SIGN_END_ABANDONED, 1}, {GZ_SIGN_END_LIVE, 1}, {GZ_SIGN_END_ABORTED, 0}, {GZ_SIGN_END_FAILED, 0}, {GZ_SIGN_END_DEAD, 0}};
        for (size_t i = 0; i < sizeof e / sizeof e[0]; i++) {
            vj_new();
            vj_form(0x11, VTF_UNKNOWN);
            vj_round_ended(0x12, e[i].end);                             /* another round's end is not its own: kills vs-newer-drop-any-round */
            CHECK(vj_scan(n, &name, &v) == GZ_ERR_VERSION);
            vj_round_ended(0x11, e[i].end);
            /* kills vs-newer-given-up-over, vs-newer-live-over, vs-newer-aborted-stays */
            CHECK(vj_scan(n, &name, &v) == (e[i].stays ? GZ_ERR_VERSION : GZ_OK));
        }
        vj_new();
        vj_form(0x11, VTF_UNKNOWN);
        vj_status(VT_SCOPE, tx2, GZ_FUND_ST_DEAD, 0);                   /* nor another funding's: kills vs-newer-drop-any-funding, vs-newer-drop-any-lobby */
        vj_status(other, VT_TX, GZ_FUND_ST_DEAD, 0);
        vj_exit(GZ_XE_REC_ENDED, other, VT_TX);
        CHECK(vj_scan(n, &name, &v) == GZ_ERR_VERSION);
        for (int k = 0; k < GZ_VS_NEWER + 2; k++) {                     /* more than are told apart: refused, though all but one ended */
            vj_form((uint8_t)(0x30 + k), VTF_UNKNOWN);
        }
        for (int k = 0; k < GZ_VS_NEWER + 2; k++) vj_round_ended((uint8_t)(0x30 + k), GZ_SIGN_END_ABORTED);
        vj_round_ended(0x11, GZ_SIGN_END_ABORTED);
        {
            gz_storage_reader_t rd;
            memset(&rd, 0, sizeof rd);
            rd.next = vj_next;
            rd.rewind = vj_rewind;
            CHECK(gz_node_version_scan(N[n].n, &rd) == GZ_ERR_VERSION);   /* kills vs-newer-full-dropped */
        }
    }

    /* More entries than the table holds: one that never went Live is let go for a later one, a live one never; what was
     * not compared is counted, and said at the start. */
    for (int live = 0; live <= 1; live++) {
        vj_new();
        vj_form(0x11, VTF_RULE1);
        vj_status(VT_SCOPE, VT_TX, GZ_FUND_ST_LIVE, 1);
        vj_profile(VT_SCOPE, VT_TX, 1, 1);
        for (int k = 0; k < GZ_VS_MAX + 6; k++) {
            memset(tree2, 0x80 + k, 32);
            vj_status(other, tree2, live ? GZ_FUND_ST_LIVE : GZ_FUND_ST_ACKED, 0);
        }
        CHECK(vj_scan(1, &name, &v) == GZ_OK && vt_locked(1, VT_SCOPE, VT_TX));   /* kills vs-live-let-go */
        CHECK(N[1].n->vs.lost == (live ? 7u : 0u));                     /* kills vs-none-let-go, vs-lost-uncounted */
    }

    /* an INTERIM factory's record keeps the bytes it always had, whatever is known of its tree: kills vs-interim-unsaved */
    {
        gz_outpoint_t o;
        memset(&o, 0, sizeof o);
        memcpy(o.txid, tx2, 32);
        CHECK(gz_vs_version(N[1].n, other, &o, GZ_PROFILE_INTERIM) == GZ_FUND_BUILDER_VERSION);
        CHECK(gz_vs_version(N[1].n, other, &o, GZ_PROFILE_DESIGN2) == 0);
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
static void vt_trace(const void *hv, const gz_action_t *a)
{
    const h_t *h = hv;
    gz_bytes_t b = {NULL, 0};
    if (h != &N[SCRATCH]) return;
    if (a->kind == GZ_ACTION_BROADCAST) b = a->u.broadcast.tx;
    if (a->kind == GZ_ACTION_BROADCAST_PACKAGE) b = a->u.broadcast_package.txs;
    if (a->kind == GZ_ACTION_NOTIFY && a->u.notify.code == GZ_NOTIFY_LOG) {
        char t[160];
        h_text(a->u.notify.bytes, 0, t, sizeof t);
        VT_SAID += strstr(t, "builder-version-mismatch") != NULL;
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
static const char *vt_att_id(void)
{
    static char id[24];
    memcpy(id, "att_xo_", 7);
    for (int i = 0; i < 8; i++) snprintf(id + 7 + 2 * i, 3, "%02x", VT_TX[i]);
    return id;
}

/* The journal edited as VE says: the factory's proposal as form `form`, its tree_profile (profile 0: none). */
static struct { int form; uint8_t profile; uint32_t version; } VE;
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
static uint8_t VT_OLD[sizeof VT_OLD_HEX / 2];
static void vt_old(h_t *h)
{
    size_t at = 0, n = 0;
    for (size_t i = 0; VT_OLD_HEX[i]; i += 2) {
        unsigned b;
        CHECK(sscanf(VT_OLD_HEX + i, "%2x", &b) == 1);
        VT_OLD[n++] = (uint8_t)b;
    }
    for (size_t b = 0; b < h->n_batches; b++) {
        for (size_t i = 0; i < h->batches[b].n; i++) free((void *)(uintptr_t)h->batches[b].recs[i].bytes.data);
        free(h->batches[b].recs);
    }
    h->n_batches = 0;
    while (at + 12 <= n) {
        const uint32_t inc = gz_get_u32(VT_OLD + at), seq = gz_get_u32(VT_OLD + at + 4), recs = gz_get_u32(VT_OLD + at + 8);
        h_batch_t *d = &h->batches[h->n_batches++];
        at += 12;
        memset(d, 0, sizeof *d);
        d->id.incarnation = inc;
        d->id.sequence = seq;
        d->injected = 1;
        d->recs = calloc(recs ? recs : 1, sizeof *d->recs);
        for (; d->n < recs && at + 8 <= n; d->n++) {
            const size_t len = gz_get_u32(VT_OLD + at + 4);
            if (len > n - at - 8) break;
            d->recs[d->n].type = gz_get_u32(VT_OLD + at);
            d->recs[d->n].bytes.data = malloc(len + 1);
            d->recs[d->n].bytes.len = len;
            memcpy((void *)(uintptr_t)d->recs[d->n].bytes.data, VT_OLD + at + 8, len);
            at += 8 + len;
        }
        CHECK(d->n == recs);
    }
    CHECK(at == n && h->n_batches > 10);
}
/* Every record this version writes on the way to Live is what that one wrote, byte for byte, but for the number in
 * tree_profile: 2 now, 1 then. */
static h_t VT_THEN;
static void vt_old_bytes(const h_t *now, const h_t *then)
{
    size_t differ = 0;
    CHECK(now->n_batches == then->n_batches);
    for (size_t b = 0; b < now->n_batches && b < then->n_batches; b++) {
        CHECK(now->batches[b].n == then->batches[b].n);
        for (size_t i = 0; i < now->batches[b].n && i < then->batches[b].n; i++) {
            const gz_record_t *x = &now->batches[b].recs[i], *y = &then->batches[b].recs[i];
            CHECK(x->type == y->type && x->bytes.len == y->bytes.len);
            if (x->type != y->type || x->bytes.len != y->bytes.len) return;
            for (size_t k = 0; k < x->bytes.len; k++)
                if (x->bytes.data[k] != y->bytes.data[k]) {
                    CHECK(x->type == GZ_FUND_REC_PROFILE && x->bytes.data[k] == 2 && y->bytes.data[k] == 1);
                    differ++;
                }
        }
    }
    CHECK(differ == 1);
}

static void vt_live(const ct_world_t *w)
{
    const uint8_t form = ZD_SOLO ? VTF_SOLO : VTF_RULE1;
    const uint32_t own = ZD_SOLO ? 3 : 2;
    gz_sign_round_t *r;
    chp_chan_t *k;
    size_t mark, from, n;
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
        vt_old_bytes(&N[1], &VT_THEN);
        CT_JOURNAL = NULL;
    }

    /* the folder in every form of section 9's table, each started for good */
    n = N[1].n_batches;
    for (int f = 0; f < VTF_N; f++)
        for (uint8_t p = 0; p <= 2; p++)
            for (uint32_t v = 1; v <= (p ? 4u : 1u); v++) {
                const int want = vt_row(0, f, VTS_LIVE, p, v, 1);
                const wview_t *a;
                const h_t *h = &N[SCRATCH];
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
                if (want == VTO_NEWER) {
                    /* refused, and nothing came of the start: no record, no message, no transaction, no word to the person */
                    CHECK(st == GZ_ERR_VERSION && h->n_batches == n && h->n_log == 0);
                    CHECK(!strcmp(gz_node_version_factory(h->n, NULL, NULL), "builder-version-newer"));
                    op_replay_end();
                } else {
                    CHECK(st == GZ_OK && gz_node_version_factory(h->n, NULL, NULL) == NULL);
                    CHECK(vt_locked(SCRATCH, VT_SCOPE, VT_TX) == (want == VTO_LOCKED));
                    CHECK(vt_last(h, GZ_FUND_REC_PROFILE, NULL) == NULL || vt_profile_is(h, p, v));   /* the record as it was: none added */
                    /* kills vs-not-frozen */
                    CHECK((k && k->active && gz_che_frozen(&k->e)) == (k && want == VTO_LOCKED));
                    /* the lines, by name and with what becomes of the factory */
                    CHECK(h_said(h, 0, "builder-version-mismatch") == (want == VTO_LOCKED && f != VTF_NONE));
                    CHECK(h_said(h, 0, "builder-version-no-records") == (want == VTO_LOCKED && f == VTF_NONE));
                    CHECK(h_said(h, 0, "kept=exit_only") == (want == VTO_LOCKED));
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
                    op_replay_end();
                }
                if (check_failures > fails) printf("  vt_live: proposal form %d, profile %u, version %u\n", f, (unsigned)p, (unsigned)v);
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
 * As it was, the next payment settles. Locked down, the host's offer gets no signature, no revocation and no new state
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
    if (!VT_LOCK_FORM) {
        /* kills chp-open-no-callback */
        CHECK(CT_SG[1].signed_other > signs && k->e.p.own_n > state && k->e.p.own_state.n_htlcs == 0);
    } else {
        CHECK(CT_SG[1].signed_other == signs && k->e.p.own_n == state && !k->e.p.failed);
        CHECK(sent_count(SCRATCH, s0, 1034) == 0 && sent_count(SCRATCH, s0, 1036) == 0 && sent_count(SCRATCH, s0, 1038) == 0);
    }
    CHECK(rd_invoice(SCRATCH, "not_live") == VT_LOCK_FORM);          /* no invoice over it; as it was, another reason or none */
    /* the host's state before its last one that this member holds penalties for */
    e = &k->file->e[1];
    all = e->count;
    rd_spend(SCRATCH, GZ_CHAIN_OUTPOINT_SPENT, k->chan_txid, k->chan_vout, e->txid, 1);
    CHECK(k->n_breach == 1 && all > 0);
    for (uint32_t t = 1003; t < 1006; t++) CHECK(rd_tip_sends(SCRATCH, t) == all);
    CHECK(gz_node_error_status(N[SCRATCH].n) == GZ_OK);
    rd_end();
}

/* ---- all of it ------------------------------------------------------------------------------------------------------------ */

static void vt_tables(const ct_world_t *w)
{
    static vs_t was[2];
    for (int n = 0; n <= 1; n++) was[n] = N[n].n->vs;
    vt_forms(w);
    vt_table();
    vt_hostile();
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
