/* Discovery, piece 1: what a reader holds and which listings it shows
 * (spec/discovery.md 5.2 L6 and L7, 5.3 W2 and W3, 9.2 A2 to A6). See
 * gazpacho/listing.h. Built from 07-discovery.md 13's design C row. */
#include "gazpacho/listing.h"
#include <string.h>

static int same_lobby(const uint8_t hk_a[33], const uint8_t id_a[32], const uint8_t hk_b[33], const uint8_t id_b[32])
{
    return memcmp(hk_a, hk_b, 33) == 0 && memcmp(id_a, id_b, 32) == 0;
}

gz_disc_err_t gz_disc_reader_init(gz_disc_reader_t *r, const gz_disc_ctx_t *ctx)
{
    if (!r || !ctx || !ctx->crypto) return GZ_DISC_E_ARGUMENT;
    memset(r, 0, sizeof *r);
    /* Section 2: the numbers are unregistered candidates, signet only. */
    if (memcmp(ctx->chain, gz_terms_signet(), 32) != 0) return GZ_DISC_E_CHAIN;
    r->ctx = *ctx;
    return GZ_DISC_OK;
}

static void drop_listing(gz_disc_reader_t *r, size_t i)
{
    r->n_listings--;
    if (i != r->n_listings) r->listings[i] = r->listings[r->n_listings];
    memset(&r->listings[r->n_listings], 0, sizeof r->listings[0]);
}

static void drop_tomb(gz_disc_reader_t *r, size_t i)
{
    r->n_tombs--;
    if (i != r->n_tombs) r->tombs[i] = r->tombs[r->n_tombs];
    memset(&r->tombs[r->n_tombs], 0, sizeof r->tombs[0]);
}

/* W2: forget a withdrawal once the tip reaches withdrawn_height + 1,014. */
static void forget_tombs(gz_disc_reader_t *r, uint32_t tip)
{
    size_t i = 0;
    while (i < r->n_tombs) {
        if ((uint64_t)tip >= (uint64_t)r->tombs[i].withdrawn_height + GZ_DISC_WD_KEEP) drop_tomb(r, i);
        else i++;
    }
}

/* 5.1: live while the tip is below expiry and the clock before the deadline. */
static int live(const gz_disc_entry_t *e, uint32_t tip, uint64_t now)
{
    return tip < e->expiry_height && now < e->deadline;
}

static void drop_dead(gz_disc_reader_t *r, uint32_t tip, uint64_t now)
{
    size_t i = 0;
    while (i < r->n_listings) {
        if (!live(&r->listings[i], tip, now)) drop_listing(r, i);
        else i++;
    }
}

static int withdrawn(const gz_disc_reader_t *r, const uint8_t hk[33], const uint8_t id[32])
{
    size_t i;
    for (i = 0; i < r->n_tombs; i++)
        if (same_lobby(r->tombs[i].host_key, r->tombs[i].listing_id, hk, id)) return 1;
    return 0;
}

/* As withdrawn(), and the withdrawal that matched is marked as one that has
 * hidden a listing (kept before others when the table is full; review of
 * #389, L-1). */
static int withdrawn_hides(gz_disc_reader_t *r, const uint8_t hk[33], const uint8_t id[32])
{
    size_t i;
    for (i = 0; i < r->n_tombs; i++)
        if (same_lobby(r->tombs[i].host_key, r->tombs[i].listing_id, hk, id)) {
            r->tombs[i].hid = 1;
            return 1;
        }
    return 0;
}

static int before(const gz_disc_entry_t *a, const gz_disc_entry_t *b);
static int nostr_coin(const gz_disc_entry_t *e);
static int same_host(const gz_disc_entry_t *a, const gz_disc_entry_t *b);
static int same_coin(const gz_disc_entry_t *a, const gz_disc_entry_t *b);
static uint32_t coin_cap(const gz_disc_reader_t *r, const gz_disc_entry_t *e);

/* The caps at insert (review of #389, M-1). Within the group of `e` (its
 * host; or, for a Nostr-only coin listing, its coin), only the `lim` latest
 * starts (A5) of the live held entries and `e` are kept. Returns 0 if `e`
 * is among them, marking in `drop` the held ones that are not; 1 if `e` is
 * not (nothing marked). So no host holds more than 4 places (A4) and no coin
 * more than its allowance on Nostr alone (A3), whatever arrives first. */
static int cap_at_insert(const gz_disc_reader_t *r, const gz_disc_entry_t *e, uint32_t tip, uint64_t now,
                         int (*same)(const gz_disc_entry_t *, const gz_disc_entry_t *), int coin_group,
                         uint32_t lim, uint8_t *drop)
{
    uint8_t mark[GZ_DISC_READER_ALL];
    uint32_t rank = 0;
    size_t i, j;
    memset(mark, 0, sizeof mark);
    for (i = 0; i < r->n_listings; i++) {
        const gz_disc_entry_t *h = &r->listings[i];
        if (!live(h, tip, now) || !same(h, e) || (coin_group && !nostr_coin(h))) continue;
        if (before(h, e)) rank++;
    }
    if (rank >= lim) return 1;
    for (i = 0; i < r->n_listings; i++) {
        const gz_disc_entry_t *h = &r->listings[i];
        uint32_t hr = before(e, h) ? 1 : 0;   /* e is kept, and before h */
        if (!live(h, tip, now) || !same(h, e) || (coin_group && !nostr_coin(h))) continue;
        for (j = 0; j < r->n_listings; j++) {
            const gz_disc_entry_t *g = &r->listings[j];
            if (j != i && live(g, tip, now) && same(g, e) && (!coin_group || nostr_coin(g)) && before(g, h)) hr++;
        }
        if (hr >= lim) mark[i] = 1;
    }
    for (i = 0; i < r->n_listings; i++)
        if (mark[i]) drop[i] = 1;
    return 0;
}

/* M-2 (review of #396): coin-backed and coinless entries have their own
 * places, GZ_DISC_READER_LISTINGS and GZ_DISC_READER_COINLESS, so a
 * listing without a coin never takes a coin-backed entry's place. */
static size_t count_kind(const gz_disc_reader_t *r, int coin)
{
    size_t i, n = 0;
    for (i = 0; i < r->n_listings; i++)
        if (r->listings[i].coin == coin) n++;
    return n;
}

/* Entries of e's host of the same kind (coin-backed or not). */
static size_t host_kind(const gz_disc_reader_t *r, const gz_disc_entry_t *e)
{
    size_t i, n = 0;
    for (i = 0; i < r->n_listings; i++)
        if (r->listings[i].coin == e->coin && same_host(&r->listings[i], e)) n++;
    return n;
}

/* A full coin-backed table and a coin-backed listing from a direct query:
 * the place of a coin-backed entry not seen directly, from the host holding
 * the most places, its last by A5. GZ_DISC_READER_ALL if there is none. */
static size_t direct_victim(const gz_disc_reader_t *r)
{
    size_t i, j, v = GZ_DISC_READER_ALL, vc = 0;
    for (i = 0; i < r->n_listings; i++) {
        size_t hc = 0;
        if ((r->listings[i].carriers & GZ_DISC_DIRECT) || !r->listings[i].coin) continue;
        for (j = 0; j < r->n_listings; j++)
            if (same_host(&r->listings[i], &r->listings[j])) hc++;
        if (v == GZ_DISC_READER_ALL || hc > vc || (hc == vc && before(&r->listings[v], &r->listings[i]))) {
            v = i;
            vc = hc;
        }
    }
    return v;
}

/* M-2: the coinless places are full and `e` (coinless) arrives. A listing
 * from a host the user chose (GZ_DISC_CHOSEN: added by hand) may take the
 * place of a coinless entry from a host not chosen; any coinless newcomer
 * may take the place of one from a host holding at least two more coinless
 * places than its own host does. Among those: an entry not chosen first,
 * then the host holding the most, its last by A5. GZ_DISC_READER_ALL: none. */
static size_t coinless_victim(const gz_disc_reader_t *r, const gz_disc_entry_t *e)
{
    size_t i, v = GZ_DISC_READER_ALL, vc = 0, mine = host_kind(r, e);
    int mine_chosen = (e->carriers & GZ_DISC_CHOSEN) != 0, vch = 0;
    for (i = 0; i < r->n_listings; i++) {
        const gz_disc_entry_t *h = &r->listings[i];
        size_t hc;
        int ch;
        if (h->coin) continue;
        hc = host_kind(r, h);
        ch = (h->carriers & GZ_DISC_CHOSEN) != 0;
        if (!((mine_chosen && !ch) || hc >= mine + 2)) continue;
        if (v == GZ_DISC_READER_ALL || ch < vch || (ch == vch && (hc > vc || (hc == vc && before(&r->listings[v], h))))) {
            v = i;
            vc = hc;
            vch = ch;
        }
    }
    return v;
}

/* A new lobby, past L6 and the caps: into its own kind's places (M-2). */
static gz_disc_err_t insert(gz_disc_reader_t *r, const gz_disc_entry_t *e, gz_disc_carrier_t carrier, uint32_t tip,
                            uint64_t now)
{
    size_t cap = e->coin ? GZ_DISC_READER_LISTINGS : GZ_DISC_READER_COINLESS, v;
    if (count_kind(r, e->coin) >= cap) drop_dead(r, tip, now);
    if (count_kind(r, e->coin) >= cap) {
        if (!e->coin) v = coinless_victim(r, e);
        else v = (carrier & GZ_DISC_DIRECT) ? direct_victim(r) : GZ_DISC_READER_ALL;
        if (v == GZ_DISC_READER_ALL) return GZ_DISC_E_FULL;
        drop_listing(r, v);
    }
    r->listings[r->n_listings++] = *e;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_reader_add_listing(gz_disc_reader_t *r, const uint8_t *b, size_t n, gz_disc_carrier_t carrier,
                                         uint32_t tip, uint64_t now)
{
    gz_disc_checked_t c;
    gz_disc_entry_t e;
    gz_disc_err_t err;
    size_t i;
    if (!r || !b) return GZ_DISC_E_ARGUMENT;
    if (carrier != GZ_DISC_DIRECT && carrier != (GZ_DISC_DIRECT | GZ_DISC_CHOSEN) && carrier != GZ_DISC_NOSTR &&
        carrier != GZ_DISC_STORE)
        return GZ_DISC_E_ARGUMENT;
    if ((err = gz_disc_listing_check(b, n, &r->ctx, (gz_disc_carrier_t)(carrier & ~GZ_DISC_CHOSEN), tip, now, &c)) !=
        GZ_DISC_OK)
        return err;
    forget_tombs(r, tip);
    /* W3, whichever came first. */
    if (withdrawn_hides(r, c.l.host_key, c.l.listing_id)) return GZ_DISC_E_WITHDRAWN;
    memset(&e, 0, sizeof e);
    memcpy(e.host_key, c.l.host_key, 33);
    memcpy(e.listing_id, c.l.listing_id, 32);
    memcpy(e.listing_digest, c.l.listing_digest, 32);
    e.start_height = c.l.start_height;
    e.expiry_height = c.l.expiry_height;
    e.deadline = c.deadline;
    e.profile = c.profile;
    e.channel_sat = c.channel_sat;
    e.carriers = (uint8_t)carrier;
    if (c.l.anchor.kind == GZ_DISC_ANCHOR_COIN) {
        e.coin = 1;
        memcpy(e.outpoint, c.l.anchor.outpoint, 36);
        e.valid_until = c.l.anchor.valid_until;
        e.value = c.anchor_value;
        e.checked_height = tip;
    }
    /* L6: one version per lobby. */
    for (i = 0; i < r->n_listings; i++) {
        gz_disc_entry_t *h = &r->listings[i];
        if (!same_lobby(h->host_key, h->listing_id, e.host_key, e.listing_id)) continue;
        if (memcmp(h->listing_digest, e.listing_digest, 32) == 0) {
            /* The same bytes again, perhaps by another carrier: its anchor was
             * just checked again. */
            h->carriers |= e.carriers;
            if (e.coin) {
                h->value = e.value;
                h->checked_height = tip;
            }
            return GZ_DISC_OK;
        }
        /* L6 compares two valid listings: a held version that is no longer
         * live is as good as absent (review of #389, L-2). */
        if (live(h, tip, now) &&
            (h->expiry_height < e.expiry_height ||
             (h->expiry_height == e.expiry_height && memcmp(h->listing_digest, e.listing_digest, 32) < 0)))
            return GZ_DISC_E_SUPERSEDED;
        if (h->coin == e.coin) {
            *h = e;
            return GZ_DISC_OK;
        }
        /* M-2: the new version is of the other kind; it takes a place of its own kind below. */
        drop_listing(r, i);
        break;
    }
    /* A4 and A3 at insert, then the places they free. */
    {
        uint8_t drop[GZ_DISC_READER_ALL];
        memset(drop, 0, sizeof drop);
        if (cap_at_insert(r, &e, tip, now, same_host, 0, GZ_DISC_HOST_CAP, drop)) return GZ_DISC_E_OVER_CAP;
        if (nostr_coin(&e) && cap_at_insert(r, &e, tip, now, same_coin, 1, coin_cap(r, &e), drop))
            return GZ_DISC_E_OVER_CAP;
        for (i = r->n_listings; i-- > 0;)
            if (drop[i]) drop_listing(r, i);
    }
    return insert(r, &e, carrier, tip, now);
}

static int host_has_listing(const gz_disc_reader_t *r, const uint8_t hk[33])
{
    size_t i;
    for (i = 0; i < r->n_listings; i++)
        if (memcmp(r->listings[i].host_key, hk, 33) == 0) return 1;
    return 0;
}

gz_disc_err_t gz_disc_reader_add_withdrawal(gz_disc_reader_t *r, const uint8_t *b, size_t n, uint32_t tip)
{
    gz_disc_withdrawal_t w;
    gz_disc_err_t err;
    size_t i;
    int hides = 0;
    if (!r || !b) return GZ_DISC_E_ARGUMENT;
    if ((err = gz_disc_withdrawal_check(b, n, &r->ctx, tip, &w)) != GZ_DISC_OK) return err;
    forget_tombs(r, tip);
    /* Already past W2's window: nothing it could hide is still live. */
    if ((uint64_t)tip >= (uint64_t)w.withdrawn_height + GZ_DISC_WD_KEEP) return GZ_DISC_OK;
    for (i = 0; i < r->n_tombs; i++) {
        gz_disc_tomb_t *t = &r->tombs[i];
        if (!same_lobby(t->host_key, t->listing_id, w.host_key, w.listing_id)) continue;
        /* Keep the later height: it is kept longer (W2). */
        if (w.withdrawn_height > t->withdrawn_height) t->withdrawn_height = w.withdrawn_height;
        return GZ_DISC_OK;
    }
    for (i = 0; i < r->n_listings; i++)
        if (same_lobby(r->listings[i].host_key, r->listings[i].listing_id, w.host_key, w.listing_id)) hides = 1;
    if (r->n_tombs == GZ_DISC_READER_WITHDRAWALS) {
        /* Full. A withdrawal that hides a held listing may take the place of
         * one whose host has no listing held here (the one withdrawn
         * longest ago); any other is dropped (L8). One that has itself hidden
         * a listing goes last: its host often has nothing held precisely
         * because it hides that lobby, and once it went a replay of the
         * lobby would be shown again (review of #389, L-1). */
        size_t victim = GZ_DISC_READER_WITHDRAWALS;
        int pass;
        for (pass = 0; hides && pass < 2 && victim == GZ_DISC_READER_WITHDRAWALS; pass++) {
            for (i = 0; i < r->n_tombs; i++) {
                if (r->tombs[i].hid != pass || host_has_listing(r, r->tombs[i].host_key)) continue;
                if (victim == GZ_DISC_READER_WITHDRAWALS ||
                    r->tombs[i].withdrawn_height < r->tombs[victim].withdrawn_height)
                    victim = i;
            }
        }
        if (victim == GZ_DISC_READER_WITHDRAWALS) return GZ_DISC_E_FULL;
        drop_tomb(r, victim);
    }
    memcpy(r->tombs[r->n_tombs].host_key, w.host_key, 33);
    memcpy(r->tombs[r->n_tombs].listing_id, w.listing_id, 32);
    r->tombs[r->n_tombs].withdrawn_height = w.withdrawn_height;
    r->tombs[r->n_tombs].hid = (uint8_t)hides;
    r->n_tombs++;
    /* W3: every held version of the lobby goes. */
    i = 0;
    while (i < r->n_listings) {
        if (same_lobby(r->listings[i].host_key, r->listings[i].listing_id, w.host_key, w.listing_id)) drop_listing(r, i);
        else i++;
    }
    return GZ_DISC_OK;
}

/* The order of A5 and L7 within one group: latest start first, then the
 * smaller listing_id. 1 if a goes before b. */
static int before(const gz_disc_entry_t *a, const gz_disc_entry_t *b)
{
    if (a->start_height != b->start_height) return a->start_height > b->start_height;
    return memcmp(a->listing_id, b->listing_id, 32) < 0;
}

/* The output order: host key, then the order above. */
static int out_before(const gz_disc_entry_t *a, const gz_disc_entry_t *b)
{
    int c = memcmp(a->host_key, b->host_key, 33);
    if (c != 0) return c < 0;
    return before(a, b);
}

/* A2's second look at a coin: the statement was verified on arrival and an
 * outpoint's script never changes; what can change is whether it is spent,
 * its confirmations (a reorganisation) and the tip against valid_until.
 * 1: still good; 0: failed (drop); -1: the chain view did not answer. */
static int recheck(const gz_disc_reader_t *r, gz_disc_entry_t *e, uint32_t tip)
{
    gz_disc_coin_t coin;
    const gz_disc_chain_t *cv = r->ctx.chain_view;
    if (e->valid_until <= tip) return 0;
    memset(&coin, 0, sizeof coin);
    if (!cv || !cv->coin || cv->coin(cv->ctx, e->outpoint, &coin) != 1) return -1;
    /* Q itself is not compared with the key verified on arrival: an outpoint's
     * script does not change, so an honest chain view gives the same Q
     * (review of #389, N-1). Only its form is checked again. */
    if (coin.script_len != 34 || coin.script[0] != 0x51 || coin.script[1] != 0x20) return 0;
    if (coin.spent || coin.confirmations < GZ_DISC_MIN_CONF) return 0;
    e->value = coin.value_sat;
    e->checked_height = tip;
    return 1;
}

/* Keep, within each group that `same` puts together, the first `limit(e)`
 * kept entries in the order of before(). */
static void cap_groups(const gz_disc_reader_t *r, uint8_t *keep, int (*in_group)(const gz_disc_entry_t *),
                       int (*same)(const gz_disc_entry_t *, const gz_disc_entry_t *),
                       uint32_t (*limit)(const gz_disc_reader_t *, const gz_disc_entry_t *))
{
    uint8_t cut[GZ_DISC_READER_ALL];
    size_t i, j;
    memset(cut, 0, sizeof cut);
    for (i = 0; i < r->n_listings; i++) {
        uint32_t rank = 0;
        if (!keep[i] || !in_group(&r->listings[i])) continue;
        for (j = 0; j < r->n_listings; j++)
            if (j != i && keep[j] && in_group(&r->listings[j]) && same(&r->listings[i], &r->listings[j]) &&
                before(&r->listings[j], &r->listings[i]))
                rank++;
        if (rank >= limit(r, &r->listings[i])) cut[i] = 1;
    }
    for (i = 0; i < r->n_listings; i++)
        if (cut[i]) keep[i] = 0;
}

static int any_entry(const gz_disc_entry_t *e) { (void)e; return 1; }
static int nostr_coin(const gz_disc_entry_t *e) { return e->coin && e->carriers == GZ_DISC_NOSTR; }
static int same_host(const gz_disc_entry_t *a, const gz_disc_entry_t *b) { return memcmp(a->host_key, b->host_key, 33) == 0; }
static int same_coin(const gz_disc_entry_t *a, const gz_disc_entry_t *b) { return memcmp(a->outpoint, b->outpoint, 36) == 0; }
static uint32_t host_cap(const gz_disc_reader_t *r, const gz_disc_entry_t *e) { (void)r; (void)e; return GZ_DISC_HOST_CAP; }

/* A3 for one coin: the allowance of the smallest value any of its listings
 * last saw (one outpoint has one value; the minimum keeps a stale entry from
 * raising it). */
static uint32_t coin_cap(const gz_disc_reader_t *r, const gz_disc_entry_t *e)
{
    uint64_t v = e->value;
    size_t i;
    for (i = 0; i < r->n_listings; i++)
        if (nostr_coin(&r->listings[i]) && same_coin(&r->listings[i], e) && r->listings[i].value < v)
            v = r->listings[i].value;
    return gz_disc_allowance(v, GZ_DISC_UNIT_SIGNET);
}

size_t gz_disc_reader_shown(gz_disc_reader_t *r, uint32_t tip, uint64_t now, gz_disc_entry_t *out, size_t cap,
                            size_t *total)
{
    uint8_t keep[GZ_DISC_READER_ALL], order[GZ_DISC_READER_ALL];
    size_t i, j, n = 0;
    if (total) *total = 0;
    if (!r) return 0;
    forget_tombs(r, tip);
    drop_dead(r, tip, now);
    /* A2: a coin last checked more than 6 blocks ago is checked again; a
     * failure drops the listing. */
    i = 0;
    while (i < r->n_listings) {
        gz_disc_entry_t *e = &r->listings[i];
        if (e->coin && (uint64_t)tip > (uint64_t)e->checked_height + GZ_DISC_RECHECK && recheck(r, e, tip) == 0)
            drop_listing(r, i);
        else
            i++;
    }
    memset(keep, 0, sizeof keep);
    for (i = 0; i < r->n_listings; i++) {
        const gz_disc_entry_t *e = &r->listings[i];
        keep[i] = 1;
        /* A coin still unchecked: the chain view did not answer. Hidden now. */
        if (e->coin && (uint64_t)tip > (uint64_t)e->checked_height + GZ_DISC_RECHECK) keep[i] = 0;
        /* W3 once more: the shown list must not depend on the order of arrival. */
        if (withdrawn(r, e->host_key, e->listing_id)) keep[i] = 0;
    }
    /* A6: one coin, one host. Two host keys presenting one coin: both hidden
     * while both are live. */
    for (i = 0; i < r->n_listings; i++)
        for (j = i + 1; j < r->n_listings; j++)
            if (r->listings[i].coin && r->listings[j].coin && same_coin(&r->listings[i], &r->listings[j]) &&
                !same_host(&r->listings[i], &r->listings[j]))
                keep[i] = keep[j] = 0;
    /* A3 on Nostr (per coin), then A4 / L7 (per host), latest start first (A5). */
    cap_groups(r, keep, nostr_coin, same_coin, coin_cap);
    cap_groups(r, keep, any_entry, same_host, host_cap);
    /* Out, in order: an insertion sort of the kept indices. */
    for (i = 0; i < r->n_listings; i++) {
        if (!keep[i]) continue;
        j = n++;
        while (j > 0 && out_before(&r->listings[i], &r->listings[order[j - 1]])) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = (uint8_t)i;
    }
    if (total) *total = n;
    if (!out) return 0;
    for (i = 0; i < n && i < cap; i++) out[i] = r->listings[order[i]];
    return i;
}
