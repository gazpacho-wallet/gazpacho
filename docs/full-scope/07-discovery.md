# 7. Discovery

Design proposal, draft 1, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Finding a host is specified in depth and barely built. `spec/discovery.md` on `main` is draft 4.1 (2026-11-12), after three reviews; `docs/DESIGN.md` 11 still calls it "draft 2". It defines two designs. **Design C** (the demo wallet): a feature bit, direct queries to a host, signed listings and withdrawals, and Nostr with coin anchors. **Design D** (before mainnet): lobby beacons relayed among factory-capable nodes, opt-in store nodes, light clients. What is built today is only a query to a host whose address the member already knows: a scope-zero `hello` answered by `terms_offer` (`core/node/discovery.c`). The feature bit, the native discovery kinds, listings, withdrawals, Nostr, beacons and store nodes are not built. Which release the demo wallet is remains open (`docs/OPEN-QUESTIONS.md` Q2). Discovery moves no money: the worst it can do is waste a query or hide a lobby. **Scope for the real 1.0** (after the independent check of 2026-12-10): the designer needs only "an interface to select one among multiple LSPs" (1242/2), so the real 1.0 ships **design C only: direct queries and Nostr** (with coin anchors). Design D's beacon overlay, store nodes and light clients are **deferred** until there are enough hosts to need them; their spec stays as written, unbuilt. Lane: **FAST** for the code (no keys, no signing, no transactions); the spec's numbers and Nostr kinds need the owner.

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

A factory needs members, and members need to find a host. Today a member is given the host's address directly (`docs/SLICES.md`, Slice 1) [V]. That is fine for friends. It does not let a stranger find a lobby that fits them, or a new host find members.

Discovery answers: which hosts exist, which lobbies they have open, and on what terms. It must do that without a central list, without trusting what it is told, and without letting anyone flood the network for free.

**Who gains.** Members find lobbies that fit their conditions. Hosts fill lobbies. The network gains competition between hosts, which is the member's best answer to a bad host (leave, and join another).

## 2. The designer's version

The designer does not specify discovery. What he asks of the wallet is "an interface to select one among multiple LSPs" (Delving 1242/2) [V: as read by the independent check, 1242/2 lines 393-394]. His posts assume a host with clients already. In the UX notes the host "simply schedules the new client to join the next SuperScalar mechanism" (Delving 1242/2, section Standard Account Open) [V]. How a person picks that host, or compares two, is not discussed. How account opening "are communicated between the app and the LSP are left as an exercise to the reader" (same section) [V].

He does address spam at onboarding: "The LSP may require a minimum initial deposit, without deducting any amount from it, to prevent trivial DoS attacks where a botnet just spams the LSP." (Delving 1242/2, section Standard Account Open) [V]. That is spam against the host at joining, not spam in discovery.

`docs/LIFECYCLE.md` step 2 records the same: "neither has a lobby. The host invites the members it chooses" [V]. The lobby, and so discovery, is Gazpacho's own addition, recorded as such in the deviation audit [V: LIFECYCLE step 2].

## 3. Where Gazpacho stands today

**Specified** (`spec/discovery.md` draft 4.1, `main`) [V]:

| Layer | What | Section | Design |
|---|---|---|---|
| Capability | Odd feature bit 449 (candidate) in `init` and `node_announcement` | 3 | C |
| Listing | One signed record per lobby: host key, outer terms, start and expiry heights, optional anchor; at most 4,817 bytes; "Identical bytes on every carrier" | 5.1, 5.2 | C |
| Withdrawal | A signed tombstone, 141 bytes, final even for the host (W4) | 5.3 | C |
| Queries | `lobby_index_request`/`lobby_index`, `listing_request`/`listing`, native kinds 129 to 135 | 6 | C |
| Nostr annex | Kind 31867 (candidate), listing with a required anchor; withdrawal events | 17 | C |
| Anchors | A coin (P2TR key path) or a channel backing a listing; allowance `min(4, max(1, floor(V / unit)))` | 9 | C (coin), D (channel) |
| Beacon | About 166 bytes: "this host has a lobby open", no terms; priced by the host's own announced channels | 8 | D |
| Store nodes | Opt-in relays that fetch and serve listings | 11 | D |
| Light clients | Ask 1 or 2 store nodes | 12 | D |
| Overlay peering | Which factory-capable nodes link | 13 | D (informative) |

The spec's own summary: "Discovery can waste a query or hide a lobby; it cannot cost money" (section 1) [V].

**Release plan in the spec** (section 18) [V]: the demo wallet ships design C ("bit 449; direct native queries 129 to 135; listings and withdrawals; Nostr with coin anchors"); design D comes "before mainnet"; onion queries, registered numbers and Nostr's retirement later.

**Built** [V: code read 2026-12-10]:
- `core/node/discovery.c`: a member's query to a known host. It opens a fresh key pair, sends a scope-zero `hello`, checks every `terms_offer` "as a member checks one (terms.md 7 steps 1 to 6 ...)", and shows the lobbies with their fit. This uses `messages.md` 6.1, not the native discovery kinds of section 6.
- `GZ_VIEW_DISCOVERY` (view kind 10) and `POST /api/v1/discovery/query` (`spec/local-api.md` 14.2).
- `tests/net/test_lnmsg.c` accepts odd bit 449 when parsing; no code sets it.
- `program/api.c` reports `"listings": {"nostr": {"on": false}, "relays": []}`: a placeholder.

**Not built:** the bit in `init`; kinds 129 to 147; listing and withdrawal records; Nostr; anchors; beacons; store nodes; light clients; the lobby browser beyond one host.

**Reviews.** Draft 2: design C "ready after listed changes", design D "Needs rework" (`docs/reviews/review-discovery-d2.md`). Draft 3: both ready after changes (`review-discovery-d3.md`). Draft 4: "Design C (the demo wallet, 14.1): ready"; design D "ready after the small changes" (`review-discovery-d4-confirm.md`), applied as draft 4.1 [V]. One residual is open point 17, "**must be solved before mainnet**": many Tor connections from one attacker share the Tor total with honest askers [V].

**Open items** (`docs/OPEN-QUESTIONS.md`) [V]: A11 (beacon price, withdrawal finality, Nostr kinds 153 and 155 with 159 reserved: "price and withdrawal yes; the kinds no"); Q2 "Which release is the demo wallet?".

**Research.** `docs/research/discovery-research.md` (the question and the evidence), `docs/research/discovery-comparison.html` (the designs side by side), `docs/research/peering-research.md` [V].

**Owner decisions in force.** Owner decision 1 (2026-11-11): the outer rules are fixed when a lobby opens, and their digest, the **rules fingerprint**, is the lobby's identity (`spec/terms.md` header; `docs/DESIGN.md` 11) [V]. Owner decision 4: anyone may host (`discovery.md` 3 rule 2) [V]. The ideas ledger, section A, holds the owner's discovery decisions (A2 no host card, A8 the price, A9 the odd bit, A12 relaying on and collecting off) [V: cited in `discovery.md`].

## 4. Transactions and who signs each

**No on-chain transaction.** Discovery publishes nothing to the chain and spends nothing. A coin anchor points at an existing coin and is checked against the chain; it is not a transaction.

**Messages instead** (from `spec/discovery.md`; every number is a candidate, not final, section 2) [V]:

| Message or record | Carrier | Signed by | Carries | Size bound |
|---|---|---|---|---|
| Feature bit 449 | `init`; `node_announcement` | (the node's own announcement signature) | "This node speaks the factory protocol" | — |
| Listing record | `listing` answers; store nodes; Nostr `content` | The host key (BIP 340, `listing_sig`) | Host key, outer terms byte for byte, start and expiry heights, optional anchor | 4,817 bytes |
| Withdrawal record | `listing` answers; Nostr; beacon withdrawal | The host key (`withdrawal_sig`) | Host key, `listing_id`, `withdrawn_height` | 256 bytes (141 today) |
| `lobby_index_request` / `lobby_index` | Direct BOLT 8 (kinds 129 to 135); onion later | — (hints only, DQ3) | The host's listed lobbies | Capped at 4 lobbies |
| `listing_request` / `listing` | Direct; store nodes; onion later | The listing inside is signed | One listing, its withdrawal, or `listing_not_held` | — |
| `host_list_request` / `host_list` | Direct; onion | — | Hosts and up to 8 of their channels, for light clients | — |
| `lobby_beacon` (kind 141) | Overlay links between factory-capable nodes | The host's node key (`beacon_sig`) | Host, `outer_digest`, open and deadline heights, sequence, profile, `channel_sat` | 256 bytes |
| `overlay_init`, `beacon_filter` | Overlay links | — | Store and client flags; what a link wants | — |
| `pool_request` / `pool` | Overlay and client links | Each beacon inside is signed | A page of held beacons and tombstones | Paged |
| Coin anchor | Inside a listing | The coin's output key Q (`coin_sig`) | Outpoint, valid-until height, statement binding the host key | 600 bytes |
| Channel anchor | Inside a listing | The channel's four `channel_announcement` signatures | A public channel of the host | 600 bytes |
| Nostr events | Nostr relays (kind 31867) | Any Nostr key; validity from the inner record only | Base64 of the listing or withdrawal | — |
| Then, joining | Direct BOLT 8 only | Host (`terms_offer`), member (`join`, `ready`) | `messages.md` 6, 7 | — |

## 5. States and paths

### 5.1 A listing's life

| State | Entered when | Left when |
|---|---|---|
| Not listed | The lobby is unlisted or a Circle (profile 4, never listed) | — |
| Listed | The host signs a listing at `start_height` | Expiry, the outer deadline, or a withdrawal |
| Re-signed | The host re-signs with an **earlier** expiry, never later (L6) | As Listed |
| Withdrawn | The lobby starts or is cancelled (W7) | Kept until `withdrawn_height` + 1,014 (W2), then forgotten |
| Expired | The reader's tip reaches `expiry_height` | — |

### 5.2 A member finding a lobby (design C)

1. **Sources of hosts:** the built-in editable list; invitations and QR codes; Nostr events; with a graph, nodes setting bit 449 (DQ2).
2. **Index:** `lobby_index_request` over a direct connection; entries are hints.
3. **Listing:** `listing_request` for each entry; the reader checks L1 to L8 (5.2): canonical, the outer record valid under `terms.md` 7 steps 4 and 5, signature, heights, anchor, per-host cap.
4. **Withdrawal first:** on Nostr, query by `#d` before first showing a listing, so a withdrawal from any author is seen (17.1).
5. **Fit:** compare the listing with the member's conditions (`terms.md` 9). Show it.
6. **Join:** connect to the host, `hello` with `scope` = the listing's `outer_digest`; the `terms_offer` is checked in full by `terms.md` 7; the tree is checked at signing (`safety-rule.md` C8).

### 5.3 Paths, including failures

| # | Trigger | Who acts | End state | Worst loss per party |
|---|---|---|---|---|
| D1 | Normal find and join | Member | Joined lobby whose `outer_digest` equals the listing's | None |
| D2 | Host unreachable at query time | Member retries per DQ2 limits | No listing shown | Member: time |
| D3 | Listing fails a check (bad signature, wrong heights, anchor spent) | Reader drops it | Not shown, not forwarded | None |
| D4 | Host shows different terms at join than in the listing | Member: `terms_offer` digest ≠ `scope`; refused | Not joined | Member: one connection |
| D5 | Host withdraws a lobby | Readers apply W3 | Lobby hidden everywhere | None |
| D6 | Someone republishes an old listing (replay) | Reader: L6 and L7 keep the latest start; W3 hides a withdrawn one | Old listing not shown over a newer one | None |
| D7 | Nostr relay drops or hides events | Reader uses several relays; direct query | Possibly a lobby not seen | Member: a missed lobby |
| D8 | Store node censors a light client (design D) | Client asks two operators (open point 13) | Possibly a lobby not seen | Member: a missed lobby |
| D9 | Wallet restarts | Design C keeps nothing persistent but the host list; design D store nodes persist (S6) | Resumes | None |
| D10 | Host restores from seed | Beacons resume from its tip; no beacon until the tip is 2 above start and agrees with a second source (8.1) | No repeated sequence | None |
| D11 | Reorg moves the tip back | Listing liveness uses heights; anchor re-checked within 6 blocks (A2) | A listing may show or hide for a few blocks | None |
| D12 | Host goes silent after being listed | Listing expires (≤ 1,008 blocks); join attempts fail | Lobby disappears | Member: time |
| D13 | Lobby starts while a member is still browsing | Withdrawal (W7) | Shown as gone | None |

## 6. Accounting to the satoshi

**No satoshi moves.** Discovery builds, signs and broadcasts no transaction, and the member signs nothing that spends. The money facts:

- **Why no satoshi can be lost.** Nothing found is trusted. A member joins only with `scope` = the listing's `outer_digest`; the host's `terms_offer` must hash to it; the member's own conditions are checked against it (`terms.md` 7, 9); and the tree is checked at signing (`safety-rule.md` C8) [V: `discovery.md` 1, "What protects a member is unchanged"]. A lie in discovery can only point a member at a lobby that then fails those checks, or hide one. In a lobby "Members put in nothing at creation" (`docs/LOBBY.md`) [V].
- **What is counted instead:**

| Cost | Who bears it | Size (from `discovery.md`) |
|---|---|---|
| Relay bandwidth (design D) | Every relaying node | About 2.8 MB a day at 1,000 hosts: 1.9 MB relay, 0.26 MB scouts, 0.59 MB catch-up (13.8) [V]. Lightning gossip is about 103 MB a day for comparison [V: 13.8] |
| Store-node quota | Store nodes | One listing per beacon, at most 4,817 bytes, typically about 0.5 KB; at most 48 MB at 10,000 Sybil hosts (8.8) [V] |
| Beacon price (locked, not spent) | Hosts | `unit` / 4 of the host's half-capacity in channels at least 144 blocks old: 250,000 sat on mainnet, 2,500 on signet, per live beacon (8.2) [V] |
| Coin anchor (locked, not spent) | Hosts on Nostr | A coin of at least `unit` / 4; it stays the host's and is spendable at any time (spending it drops the listing) |
| Chain-server lookups | Readers | 3 lookups per channel anchor on Electrum, 4 on Esplora (A1) [V] |
| Nostr relay storage | Relay operators | One event per listing, refreshed every 24 h |
| Tor and direct connections | Hosts answering queries | Per-connection budgets (H2, S8) |

**Worked count.** A signet host with one listed lobby and a coin anchor of 5,000 sat: allowance = `min(4, max(1, floor(5,000 / 10,000)))`. V = 5,000 ≥ `unit` / 4 = 2,500, so the allowance is 1 live listing [I: `unit` on signet is 10,000 sat, as 8.2 gives 2,500 for `unit` / 4]. The coin stays in the host's wallet: 5,000 sat before, 5,000 sat after, 0 spent. Bytes: one listing of about 500 bytes, refreshed daily on 3 relays; one withdrawal of 141 bytes when the lobby starts.

## 7. What must be online when

| Party | When |
|---|---|
| Host | To answer direct queries (design C) for as long as it wants to be found; to send beacons and withdrawals (design D); to publish on Nostr when a lobby opens, every 24 h while live, and when it ends |
| Member | Only while browsing. Polling is limited to the lobby browser being open (14.1) |
| Nostr relays | Independent of Lightning; at least 3 in the built-in list |
| Store nodes (design D, deferred) | Not in the real 1.0. Later: always, by choice; at least 2 operators for a light client |
| Chain server | To check anchors and tips |
| Tower, watcher | Not involved |

## 8. Threat model

**What a hostile host can lie about, and how the member checks.**

| Lie | Check |
|---|---|
| Different terms at join than in the listing | The listing names `outer_digest` (the rules fingerprint). The member sends `hello` with that `scope`; a `terms_offer` with another digest is refused (`messages.md` 6.1; `terms.md` 7) |
| Adjustable values outside the listed ranges | Values move only inside signed ranges and freeze at the ready check (`terms.md`; owner decision 1) |
| A tree different from the terms | Checked at signing (`safety-rule.md` C8) |
| Lobby counts ("12 of 16 seats filled") | Not in listings or beacons at all; live details come from the host (`DESIGN.md` 11) and are shown as the host's claim [P] |
| A track record | Signed seat receipts and lobby-wide counts (owner decision 16c) are signed claims, not proofs; shown as such |
| Backing capital | Anchors are checked against the chain: unspent, 6 confirmations, value, bound to the host key (A1, A6) |
| Its own identity | Every listing is signed by the host key, and the connection checks the key (BOLT 8) |

**Other actors.**

| Actor | What it can do | The answer |
|---|---|---|
| Hostile relay or store node | Drop, delay or hide listings and beacons; learn who asks | Signed records cannot be forged or altered; ask two operators; direct queries; Nostr as a second path. It can censor, not deceive |
| Hostile Nostr relay | Hide events; serve old ones | Several relays; W3 hides withdrawn lobbies whichever author; L6 and L7 keep the newest |
| Sockpuppet hosts (Sybil) | Flood listings or beacons | Price in locked capital: per beacon, `unit` / 4 of channels 144 blocks old (B7); Nostr anchors (A3); at most 4 live listings per host (A4); at most 8 new sequences per host per 144 blocks (B9). 1,000 Sybil hosts lock 2.5 BTC on mainnet (8.8). The capital can be rented (open point 3) |
| Sockpuppet members | Spam queries at a host | Per-connection budgets, connections with a channel or seat first (H2); open point 17 for many Tor connections, before mainnet |
| Hostile third party | Republish a host's listing elsewhere | Harmless: same bytes, same signature, one listing; a withdrawal from any author also helps |
| The member's own host | See its member browsing rival hosts (first hop of onion queries) | First hop other than the member's own host (16, O4) |

**Privacy** (`discovery.md` 16, condensed) [V]: every peer learns bit 449; direct polling tells up to 32 hosts an hour the asker's address without Tor; a chain server learns which anchors interested the wallet; a Nostr relay learns the reader's address. Advice: Tor, a fresh key per session, the wallet's own chain server, two store operators.

## 9. Spec changes

| Spec file and section | Change |
|---|---|
| `docs/DESIGN.md` 11 | "draft 2" → draft 4.1; say what is built (a direct query by scope-zero `hello`) |
| `spec/discovery.md` 14.1 | Name the demo wallet's release once the owner answers Q2 |
| `spec/discovery.md` 18 | Design D moves from "before mainnet" to "when enough hosts need it"; the real 1.0 is design C; Nostr reading on by default with one switch |
| `spec/discovery.md` 14.1 | Add the scope-zero `hello` path already built as a design C fallback, or retire it once kinds 129 to 135 are built [P] |
| `spec/discovery.md` 22 open point 17 | Choose the Tor answer before mainnet (proof of work for askers with no resource, or a larger budget) |
| `spec/discovery.md` 22 open points 3, 4, 8 | Record the owner's A11 answers: price and withdrawal finality accepted; kinds 153 and 155 not |
| `spec/discovery.md` 2 | Final numbers chosen on the day of first use outside signet (owner only; nothing posted) |
| `spec/local-api.md` 14 | Lobby browser over several hosts; Nostr relay settings; Tor status |
| `spec/messages.md` 2 | Bit 449 set in `init` by builds with discovery (already written; code owed) |
| `spec/terms.md` 9 | The fit shown for a listing before join (already written) |
| `spec/discovery.md` (new section, if adopted) | Host claims shown to the member (signed receipts, counts), labelled as claims and never used in the fit [P] |

## 10. Options and recommendation

- `[UNCLEAR] Which release the demo wallet is — discovery.md 18: the demo wallet ships design C first; Slice 1 has no listings (OPEN-QUESTIONS Q2) — options: (a) the first signet release after the wider-network slice; (b) Slice 2's signet build; (c) only the full 1.0 — choice: (a): design C is small and reviewed, and finding hosts matters once payments leave the factory — revisit when the owner names release milestones (11-release.md).`
- `[UNCLEAR] DESIGN.md calls the spec "draft 2"; main has draft 4.1 — options: fix the line; leave — choice: fix in the docs pass that lands this folder — revisit never.`
- `[OPTIONS] The direct query already built (scope-zero hello) versus the spec's native kinds 129 to 135 — discovery.md 14.1: native kinds only — options: (a) keep hello as the demo's path and add the kinds later; (b) build the kinds now — choice: (b) before any public demo, keeping hello for invitations; both are safe for money, since terms are checked in full at join either way [I] — revisit if the kinds add no information beyond terms_offer.`
- `[OPTIONS] Scope of discovery in the real 1.0 — designer: "an interface to select one among multiple LSPs" (1242/2); discovery.md 18: design D before the main network; independent check of 2026-12-10: direct + Nostr, defer the overlay — options: (a) design C and D; (b) design C (direct queries and Nostr); (c) direct queries and invitations only — choice: (b). It meets the designer's need, the overlay is a large attack surface with its own flood work, and a few hosts do not need it; this departs from discovery.md 18's "design D before mainnet", which is amended — revisit when the number of live hosts makes direct queries and Nostr too slow or too easy to censor (for example more than about 100 listed hosts).`
- `[OPTIONS] Nostr on or off by default — owner ledger: Nostr optional annex; draft 1 of this file: off by default — options: (a) reading on by default while the lobby browser is open, publishing the host's choice; (b) off by default for both — choice: (a). With the overlay deferred, Nostr is the only way a fresh install with no channel finds a stranger's lobby; off by default would leave the browser empty for most people. The privacy cost (a relay learns the reader's address) is stated once in the browser, Tor is used when available, and one switch turns it off — revisit if design D is built (then Nostr may go back to optional).`
- `[CRITICAL] Tor budget before mainnet — discovery.md open point 17: many attacker Tor connections starve honest newcomers — options: (a) a small proof of work for askers with no resource; (b) a larger Tor total for hosts that can afford it; (c) accept — choice: (a), fail closed toward availability, decided before mainnet; acceptable on signet — revisit with signet measurements.`
- `[OPTIONS] Beacon price (design D, deferred) — discovery.md open point 3: unit / 4 of half-capacity, 144 blocks old; rentable — options: as written; count only the host's own funding; 1,008 blocks — choice: decided when design D is built, measured on signet first — revisit then.`
- `[OPTIONS] Must the built-in store-node list hold two operators (design D, deferred) — discovery.md open point 13 — options: yes; recommend only — choice: yes when design D is built; for the real 1.0 the same rule applies to Nostr: at least 3 relays from at least 2 operators in the built-in list — revisit if fewer operators exist at launch (then say so in the interface).`
- `[OPTIONS] Host claims shown in the browser (counts, receipts, track record) — designer silent; owner decision 16c gives signed receipts and counts — options: show as claims; hide — choice: show, labelled "the host says", never used in the fit — revisit if a verifiable track record (funded factories on chain) is added.`

## 11. Tests and signet proofs

Section 21 of `spec/discovery.md` lists the tests by tag ([C], [D], [Di]); vectors D0 to D30 are in section 20 and in `tools/spec-vectors.py` [V]. Added here [P]:

| # | Scenario | Pass when |
|---|---|---|
| T-DC1 | A listing whose outer digest differs from the host's `terms_offer` at join | Join refused; no seat; no key derived for the lobby |
| T-DC2 | A withdrawn lobby's listing replayed on Nostr by another author | Not shown (W3), before and after the withdrawal arrives |
| T-DC3 | A coin anchor spent between two reads | Listing dropped at the next show (A2, 6 blocks) |
| T-DC4 | Two relays disagree; one hides a lobby | Lobby shown from the other relay and from a direct query |
| T-DC5 | 64 listings from one host | At most 4 live shown, latest start first (L7) |
| T-DC6 | The member's wallet balance before and after any discovery flow | Unchanged to the satoshi; no transaction broadcast (asserted on the regtest node's mempool) |

Regtest: two hosts with coin anchors, a member with no graph, a local Nostr relay; the member finds both, joins one, and the other's withdrawal hides its lobby.

Signet milestone: a fresh install with only the built-in list and Nostr finds a lobby of a host it was never told about, joins it, and the factory forms; the host's anchor coin is unspent afterwards.

## 12. Dependencies

- `spec/discovery.md` draft 4.1; `spec/terms.md` (rules fingerprint); `spec/messages.md` 6.
- `11-release.md`: the owner's release names decide where the demo wallet sits.
- `09-host-notices.md`: withdrawals and host notices share the "signed by the host, final" pattern.
- `06-wider-lightning.md`: the host's announced node, also used as the channel anchor.
- Owner: Q2 (demo wallet release), A11 (price, finality, kinds), final numbers (only the owner may authorise a public proposal), open point 17 before mainnet.

## 13. Effort estimate

Lane: **FAST** for code (no keys, signing or transactions; terms are checked by existing SAFE code at join). The spec's number choices and any change to what a member checks before join are SAFE.

| Part | Builder-days |
|---|---|
| Spec touch-ups (section 9) and one review | 1.5 |
| Design C: bit 449, kinds 129 to 135, listing and withdrawal records, checks L1 to L8, W1 to W7 | 5 |
| Coin anchors and chain lookups | 2 |
| Nostr annex (publish, subscribe, `#d` check) | 3 |
| Lobby browser over several hosts (interface and local API) | 3 |
| Tests for design C (the [C] tests, T-DC1 to T-DC6), regtest | 3 |
| **Design C subtotal: the real 1.0** | **about 17.5** |
| Deferred, not in the real 1.0. Design D: beacons, overlay links, store nodes, pool, host list, light clients, peering | 15 |
| Design D tests and a signet overlay of several nodes | 6 |
| **Total if design D is built later** | **about 38.5** |
