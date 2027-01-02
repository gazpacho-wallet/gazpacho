# Compatibility and versioning across Gazpacho releases

Built on tentative owner decisions (2026-12-07). The owner answered Q1 to Q5 on 2026-12-18; the answers are written in as OWNER DECISIONS (section 5).

Design study and specification draft 8 (fix round 6 of draft 2), 2026-12-18 (job compat). **Docs only**: nothing here changes code, a record, a rule or a spec in force. Every number it names is a proposal, checked free on `main` and on every open branch on 2026-12-18, to be checked again by the code PR that takes it. **Lane: SAFE** (storage and protocol: the journal, the safety of repairs, and member and host checks before signing). The owner approved putting this in the plan on 2026-12-18.

**What the owner asked for** (2026-12-18), quoted so the design can be held to it: "be careful not to oversimplify, we are an elite cryptography application, there may be times we add special behaviors per version or exceptions to ideas like our app never allowing future schemas it doesn't recognize and any other exotic solutions that break the normal model, but only if we really need them ... someday version 1.4 may need to detect a version 1.3 journal and make adjustments rather than flat out ignore it ... bitcoin and LN are good at forward-looking feature recognition and backwards compatibility by default, are we up to their level?" The example given was a game that spots a save written by a buggy old version when it loads, and repairs it on the spot.

**The owner's guideline given after draft 1** (2026-12-18), a steer rather than a spec: "all of those ideas don't need to necessarily go in ... I'm more trying to steer you towards a simple pattern with exceptions instead of torturing yourself with a rigid software pattern ... rigid patterns have known ways of mitigating their worst restrictions ... think as the network of all these different versions and systems working together, the same way LN and Bitcoin network engineers do."

**First public release** (defined once here; used throughout): the first release tagged and published for people to install, that is, the first milestone, called "1.0.0" in the specifications (`docs/MILESTONE-TEMPORARY.md` MT-35; signet-only, README). "First tagged release" in this document means the same release. Which features it holds is set by the milestone plan (`docs/PLAN.md`, `docs/MILESTONE-TEMPORARY.md`), not here. [UNCLEAR] D-331-5 below records the reading.

## Changes, the owner's answers, round 1 (2026-12-18)

Both reviews of the owner's answers asked for the following. The owner's answers stand as given, and no mechanism is added.
- **No feature is inferred from silence** (A H1, B M1, A M4). The baseline needs no bit of its own, but a peer or tower has it only if it sent a feature list. A tower without record 37 is again counted only for header version 1, kinds 0 to 2 (E-1 (d)). A peer without `caps` again gets only the pre-list set (3.4, 3.4.1). From the first public release on, every release sends its list (3.4). D-331-4 is withdrawn, and D-331-6 is new.
- **"First public release" defined once** (above; B M2). The baseline no longer names the cooperative close, which the first milestone does not have (MT-13).
- **"No rug" in a user-facing page** (A M2, B M3): `docs/guides/updates.md`, linked from README. `docs/DESIGN.md` 13 and Q3 point to it.
- **Security fixes and the promise** (A M1, B M4): an open owner question, D-331-7, with (b) as the tentative reading.
- **Forward only and rule 2 reconciled** (A M3, B M5): going back a release is not supported. Where an older release can still read newer data (3.1, 3.2 rule 2, 3.2.2, DOWN), that is a safety margin, not a promise.
- **Lows:** Q4's message is the one E-3 already gives (A L1, B L1). Q4 states its cost again (A L4, B L2). Q1's derived rule is labelled D-331-1 (A L2, B L3). The blob build id is labelled D-331-2 (A L3). D-compat-21's revisit is restored (A N1). The "owner questions" in section 1 now say "owner decisions" (B N1). The gloss "(in releases or in time)" is dropped (A N1, B N2). C2's cost on the signet run is stated (B N3).

## Changes, the owner's answers (2026-12-18)

The owner answered Q1 to Q5. Section 5 now records them as OWNER DECISIONS, in place of the open questions and the interim rule D-compat-29. Only the text that depended on them changes: the downgrade rows (3.1, 3.2 rule 2), the upgrade floor (3.2.2), the baseline and the bit examples (3.4, 3.4.1, 3.4.2), the blob build id (3.3.1), C2's timing (section 4), and D-compat-7, -8, -11, -21 and -29. The "no rug" promise (Q3) is in `docs/guides/updates.md` (round 1). No mechanism is added. **Numbers:** none taken.

## Changes, round 6 (draft 8, 2026-12-18)

Re-check 5: both reviews agree the compaction carry rule closes A R4-M1. Both NACK only the round-5 defence. It is withdrawn; nothing else changes.

**The round-5 defence is withdrawn** (B R5-H1, A R5-M1). "A status-check mismatch on a state with no form record never re-sends" covered every state of every channel today, since no form record exists yet. It overrode `watchtower.md` 6 and WT-T8 (a failed `check` makes the tower not live and resends every blob of the session), so a tower that lost blobs could count as live and never be repaired.
- **Restored:** a failed `check` is a lost-data failure exactly as `watchtower.md` 6 says, for every channel: the tower is not live and every blob of the session is resent, each state blob in its recorded form (3.4.2).
- **Kept:** compaction carries **every** form record of each channel it keeps (A R5-L1) and never drops one; C3t adds it to W2's keep list (A R5-N1).
- **Where a missing record defaults:** with no form record, a state's form is header version 1, kinds 0 to 2. A record is missing only where none was ever written, and every channel today has only that one form, so the default rebuild is byte-identical for them.
- **R4-L3 closed:** a restore that has no form record (no journal) builds no state blob for a channel that existed before the restore, as `watchtower.md` 2.4 already forbids backup blobs for those channels (they are closed, `exit.md` 6.7, CH-21).
- **Test:** WT-T8 still passes for a default-form channel; a restore with no form record sends no state blob for a pre-restore channel. (3.4.2, 3.6, C3t; D-compat-31 rewritten to claim only what holds.)

**Numbers:** none taken. No new decision id.

## Changes, round 5 (draft 7, 2026-12-18)

Re-check 4: review B acknowledged draft 6. Review A closed every round-3 finding and found one path that drops the form record. Only that is fixed here.

**Compaction carries the form record** (A R4-M1). Nothing said compaction keeps the round-4 form record, and a missing record reads as the default form, so after compaction the status check would rebuild a non-default state in the default form, see a mismatch, and resend under the same T.
- **Changed:** compaction carries the form record of every channel it keeps, as it carries `writer` (3.2.1); C3t's code PR adds it to W2's keep list (`JOURNAL-COMPACTION.md`).
- **Defence:** a status-check mismatch on a state whose form comes from no record (the default) never triggers a re-send; the member recounts that tower as not covering the state, as for a refused blob (3.4.2). *(Withdrawn in round 6: see "Changes, round 6".)*
- **Test:** UP: after compaction, the status check still matches for a state in a non-default form, and no second `store` is sent. (3.2.1, 3.4.2, 3.6, C3t; D-compat-31.)

**Numbers:** none taken. New decision id: D-compat-31.

## Changes, round 4 (draft 6, 2026-12-18)

Re-check 3: review B acknowledged draft 5. Review A found two closures one step short and one vestigial rule. Each is closed with a sentence or two; nothing else is added.

**The form of each state blob is recorded** (A R3-H1). Nothing recorded which form a state's blob used, so after an upgrade that changes the form, the status check (`watchtower.md` 6) would rebuild an old state in the new form, see a mismatch, and resend every blob under the same T: the tower gets both plaintexts' XOR.
- **Added:** the first release that builds a state blob in any form other than header version 1 with kinds 0 to 2 first ships, read-only (rule 2), an **even** journal record [P] (number taken by C3t's code PR) giving a channel's form (header version and kinds) and the first state it applies to. With no such record, a state's form is header version 1, kinds 0 to 2.
- **Changed:** every build of a state's blob (first upload, the status-check rebuild, a lost-data resend, a restore, a new tower) uses that state's recorded form, so none sends a second form under an acknowledged locator. A release keeps the builder of every form a live channel uses, within E-2's bound.
- **Need for even:** a build that skipped the record would rebuild in its own form; an even record makes it stop with `version_mismatch` (rule 3) instead.
- **Test:** UP and WIRE: after an upgrade that adds a form, the status check still matches and no second `store` is sent under any acknowledged locator. (3.4.2, 3.6, C3t; D-compat-30.)

**Every WV snapshot keeps the 9.5 header** (A R3-M1). Payment records hold the same sparse snapshot in field 6, and step 7's read-only pass reads them too. **Changed:** every snapshot field WV re-encodes (channel field 16, payment field 6) keeps the 9.5 header with a new tag; a WV form that cannot goes in a new even field or record type (`version_mismatch`, rule 3). C3's test covers a payment record too. (E-1 (a), section 4, C3.)

**No lead for towers** (A R3-M2, R3-L1). With no stored set, "act one release before announcing" had no effect and contradicted WIRE. **Changed:** a tower announces exactly what its running build acts on; going back any distance is caught by the member's re-read. WIRE's two tower rollbacks now expect the same thing. The 3.1 row is rewritten. (3.1, 3.2 rule 2, 3.4.2, 3.6, D-compat-25.)

**An unreadable newest held exit** (A R3-L2): E-3 (b) says an unreadable newest `payouts_held` never falls back to an older one; DOWN gains that case. Need: the older one is superseded, and 1242/1 makes it punishable.

**Numbers:** none taken (the form record is numbered by C3t's code PR). New decision id: D-compat-30.

## Changes, round 3 (draft 5, 2026-12-18)

Re-check 2: review A acknowledged draft 4. Review B found that two round-2 additions went past their need and made things worse (the re-send to a tower and the tower's refusal to start), and three gaps. Draft 5 removes both additions and closes each gap with a sentence or two. Nothing else is added.

**One form per state, never re-sent** (B R2-H1). A state blob is encrypted under `SHA256(T)` with a fixed nonce, so two plaintexts under one T give a tower, or two towers run by one operator, their XOR before any breach (`watchtower.md` 2.1).
- **Changed:** the member fixes a state's blob form once, when it first builds the blob, and sends those exact bytes to every tower. A tower that does not announce everything that form needs does not count for that state.
- **Changed:** when a re-read of `caps` drops an item, the states that need it are recounted as refused at that tower and never re-sent there. The member seeks cover at a tower that announces the item, with the same bytes; where no counting copy remains, `UNPROTECTED_MAX`, `no_live_tower` and CH-20 (b) apply, and the person is told.
- **Removed:** round 2's "re-sent in the newest form the tower still announces" (3.4.2).
- **Test:** WIRE checks that a rollback causes no second `store` under any acknowledged locator. (3.4.2, 3.6.)

**No refusal to start** (B R2-M1). **Removed:** the tower's stored announced set and its refusal to start. A tower two releases back would then answer nothing, kind 0 to 2 penalties included, where the member's re-read alone loses only the states that need the dropped item. **Kept:** the member's re-read, and rule 2's "act one release before announcing", which keeps a one-release rollback acting (round 4: withdrawn, A R3-M2). **Instead:** the notes of a release that first announces a header version or kind warn tower operators that going back below it makes members stop counting the tower for the states that need it. **Test:** WIRE's tower on N+1 that goes back to N−1 now announces less; the member recounts, and kind 0 to 2 penalties are still answered. D-compat-25 is updated. (3.4.2, 3.6.)

**WV keeps field 16's header** (B R2-M2). A pre-WV reader reads field 16's `layout` (8 bytes) and `size` (a minimal BigSize) before it compares the tag; any other shape is corruption, which offers a restore and never starts the locked watcher. **Changed:** WV's field 16 begins with `layout` (8 bytes, a new tag) and `size` (a minimal BigSize), as `journal.md` 9.5 has them, followed by the WV body. C3's test uses a real WV-shaped body, not a sparse one with only the tag changed. (E-1 (a), section 4, C3.)

**Which held exit is current** (B R2-M3). E-3 (b) gains three sentences: the newest `payouts_held` of a factory wins, and every later release that supersedes a held exit writes a new one; a factory with any `exit_ended`, whatever its `ended_how`, known or not, is not published; a later way of retiring a held exit that this cannot express is a floor (3.2.2). **Need:** after leaf states advance, a member stopped two releases back would publish a superseded exit, which 1242/1 makes punishable. **Test:** DOWN with two `payouts_held` records (only the newer is published) and an `exit_ended` with an unknown `ended_how` (nothing is published). (E-3, 3.6.)

**Q4 completed and neutral** (B R2-M4). WV ships its reader one release before its writer (rule 2: a release can decode WV's encoding of its own structs), so WV is not a floor and a host reaches it without Q4. Q4 gains option (e), upgrade forward only, with its cost. The interim host rule leaves the question and becomes the tentative decision D-compat-29. (3.2 rule 2, 3.2.2, section 4, Q4.)

**Smaller points** (B R2-L1, R2-L2): `caps` is reset at each connection, and only the `hello` rate limit counts per member key. On a scope-zero connection, `host_caps` counts under the 4-per-second cap on scope-zero answers (a browsing member has no live channel to wait on). (3.4.1.)

**Numbers:** none taken. Withdrawn: the tower's announced-set item (never numbered). New decision id: D-compat-29.

## Changes, round 2 (draft 4, 2026-12-18)

Re-check 1 of both reviews closed every round-0 finding and found nothing added without a need. Both found one High, the same case. Draft 4 fixes it with the smallest mechanism, closes the Mediums, and adds nothing else. Each addition names its need.

**A tower that goes back one release** (A R1-H1, B R1-H1):
- **Added, member side** (round 3: the re-send is withdrawn, B R2-H1)**:** the member sends `tower_terms_request` at every connection to a tower and with every status check (`watchtower.md` 6), and reads the tower's `caps` again each time. When a header version or kind it relied on is no longer announced, every acknowledged state whose blob needs it is recounted as refused at that tower: re-sent in the newest form the tower still announces where the state can be answered that way, otherwise unprotected there (`UNPROTECTED_MAX`, `no_live_tower` and CH-20 (b) where no counting copy remains), and the person is told. (3.4.2.)
- **Added, tower side** (round 3: the stored set and the refusal to start are withdrawn, B R2-M1; round 4: the one-release lead too, A R3-M2)**:** a tower acts on a header version or kind one release before it announces it (rule 2), and records in its own store every header version and kind it has ever announced. A tower build that does not act on everything in that record refuses to start. Going back one release keeps acting; going back further fails liveness instead of holding blobs it ignores. (3.4.2.)
- **Need:** the rolled-back tower holds every blob, so it passes liveness, but ignores kind 3, and on a header version 2 drops the whole blob as `bad_record`, ordinary penalties included, while the member still counts it.
- **Test:** WIRE gains "HEAD's member, tower on N+1 then N", and "tower on N+1 then N−1" (refuses to start, not live; round 3: now announces less and keeps answering kinds 0 to 2). (3.6.)

**What the link exception covers** (A R1-M4, B R1-L3): rule 2's exception for items sent only to an announcing peer covers the wire item alone. Whatever the feature stores (journal, bundle, blob, a tower's store) is its own item under rule 2. A peer that stores an item and acts on it later (a blob kind, a header version) acts on it one release before announcing it. A release that writes such stored state with no earlier reader release is a declared downgrade floor (3.2.2), and DOWN tests it. (3.2 rule 2.)

**`host_caps` on every connection** (A R1-M1): `terms_offer` is not sent on every connection (a scope-zero `hello` with no listed open lobby, a scoped `hello` for an ended lobby, a rate-limited `hello`).
- **Changed:** `host_caps` moves to its own odd kind **17** `host_caps`, host → member. The host sends it once on every connection, in answer to the first `hello` on it, whatever its scope or the rate limit, and again when its bits change. `terms_offer` record 3 is released.
- **Also:** the host records `caps` from every `hello`, rate-limited ones included. A channel that waits for a feature never waits past its HTLC deadlines (1143/16) or the factory's timeout (1143/1).
(3.4.1.)

**The held exit frozen like the penalty record** (B R1-M1): E-3 (b) now freezes the journal record `payouts_held`, not only its bytes in the factory blob (E-2). It never gains another even field. Every later exit form puts fully signed transactions there, with anchor-only children, so an older watcher publishes them by their own locks. A form that cannot go there is a floor needing an owner decision (3.2.2). Test: DOWN with an unknown odd field (published) and an unknown even field (refused and said). **Need:** a member two releases back otherwise publishes no exit before the timeout.

**S3 and WV** (A R1-M2): WV re-encodes the channel snapshot **inside S3's field 16**, under a new layout tag. S3 gains no field. #319's watcher reads only fields 2, 8 and 10, never 16 (B's check). Test (C3): a pre-WV watcher answers an S3 whose field 16 holds an unknown layout tag. (E-1 (a), section 4.)

**Old leaf states for a stopped member** (A R1-M3): kind 3 is planned (`watchtower.md` 2.3), so E-1 gains (e). The release that first writes old-state responses to the journal puts them in a record frozen as S3 is, as fully signed bytes. It ships that record read-only first (rule 2), and the locked watcher reads it and publishes from it. A member stopped further back than that reader release does not answer an old leaf state: that release is listed as a floor (3.2.2) and covered by DOWN. No record is defined now.

**Q4** (A, B R1-L1, A R1-L2; round 3: the interim rule moved to D-compat-29, B R2-M4): Q4 now says that its interim host rule is option (b), applied by release process and not in code. It also states the cost: until WV or an answer, a host with live channels can take no release that changes a layout tag, fixes included (W1h and W2p are planned layout changes).

**Smaller points:**
- C6 ships the `deadline_summary` reader one release before the writer (A R1-L1, B R1-N3).
- A commitment form whose penalties fail the oldest supported release's check is a floor needing an owner decision (B R1-L2).
- Rule 5 counts an incarnation without a `writer` as another build (A R1-N1, B R1-N2).
- A fix-up stays in every release whose upgrade floor is at or below the faulty release (A R1-N2).
- The exception count is four, and D-compat-6 is updated (B R1-N1).

**Numbers** (free on `main` and every open branch on 2026-12-18): message kind 17 `host_caps`. Released: `terms_offer` record 3. The tower's announced-set record lives in the tower's own store, which `watchtower.md` does not number; C3t numbers it (withdrawn in round 3).

## Changes, round 1 (draft 3, 2026-12-18)

Reviews A and B of draft 2 both confirmed the prior art, the gap assessment and that the simplification follows the owner's guideline, and both refused it on one ground: the mixed-version **network** around penalties and exits. Draft 3 keeps the default rule and the short exception list, and adds back only what a finding names. Each addition below says the concrete need it answers.

**Towers on older releases** (A H1, B M-5's tower half):
- **Added:** one odd record, `caps` (tower record **37**), in `tower_terms` and `tower_terms_request`. The tower lists the state-blob header versions and kinds it acts on; a tower without it is taken as header version 1, kinds 0 to 2. A member counts a tower for a state only if the tower announces everything that state's blob needs; otherwise that state is unprotected at that tower, as a refused blob is (`watchtower.md` 3.3, 7.2). The version-1 header and kinds 0 to 2 are frozen under E-1. (3.1, 3.3 E-1, 3.4.2.)
- **Need:** `old_state_response` (kind 3) is planned; a 1.0 tower acknowledges a blob holding it and then ignores the kind (`watchtower.md` 2.2), so the member would count a state as protected that no tower answers. Draft 1 never had this record; it is new.

**Frozen penalty data really frozen** (A M1, B H-3):
- **Changed:** E-1 now freezes the whole `revocation_in` (S3) record as #315 leaves it: it never gains another even field, for any purpose. Every later commitment form puts what an answer needs into field 10's frozen layout (fully signed penalties), so an older watcher publishes them without understanding them. Odd fields are only for hints the watcher can do without. Same for the state blob: no new required kind or header version without the tower's `caps` bit. (3.3 E-1.)
- **Need:** #319's watcher refuses an S3 with any unknown even field. Under draft 2 the next even field on S3 for any purpose would have blinded every older watcher; and odd "penalty data" would have been skipped silently.

**Stopped on `version_mismatch`** (B H-1, A H2, B M-3, B M-4):
- **Corrected:** "back one release opens normally" is true only once snapshots are field-by-field (WV). Until then, every release that changes a snapshot layout tag is a downgrade floor; the previous release stops on its journal. 3.2 rule 2 now says so, and the release-notes escape is removed: the layout floor before WV is the only floor without an owner decision. (3.2 rule 2, 3.2.2.)
- **Added back, as E-3:** draft 1's X-2 deadline record, now `0x00080006` `deadline_summary` for both roles, frozen and read from a journal the reader otherwise refuses. **Need:** a stopped member without a key store (every release build today) knows no `unlock_by` and a stopped host knows nothing, while the designer's timeout (1143/1) and HTLC deadlines (1143/16) bind both.
- **Added, as E-3's second half:** the stopped member's watcher also publishes its held exit (`payouts_held`, JR-1's record, whose bytes E-2 already freezes inside the factory blob) at its deadline. **Need:** without it, a member stopped near a factory's timeout has no exit until it goes forward again.
- **Host:** still runs nothing when stopped; it gets E-3's deadline message, and until Q4 is answered no floor release is run on a host with live channels. Q4 is recast for both roles with B's options.

**Capabilities on live links** (B H-2, A L4):
- **Added back:** `hello` record **1** `caps` (member) and `terms_offer` record **3** `host_caps` (host, sent in answer to every `hello`), released in draft 2; plus the tower's record 37 above. Neither side sends an even item outside the bits the peer last announced on that connection. (3.4.1.)
- **Need:** channel messages (kinds 1024 to 1060) and tower traffic run for a factory's whole life over links where draft 2's `join` check never runs again; a host moving ahead of a lagging member would stall a live channel.
- **Also:** a host proposes no attempt using a feature missing from the `lobby_needs` it last sent (A L4).

**Understand before use means acting correctly** (A M2, A M3, A M5, B M-3, B L-4):
- Rule 2 now defines "read-only" as implementing every duty the item creates (exit, penalty, deadline, signing check), not parsing it. A **DOWN** job (release N−1 opens N's capture and acts the same) joins UP and WIRE. (3.2, 3.6.)
- New rule 5: anything whose staleness is unsafe (counters, indexes, anything that names a state) is even; a release re-derives its own odd items once an older build has written after them, and treats absent odd items in an older build's batches as normal. (3.2.)
- New 3.2.2: each release states two floors, the oldest data it opens and the oldest release that opens its data. After the first tagged release the upgrade floor stays below every release that could have written a factory or channel still live, unless the owner decides otherwise; step 1's `layout-break` is forbidden from then. New owner question Q5.

**`writer` provenance** (A M4, B M-1, B L-3): `writer` is now written in every incarnation's first batch, with the incarnation as field 6; batches of an incarnation without its own `writer` have unknown provenance and no fix-up runs on them. Compaction runs the fix-ups it knows first, then carries provenance as `writer` records in the checkpoint, so `journal_lineage` is unchanged. (3.2.1.)

**Fix-ups** (B M-2, A L1, B M-5, B L-2): rule 3's "stop" is defined (no new state or HTLC; watching, penalties, tower uploads, exits, claims and the remedy's own signatures continue) and reconciled with D-compat-12. Backup and factory blobs gain the writer's build id (version 2 of their plaintexts, shipped read-only first), so fix-ups may run on restore input; state blobs get none (the tower reads them), and a fault there is answered by not counting that tower for the state. E-2 is bounded by the factory's life (B L-6). Rule 4's cost to a host is bounded and warned (B L-2), and C1 must precede compaction (A L2).

**Smaller points:** the gap table (G5, G6, G9, G11) now says what is true (B L-1); Q1 and Q2 are neutral (A L3, B L-5); citations: Bitcoin Core's refusals cited to `walletdb.cpp` (B N-1), LND #6548 (B N-2), #1092's title (A N2), LDK `Channel`'s version marked [I] (A N3), "replace" not "withdraw" (A N4), #315 and #319 re-read at `e41432e7` and `7f22273c` (A N1, B N-3), and 1242/1's even TLV cited (B N-4).

**Numbers** (free on `main` and every open branch on 2026-12-18): `0x00080006` `deadline_summary` (released in draft 2, taken again); `hello` record 1 and `terms_offer` record 3 (released in draft 2, taken again); tower record 37 `caps`. `0x00040015` `writer` gains field 6.

## Changes, simplified (draft 2, 2026-12-18)

Draft 2 keeps the prior art (1) and the gap assessment (2), and cuts the design to the smallest set that keeps a mixed-version network of members, hosts and towers safe: odd/even as the default, "understand before use", one odd `writer` record, two exceptions plus rules for fix-ups, and two odd records so a lobby's needs are checked at `join`.

**Dropped or deferred, and why:**
- **Minimum reader format, its format table and CI check** (draft 1 3.1.1 to 3.1.3): odd/even already refuses what an older build cannot read, and "understand before use" (3.2) keeps one-release downgrades working without a new number in every journal.
- **Numbered upgrade and repair steps, the `compat_step` record, the run-time protected-set digest and the pre-step copy** (draft 1 3.2): replaced by plain fix-ups under seven rules (3.3.1). Append-only with record types the old release reads means the old release still opens the result, so no copy is needed. No fault exists yet to repair; the list is written when the first one is found.
- **X-2 `deadline_summary`** (a frozen record so a stopped host could still name its deadlines): deferred. "Understand before use" (3.2) means a host that goes back one release opens normally, which is the common case X-2 was for; whether a host may be stopped at all is owner question Q4. *(Draft 3: the premise was false while snapshots are raw structs; restored as E-3, see "Changes, round 1".)*
- **X-4 known-bad peer builds and the governed exception list with its CI check**: deferred until a case exists; each exception now lives in the spec it touches.
- **X-5 copying unknown odd items through compaction**: replaced by "never compact what you skipped" (3.2 rule 4).
- **`hello` and `terms_offer` host capability records, bit pairs, capability retirement**: two odd records and one bit per feature are enough (3.4); retirement is designed with the first retirement. *(Draft 3: `hello` record 1 and `terms_offer` record 3 restored for live links, 3.4.1; bit pairs and retirement stay dropped.)*
- **The rule-set registry, per-rule-set modules and the retirement schedule** (draft 1 3.5): deferred to the first rule set due for retirement.
- **The six-column matrix and the corpus storage split** (draft 1 3.6): cut to UP and WIRE from the first tagged release, with capture of signet-run data now.
- **The `dev_journal` launch cut and deleting step 1's reader** (draft 1 3.1.6, D-compat-11): not this note's to decide; now owner question Q1.
- **Numbers released:** `0x00040014`, `0x00040016`, `0x00080006`, `hello` record 1, `terms_offer` record 3. *(Draft 3 takes `0x00080006`, `hello` 1 and `terms_offer` 3 again.)*

**The short answer.**
- On the wire, yes. We use Lightning's own rules: odd and even message kinds and record types, with every field a record.
- On terms and signing, we are stricter than Lightning, on purpose. Anything that can cost money is even, so an unknown one is refused.
- On storage, capability negotiation and release-to-release testing, **no**. The journal has no writer version, no minimum reader version and no upgrade path. Its snapshots are raw C structs. A member and a host on different software first find out at the signing proposal. And nothing tests one release's data against the next.

Section 2 goes area by area. Section 3 is the design that closes the gaps that matter for a mixed-version network: one default rule, a few named exceptions, fix-ups for known faults, the lobby's needs checked at `join`, and each side's capabilities known on every live link (host, channel and tower). Section 4 gives the build order, and section 5 the decisions, the owner's among them.

Marks, as in this folder: **[V]** verified first-hand at the pinned source on 2026-12-17 or 2026-12-18; **[C]** read in our own code or specs on `main` at `a0e3c239`; **[I]** inferred; **[P]** proposed here.

## Contents

1. Prior art
2. Honest gap assessment
3. The design: one default rule, a few named exceptions
   - 3.1 The network, pair by pair
   - 3.2 The default rule: understand before use
   - 3.3 Exceptions, each with a named need
   - 3.4 The lobby says what it needs
   - 3.5 Factories keep their rules for life (unchanged)
   - 3.6 Testing release against release
4. What to build, in which order
5. Decisions
6. Sources

---

## 1. Prior art

The five systems that `STORAGE-PRIOR-ART.md` read at pinned commits (LDK v0.2.9, LND v0.21.8-beta, Core Lightning v26.12.1, Eclair v0.14.9, upstream SuperScalar `50f7fa13`) are cited from it. Bitcoin Core, the BOLTs and the general practice below were read for this note.

### 1.1 Bitcoin Core

**The wallet's minimum version** [V `src/wallet/walletutil.h`, `walletdb.cpp`, `wallet.cpp` at `v29.0`]:
- `enum WalletFeature` numbers each wallet feature by the client version that introduced it (`FEATURE_HD = 130000`, `FEATURE_HD_SPLIT = 139900`, `FEATURE_LATEST = FEATURE_PRE_SPLIT_KEYPOOL = 169900`).
- A wallet stores `minversion`, raised only when a feature that needs it is first used. A load that finds `minversion > FEATURE_LATEST` returns `DBErrors::TOO_NEW` (`walletdb.cpp`, `LoadMinVersion`), shown as "Error loading %s: Wallet requires newer version of %s".
- The enum and the version machinery were removed after the legacy wallet, in PR #32977 ("wallet: Remove wallet version and several legacy related functions", merged 2025-08-15, so gone in v30.0). The `"minversion"` key is still defined, and no longer read [V].
- **What it gets right:** the minimum reader version rises only when a feature is used. So most wallets stayed readable by older releases for years.
- **Its limit:** one integer for the whole wallet. It cannot say "only this part needs a newer reader".

**Wallet flags: an explicit, named exception to "refuse unknown"** [V `walletutil.h`, `wallet.cpp`; PR #9662, merged 2018-07-20]:
- The flags are a 64-bit field split in two. The comment reads: "wallet flags in the upper section (> 1 << 31) will lead to not opening the wallet if flag is unknown / unknown wallet flags in the lower section <= (1 << 31) will be tolerated".
- `walletdb.cpp`'s `LoadWalletFlags` logs "Unknown non-tolerable wallet flags found" and returns `DBErrors::TOO_NEW` (`CWallet::LoadWalletFlags` in `wallet.cpp` only returns a `bool`).
- This is the odd/even rule applied to storage. Bitcoin Core uses it for exactly the case the owner describes: a few properties an old reader may safely ignore.

**Testing against previous releases** [V]:
- PR #12134 (Sjors Provoost, merged 2020-02-12) added `feature_backwards_compatibility.py`, which builds or downloads earlier releases and runs them against wallets the current code made, and the other way round.
- PR #26601 renamed it `wallet_backwards_compatibility.py`.
- `test/get_previous_releases.py` fetches the binaries, and CI runs a previous-releases job (`ci/test/00_setup_env_native_previous_releases.sh`, `DOWNLOAD_PREVIOUS_RELEASES=true`).
- **What it gets right:** compatibility is checked by running the old binaries, not by reasoning about them.

**Peer protocol** [V BIPs 144, 155, 159, 339]:
- Service bits in `version` announce what a peer offers (`NODE_WITNESS = 1 << 3`, BIP 144; `NODE_NETWORK_LIMITED`, bit 10, BIP 159).
- Optional features are agreed between `version` and `verack` by messages that "MUST be sent … prior to sending a verack": `wtxidrelay` (BIP 339) and `sendaddrv2` (BIP 155).
- **What it gets right:** everything both sides depend on is settled in the handshake, before either side relies on it. That is the model for 3.4.

**Where it failed: BIP 50** [V `bip-0050.mediawiki`, "March 2013 Chain Fork Post-Mortem"]:
- Releases before 0.8 configured too few Berkeley DB locks to accept one large but valid block, which 0.8 accepted, and the chain split.
- An undocumented property of one release's storage became a consensus rule nobody had written down.
- **Lesson:** behaviour that differs between releases is part of compatibility, whether or not anyone declared it. Only running the releases against each other finds it (3.6).

**A repair through migration** [V PR #29124, merged 2025-04-28]: "A bug in 0.21.x and 22.x resulted in some wallets having invalid derivation paths that are the concatenation of two derivation paths." Migrating a legacy wallet to descriptors rebuilds the paths from the descriptors and drops the bad metadata. #29124 adds the test.
- This is a repair keyed on a known footprint from known versions, done as part of an upgrade.
- It came years after the bug, and it repairs only data the wallet can derive again. It never touches anything signed.

### 1.2 BOLT 1 and BOLT 9

[V `lightning/bolts` `01-messaging.md`, `09-features.md`]
- **Feature bits come in pairs.** The even bit means compulsory and the odd bit optional ("it's OK to be odd").
- On `init`, a node that meets an unknown even feature bit "MUST close the connection". An unknown even message type closes it too.
- In a TLV stream, an unknown even type "MUST fail to parse the `tlv_stream`", and an unknown odd type is ignored.
- Bits are also declared per context (`init`, node and channel announcements, invoices), so each place says what it needs.

**How Lightning retires features** [V]:
- PR #962 (2022) made `var_onion_optin` compulsory.
- PR #1092 ("Clean up: remove two unused features, assume four more", merged 2024-05-20) added the `ASSUMED` marker: `option_data_loss_protect`, `option_static_remotekey` and `var_onion_optin` may be relied on without negotiation. PRs #1242 and #1232 later assumed `payment_secret` and `option_channel_type`.
- #1092 also removed `option_anchor_outputs` (bits 20/21) and renamed 22/23 `option_anchors`. The zero-fee-HTLC form came from PR #824, whose body says it "hinders the fee siphoning attack" (lightning-dev, September 2020).

**What it gets right:**
- The receiver decides, per item, whether ignoring it is safe. The writer marks that choice in the number, so an old receiver needs no knowledge of the new feature to make the right call.
- Lightning also has a path to retirement: compulsory, then assumed, then the old code deleted.

**Where it failed:**
- `option_anchor_outputs` shipped, was found to leak value (fee siphoning), and needed a second bit pair and years to retire. The feature bit worked as intended; the feature itself was flawed.
- **Lesson:** negotiation must be able to *replace* a feature (a new bit pair, then the old one removed) as well as add one. This note defers the mechanism to the first case (3.4, "Changes, simplified").

### 1.3 LDK

[V `STORAGE-PRIOR-ART.md` 2.1; `lightning/src/util/ser_macros.rs`, `chain/channelmonitor.rs`, `ln/channelmanager.rs`, `ln/channel.rs`; CHANGELOG]
- **Every persisted object starts with two numbers:** the version that wrote it and the minimum version that can read it. `read_ver_prefix!` returns `DecodeError::UnknownVersion` when that minimum is above its own.
  - Both are 1 for `ChannelMonitor` and `ChannelManager` [V]; 4 for `Channel` [I] (not confirmed first-hand at the pinned line).
  - Fields are TLV with the odd/even rule.
  - So most additions need no version bump, and the minimum is raised only when old readers would misread.
- **Each release states its downgrade limit.** 0.2's CHANGELOG (2025-12-02): "After upgrading to 0.2, downgrading to versions of LDK prior to 0.0.123 is no longer supported (#2933)."
- **What it gets right:** versions are per object, so one monitor can need a newer reader without the others; and the downgrade limit is stated, not discovered.
- **Where it failed** (`STORAGE-PRIOR-ART.md` 2.1): asynchronous persistence carried a long tail of fund-safety fixes (#3120, #3907, #5787), and archiving once lost a preimage (#3450).
- **Lesson:** a format can be perfectly versioned while the logic that writes it is wrong. Fix-ups (3.3) exist for that case.

### 1.4 LND and Core Lightning: numbered migrations, refuse what is newer

**LND** [V `channeldb/db.go`; `STORAGE-PRIOR-ART.md` 2.2]:
- `dbVersions` is a numbered list of one-way migrations, run in one bbolt transaction.
- A database newer than the binary is refused: "Refusing to revert from db_version=%d to lower version=%d" (`ErrDBReversion`).
- Optional migrations are chunked and can be re-run.
- **An incident** [V lnd issue #6548, PR #6551, merged 2022-05-19]: after a channel-data migration (migration 25, as #6551's discussion names it; the issue itself does not), `lncli closedchannels` failed with "unable to fetch chan info: unexpected EOF". It was caught on master before v0.15.0. Migrations 26 and 27 were added, and `MigrateHistoricalBalances` "patches" the historical channels migration 25 had not handled.
  - That is a **repair step**: a later migration that fixes what an earlier one left wrong.
  - It shows that migrations need tests on real old data, not on fresh databases.

**Core Lightning** [V `wallet/db.c`, `wallet/migrations.c` at `v26.12.1`; `STORAGE-PRIOR-ART.md` 2.3]:
- About 290 numbered one-way migrations. **Some are C functions that repair or fill in data**, not schema changes: `fillin_missing_scriptpubkeys`, `migrate_our_funding`, `fillin_missing_channel_id`, `migrate_inflight_last_tx_to_psbt`.
- The refusals: "Refusing to migrate down from version %u to %u", "Refusing to upgrade db … (database-upgrade=false)" and "Refusing to irreversibly upgrade db … in non-final version".
- **What it gets right:** repairs are ordinary numbered steps, run once and recorded, and the operator can refuse an irreversible upgrade from a development build.
- **Where it is weak:** the steps are one-way, and nothing keeps the pre-migration copy. CLN's own docs warn that restoring an old database is dangerous (`STORAGE-PRIOR-ART.md` 2.3), so a bad migration has no clean way back.

### 1.5 Eclair: a versioned codec per channel, and stepping-stone upgrades

[V `ChannelCodecs.scala`; `STORAGE-PRIOR-ART.md` 2.4; `docs/release-notes/eclair-v0.13.1.md`]
- Each channel blob starts with a codec version byte. v0.12.0 had `version0` to `version4`; master reads only version 5, and bytes 0 to 4 map to `pre013FailingCodec`.
- v0.13.1's release notes (PR #3150): "Node operators running a version of `eclair` older than v0.13 must first upgrade to v0.13.0 to migrate their channel data, and then upgrade to the latest version."
- Non-regression fixtures pin the exact bytes of every state type.
- **What it gets right:** old codecs can be deleted, because a named release migrates the data; and the fixtures catch any byte change.
- **The cost:** operators are forced through an intermediate release. That is acceptable for a server, and harder for a phone wallet that may skip releases. Our factories have a bounded life, so a later retirement of an old rule set can use the same stepping stone more gently (deferred, 3.5).

### 1.6 Database migration frameworks

[V Flyway docs, "Flyway schema history table" and "Repair"; Liquibase docs, "DATABASECHANGELOG table"]
- **Flyway** keeps a schema history table (by default `flyway_schema_history`) that "tracks migration checksums and whether or not the migrations were successful". It refuses to run when a migration it already applied has changed (checksum mismatch).
  - Its `repair` command removes failed entries, realigns checksums and marks missing migrations as deleted. It repairs the *history*, not the data.
- **Liquibase** records each applied changeset in `DATABASECHANGELOG` with an MD5 sum "used on each run to ensure no unexpected changes to the changesets".
- **What they get right:** every step is numbered and recorded in the data itself, together with a digest of the step. A step is never run twice, and a changed step is noticed.
- **What does not carry over:** both assume a database an operator can roll back from a backup. For us, an old copy is a hazard (`journal.md` 8.2), so draft 2 avoids needing one: a fix-up only appends records the old release reads (3.3.1).

### 1.7 Games: detect the old save and repair it

[V `minecraft.wiki/w/Data_version`, `minecraft.wiki/w/DataFixerUpper`, `github.com/Mojang/DataFixerUpper`; `lua-api.factorio.com/latest/auxiliary/migrations.html`]
- **Minecraft** stores a `DataVersion` integer in each chunk, in `level.dat` and in other saved files. Its DataFixerUpper library handles "world upgrades and version changes". That the version picks which fixes run at load is our inference [I]; the pages do not say so.
- **Factorio** mods ship scripts in a `migrations` folder, and each save "remembers (by name) which migrations from which mods have been applied". So a fix runs exactly once per save, whenever that save is next loaded, even many releases later.
- **What they get right:**
  - The save carries the version that wrote it, so the loader can recognise "this was written by the buggy version" without guessing.
  - Fixes are named, run once, and recorded in the save.
- **Where the model stops for us:** a game save is owned by one party and can be changed freely. Ours holds signatures, revocation secrets and promises to counterparties. A repair may only change what no counterparty relies on (3.3.1).

### 1.8 What we take

| Idea | From | Where here |
|---|---|---|
| Odd/even for every field and record, in storage as on the wire | BOLT 1, Core's wallet flags | 3.2 (as today) |
| Optional first, compulsory later: a feature is understood before it is relied on | BOLT 9, #962, #1092; soft-fork roll-outs | 3.2 rule 2 |
| The writer's version stored with the data | Bitcoin Core `minversion`, LDK, Minecraft's `DataVersion` | 3.2.1 (version only; no minimum reader number) |
| Repairs keyed on a known footprint from known versions | CLN's C migrations, LND #6551, Core #29124, Factorio | 3.3 |
| A small, named exception to "refuse unknown" | Core's tolerable flags | 3.3 |
| What both sides depend on settled before either relies on it | BIP 339 and BIP 155 before `verack`, BOLT 9 on `init` | 3.4 |
| Old releases run against new data and new against old, in CI | Core's previous-releases tests | 3.6 |

Taken only later, when a case needs them: numbered migrations recorded with a digest (LND, CLN, Flyway, Liquibase), stepping-stone releases (Eclair), and byte-exact fixtures of every saved shape beyond the rule-set vectors we already keep.

---

## 2. Honest gap assessment

Each area is compared with what Bitcoin Core and the Lightning implementations do in the same place. "At" means the same level, "below" means behind them, and "stricter" means we refuse more than they do, on purpose.

| # | Area | Gazpacho today [C] | Level | Gap |
|---|---|---|---|---|
| G1 | **Wire messages** | One odd custom type (52791) carries everything, so a node that does not speak Gazpacho ignores it. Kinds and records follow BOLT 1's odd/even rule, every field is a record, and sizes are exact. The `protocol` bytes `gzf\x01` refuse a format that odd/even cannot express (`messages.md` 3, 4, 4.1, 4.2) | **At** | None in the format. Retirement (compulsory, then assumed) is not written down |
| G2 | **Terms** | Even types are what the member must understand: "Every term that can cost the member money or affect what it signs has an even type". Odd types are for display, and are still covered by the digest and signature (`terms.md` 3, rules 3 and 4) | **Stricter** (on purpose) | A new term changes the outer terms' bytes and digest (D-b03spec-9's cost), so a lobby signal is expensive |
| G3 | **Signing rounds** | A proposal's new even record (52 spare rule 1, 54 the solo tree) is refused by older members before any nonce, so no money moves (`terms.md` test 23, `SOLO-TREE.md` 2) | **At**, but late | The mismatch is found only at the proposal, after join, ready and the lobby's wait. D-b03spec-9 and D-solospec-15 accept this as liveness only. Lightning would refuse at `init` |
| G4 | **Factory rules per factory** | Every factory keeps the rule it was signed under for life. The rule is read from the saved proposal's records, and a factory whose `tree_profile` builder version (1, 2, 3) is above the software's own, or differs from its records, is kept to its exit, it alone (since 2027-01-01; `spec/journal.md` 9.4). Leaf-pair code is kept for saved factories (MT-78) | **At or above**, like a per-channel `channel_type` | There is no registry or retirement policy, and the code grows with every rule set (deferred, 3.5) |
| G5 | **Journal state** | Records are typed `u32` with odd/even: an unknown even type stops the start (`journal.md` 6). But channel and payment records hold raw C structs. Step 1 (#315, open) adds a layout tag and `GZ_ERR_VERSION` / `version_mismatch`, which fails closed. Missing: which program wrote the journal (D-jstep1-8), a minimum reader version, any upgrade step, any repair step | **Below** | The largest gap. Step 1's CI requires an old-tag decoder for each tag change, so a newer build can read an older layout; but nothing detects "written by the buggy 1.3", an older build cannot read a newer layout, and raw structs are not portable (D-jcompact-10). Refusing cleanly is the only downgrade tool |
| G6 | **Penalty data** | The penalty file (`watch.gzp`, format 2) and S3's fields 2, 8 and 10 are what the locked watcher reads; release builds write no penalty file. jwatch (#319) makes a build stopped on `version_mismatch` read them from the journal (#315's D-jstep1-11), penalties only: no exit, no `unlock_by`. Builds before #319 have no such watcher | **Partly, members only**, by accident | Nothing *declares* those fields frozen. A later version could change field 10's meaning under an even field and silently break every older watcher. A host has no locked watcher: stopped this way, its forwarded HTLCs run to expiry (D-jstep1-11's remaining exposure, left to the owner) |
| G7 | **Backups and tower blobs** | Tower plaintexts carry `version` 1, and a reader refuses any other (`watchtower.md` 2.4, 2.6). The guard reads formats 1 to 3. A restore checks the builder version (`journal.md` 9.4) | **At**, like Eclair's codec byte | Blobs live for months on towers the member cannot rewrite, so every later member must read every blob version ever written. Nothing says so, and nothing tests it |
| G8 | **Local API** | `/api/v1`. `api` is `major.minor`, and a minor step only adds. Unknown fields in a request are refused; unknown values in an answer are shown as "unknown state", never as success. The interface is built into the same program (`local-api.md` 6) | **At or above** | None for 1.0 |
| G9 | **Member and host capabilities** | None. `hello` has no fields. The feature bit 449 is for discovery only (`messages.md` 2, `PROTOCOL.md` 8.3). The signer's two halves must run the same build, checked by build id (D-signerspec-9: stricter) | **Below** | Mismatches surface at join (an unknown even `join` record), at ready or at the proposal: always after the person chose the lobby, sometimes after waiting for it to fill. On live links (channel messages, the tower protocol) nothing says what the peer reads, so a new even item stalls a live channel or is skipped by a tower |
| G10 | **Release-to-release testing** | None. There is no tagged release except `prototype-v1`, no saved data from earlier builds, no previous-binaries job, and no wire test between builds | **Below** | Core has done this since 2020. BIP 50 is what it prevents |
| G11 | **Downgrades** | Refused: an unknown even record or field gives `version_mismatch`, nothing is written, and no restore is offered (#315). A stopped member without a key store (every release build) sends penalties only: no exit, and it knows no `unlock_by` deadline (#319). A host runs nothing | **At** for refusing (like LND's and CLN's refusals); **below** for what a stopped node still does | No release states its downgrade floor (LDK does). While snapshots are raw structs, going back one release across a layout change stops the node; a host then has HTLCs in flight and nothing answers a member's revoked commitment |

**In one line each: where we are at Bitcoin and Lightning's level, where below, and where stricter on purpose.**
- **At:** the wire format, rule identity per factory, tower and guard version bytes, the local API, refusing downgrades cleanly.
- **Below:**
  - the journal: no writer version, no minimum reader version, no upgrade or repair path, raw structs;
  - capability negotiation between member and host, and on live channel and tower links;
  - release-to-release tests;
  - a declared frozen format for penalties, and what a stopped node does about exits and deadlines.
- **Stricter on purpose:**
  - money terms must be understood (even);
  - a whole journal stops on one unknown even record;
  - the signer's halves must be the same build;
  - a factory that needs newer software is never half-loaded.

---

## 3. The design: one default rule, a few named exceptions

Think of every running copy of Gazpacho as one node in a network that never upgrades at once: members on phones that skip releases, hosts (LSPs) serving hundreds of members on many releases, towers holding blobs for months, and each wallet's own journal, written by every release it has run. Bitcoin and Lightning keep such a network working with very little machinery: a default that lets old and new software skip what they do not know, a rule for what must never be skipped, and a short list of special cases, each added when a real case needed it. This section does the same.

### 3.1 The network, pair by pair

| Who meets whom | What keeps a version jump safe | New here? |
|---|---|---|
| Member ↔ host, on the wire | Odd/even for every kind, record and term (G1, G2); a factory's rules fixed for its life by the signed proposal (G4); an unknown even record refused before any nonce (G3) | **Two additions:** the lobby says which features it uses, so a mismatch is refused at `join` (3.4); and each side announces what it reads on every `hello`, so neither sends a live channel an even item the other cannot read (3.4.1) |
| A host and its many members on different releases | The same, per lobby and per factory: a host upgrade never changes a live factory's rules, and keeps the code for every rule set a live factory uses; on each link it sends only what that member announced (3.4.1) | The per-link rule is new (3.4.1) |
| Member ↔ tower, the tower on any release | The tower announces exactly the blob versions and kinds its running build acts on; a member counts it for a state only if it acts on everything that state's blob needs, and reads the announcement again at every connection and status check, so a tower that goes back is noticed, its affected states recounted and never re-sent there (3.4.2). Each state's blob form is recorded and every rebuild uses it. The version-1 header and kinds 0 to 2 are frozen (E-1) | **Yes:** one odd record, both ways, and (round 4) one even journal record for the form; no item in the tower's own store |
| Member ↔ its own blobs, years later | A blob version, once released, is read by every later release while a factory written under it can be live (E-2) | Stated, not new code |
| Signer half ↔ signer half | The same build, checked by build id (D-signerspec-9) | No |
| A node ↔ its own journal, after an upgrade | Odd/even records; a `writer` record that names the build that wrote each incarnation (3.2.1); a fix-up when a known release left a known fault (3.3); each release opens every earlier release's data back to its stated upgrade floor (3.2.2) | **Two additions:** the `writer` record now; fix-ups when the first one is needed |
| A node ↔ its own journal, after a downgrade | Going back a release is **not supported** (owner decision Q4: forward only). From WV on (field-by-field snapshots), the previous release can usually still open the data and act the same (3.2 rule 2, tested by DOWN, 3.6): a safety margin for a mixed-version network and an accidental downgrade, not a promise to the person. **Until WV**, and further back at any time: refused cleanly (`version_mismatch`, nothing written, no restore offered). Then a member's locked watcher still sends penalties (E-1, #319), names its earliest deadline and publishes its held exit at it (E-3); a host runs nothing but names its earliest deadline (E-3; owner decision Q4: forward only) | **Three additions:** "understand before use" with its precondition; frozen penalty data (E-1); frozen deadline and exit data (E-3) |
| Every release ↔ the previous ones | Saved data and wire runs from earlier releases, in CI (3.6) | **Yes**, from the first tagged release |

### 3.2 The default rule: understand before use

1. **Odd/even everywhere, as today.** Every message kind, record, term, journal record and field follows BOLT 1: odd may be skipped, even must be understood or the reader stops. Money terms and anything that changes what is signed are even (`terms.md` 3).
2. **Understand before use** [P]. A new even item (a journal record or field, a blob version, a message record, a rule set) is first shipped **read-only**: release N implements every duty the item creates (the exits, penalties, deadlines, counters and signing checks it implies, exactly as the writing release would act on them; parsing it is not enough), and only a later release writes, proposes or requires it. This is how Bitcoin soft forks and Lightning's optional-then-compulsory features roll out. It also leaves a safety margin: a person who upgrades and then goes back one release can usually keep working. That margin is tested (DOWN, 3.6) but not promised: going back a release is not supported (owner decision Q4), and the reason for the rule is the mixed-version network, not downgrades. The DOWN job is the evidence of the margin, not the reasoning. A release may skip the read-only step only:
   - when the item travels on a link and is sent only to a peer that announced it (3.4, 3.4.1, 3.4.2). This covers **the wire item alone** (round 2, A R1-M4, B R1-L3). Whatever the feature stores (a journal record or field, a bundle item, a blob, an item in a tower's store) is its own item under this rule, read-only first. A tower announces exactly what its running build acts on, and a tower going back is caught by the member's re-read (3.4.2; round 4, A R3-M2: the one-release lead is withdrawn). A release that writes such stored state with no earlier release reading it is a **declared downgrade floor** (3.2.2), and DOWN tests it;
   - **for a snapshot layout change before WV.** While channel and payment records hold raw structs (`journal.md` 9.5), release N cannot implement N+1's struct, so every release that changes a layout tag is a **downgrade floor**: the previous release stops on its journal with `version_mismatch`. Until WV, the margin (the previous release still opens the data) holds only for releases that change no layout tag. WV itself is not a floor: it ships its reader one release before its writer, since a release can decode WV's encoding of its own structs (round 3, B R2-M4). What holds meanwhile is E-1 and E-3 (a stopped member still answers revoked states, names its deadline and publishes its held exit; a stopped host names its deadline), and owner decision Q4: releases go forward only, so a host may take a floor release, going back below it is refused, and a fault is fixed by a later release, never by a rollback (this replaces the interim rule D-compat-29);
   - otherwise only by an owner decision for that release, recorded in its notes. Draft 2's open "the release notes state a floor" is removed.
3. **An unknown even journal record type is `version_mismatch`, never corruption** (D-compat-14). Records are sealed, so an unknown type can only come from another build (the argument of D-jstep1-7), and a restore would cost a new epoch and every channel on the restored path.
4. **Never compact what you skipped** [P]. A build that skipped any unknown odd record or field while reading does not compact the journal, so it cannot drop what a newer release wrote. Need: without it, a downgrade followed by a compaction silently loses data a newer release wrote, for example a later odd field that helps a tower restore. It must be built (C1) before any build compacts (`JOURNAL-COMPACTION.md` W2a). Its cost: a downgraded journal grows towards the hard limit (`JOURNAL-COMPACTION.md` 1: about 23,600 payments on a host), so the operator or person is warned from the first skip ("run the newer version again; this one cannot compact"), and again at half the limit.
5. **Odd may go stale** [P]. An odd item is a hint an older build neither reads nor keeps current: after a downgrade it keeps writing without it, and after going forward again the newer release finds its own odd item older than the records around it. So:
   - anything whose staleness is unsafe (a counter, a key or backup index, anything that names a state or a height) is **even**, so an older build refuses the journal rather than advance past it;
   - a release treats its own odd items as stale once a later incarnation was written by another build (by `writer`, 3.2.1; an incarnation without a `writer` counts as another build, round 2), and re-derives or re-sends what they carried, as Lightning does with optional TLVs;
   - the absence of an odd item in batches an older build wrote is normal, never a fault.

#### 3.2.1 The `writer` record [P]

**`0x00040015` `writer`** (Node area, **odd**; free on `main` and every open branch on 2026-12-18; `0x00040018` is `JOURNAL-COMPACTION.md`'s `journal_lineage`, which was `0x00040012` until 2026-12-31: that code is `restore_dated` now).

| Field | Type | Meaning |
|---|---|---|
| 2 | 1 to 32 bytes ASCII | the program's version (`GET /api/v1/version`'s `program`) |
| 4 | 32 | the build id (the id the signer halves compare, D-signerspec-9) |
| 6 | `u64` | the incarnation whose batches it describes (the frame's incarnation, `journal.md` 3); round 1 |

- **Written** in the first batch of **every** incarnation that saves anything, with field 6 that incarnation (it rides in the node's first save, before any send). About 60 bytes per start.
- **Provenance is per incarnation** (round 1, A M4, B M-1): a batch's writer is the `writer` record of its own incarnation. Batches of an incarnation with no `writer` of its own (a build that predates the record, run after a newer one) have **unknown provenance**, and no fix-up runs on them. Draft 2's "newest `writer` at or before" is withdrawn: it attributed a pre-record build's batches, after a downgrade, to the newer build that ran before it.
- **Read** for three things only:
  - the start message on a mismatch names the build that wrote the journal (the newest `writer` the reader passed before it stopped) ("written by Gazpacho 1.4; this is 1.3"), which closes D-jstep1-8;
  - each incarnation's provenance, which a fix-up keys on (3.3);
  - rule 5's staleness of a release's own odd items.
- **Odd**, so a build that predates it skips it and a downgrade is not refused because of it. A journal without one was written before this record existed.
- **Compaction** (`JOURNAL-COMPACTION.md`) first runs every fix-up the compacting build knows, so no known fault is compacted away. It then carries provenance into the checkpoint as records: before each run of carried records it writes a `writer` record naming the build and the **original** incarnation (field 6 below the checkpoint's own incarnation marks a carried run). A record's provenance in a checkpoint is the nearest `writer` before it in its batch. `journal_lineage` is unchanged (B L-3: draft 2's change to it is withdrawn). It also carries every form record (3.4.2) of each channel it keeps, each covering states from its first state to the next (round 5, A R4-M1; round 6, A R5-L1).

**Need:** the owner's own example ("1.4 detects a 1.3 journal and makes adjustments") cannot work unless the journal says which release wrote it, and that must be in journals written **before** the bug is found. So it ships now, before the next signet run, though no fix-up exists yet.

#### 3.2.2 Each release states its two floors (round 1, A M5, B M-3)

Phones skip releases, and a stepping stone forced on a phone holding a live factory strands its exit until the person finds the intermediate release (Eclair's cost, 1.5). So each release's notes state, as LDK's do (1.3):
- **the upgrade floor:** the oldest release whose journal, bundle, held transactions and blobs it opens and acts on. After the first tagged release this floor never rises above a release that could have written a factory or channel still live (its timeout and dying period not passed), and when it rises, a stepping-stone release that converts the data first is named in the notes (owner decision Q5); step 1's `layout-break` label (`JOURNAL-STEP1.md` 3) is no longer allowed from then, and UP (3.6) enforces both;
- **the downgrade floor:** the oldest release that opens its data and acts the same. It is stated as a fact about the safety margin, never as a supported path: going back is not supported (owner decision Q4). Before WV, a release that writes a new layout tag that no earlier release reads is its own floor (no earlier release opens its journal; E-1 and E-3 carry the stopped node); otherwise it is the previous release, under rule 2.

The notes also list, as floors needing an owner decision (round 2): a release that writes stored state of a link-announced feature with no earlier reader (rule 2, A R1-M4); a commitment form whose penalties fail the oldest supported release's `gz_chpf_entry_check`, or an exit form that cannot go into `payouts_held` as signed bytes (E-1, E-3; B R1-L2, B R1-M1); and the first release whose locked watcher answers old leaf states (E-1 (e)), below which a stopped member does not answer them (A R1-M3). A fix-up stays in every release whose upgrade floor is at or below the faulty release, so a phone that skips releases still gets it (A R1-N2).

### 3.3 Exceptions, each with a named need

The default stops the reader on anything even it does not know, and never changes what was written. The exceptions below are the only places that rule bends. Each one is written into the spec section it touches, says why it is needed, and gets two SAFE reviews. There is no separate framework, record or CI check for them: there are four today (E-1, E-2, E-3 and fix-ups).

| Id | Exception | Need | What keeps it safe | State |
|---|---|---|---|---|
| **E-1** | **Frozen penalty data** (round 1: the whole record, A M1, B H-3). (a) The `revocation_in` (S3) record as #315 leaves it (at `e41432e7`, its fields up to 22): fields 2 (channel), 8 (n) and 10 (signed penalties) keep their meaning for ever, and **S3 never gains another even field**, for any purpose; later S3 data is odd and only a hint the watcher can do without. WV (round 2, A R1-M2) re-encodes the channel snapshot **inside field 16**, under a new layout tag, and adds no field to S3; the locked watcher never reads field 16. Round 3 (B R2-M2): WV's field 16 keeps step 1's header, `layout` (8 bytes, the new tag) then `size` (a minimal BigSize) as `journal.md` 9.5 has them, followed by the WV body, so an older reader sees an unknown layout, never corruption. Round 4 (A R3-M1): so does every snapshot field WV re-encodes, payment records' field 6 included; a WV form that cannot keep the header goes in a new even field or record type (`version_mismatch`, rule 3). (b) Field 10's layout carries every later commitment form's penalties fully signed, so an older watcher publishes them without understanding the form. (c) The penalty file's entry layout (`watch.gzp`, format 2) and the CH-19 fixed fields in the tower's channel blob. (d) The tower's state-blob header version 1 and kinds 0 to 2 (`watchtower.md` 2.2); a later required kind or header version goes only to a tower that announces it (3.4.2). (e) Round 2 (A R1-M3): the release that first writes old leaf state responses (`watchtower.md` 2.3) to the journal puts them in a record frozen as (a) is, as fully signed bytes; it ships read-only first (rule 2), and the locked watcher reads it and publishes from it. No record is defined now. An older build may read (a) to (c) and (e) from a journal it otherwise refuses | A member stopped on a newer journal (a downgrade, a restore into an older build) must still answer a revoked host commitment, and a tower on an older release must never acknowledge a state it will not answer. #319's locked watcher does the first; E-1 makes it a promise every later format keeps, with no new required field on S3, and a new penalty-path record only as (e) says | A penalty is published only against a revoked commitment, checked by `gz_chpf_entry_check`, and pays only the member. #319's refusal of an S3 with an unknown even field stays as a backstop, and a later form whose penalties fail the older check is refused and **said** (`penalty_file_short`), never skipped silently. Test (C3): an S3 with an unknown odd field 25 is still answered by the older watcher; one with an unknown even field 24 is refused and said; one whose field 16 holds a real WV-shaped body (the 9.5 header with an unknown tag) is still answered, and so is a journal whose payment record's field 6 holds one (round 4) | Built in effect by #319; the spec sentences, the tower's half (3.4.2) and the downgrade tests are new |
| **E-2** | **Tower and backup blobs read while they can matter.** Every blob version a release has written is read by every later release for as long as a factory written under it can be live (until its timeout and dying period have passed, 1143/1, 1242/1); then the reader may retire with the rule sets that used it (B L-6). This also freezes JR-1's `payouts_held` bytes, which the factory blob carries byte for byte (`watchtower.md` 2.4.1) | Blobs sit for months on towers the member cannot rewrite; a restore must read them | Rule 2 of 3.2: a version is read by one release before any release writes it | A rule in `watchtower.md`; no new code |
| **E-3** | **Frozen deadline and exit data** (round 1; draft 1's X-2, widened to members; A H2, B H-1). (a) `0x00080006` `deadline_summary` (Watch area, **even**, both roles; free on `main` and every open branch on 2026-12-18): field 2 the earliest height at which this node must act (`u32`); 4 the duty (`u8`: 1 a factory's exit or `unlock_by`, 2 an HTLC's expiry less its margin, 3 a penalty or claim window); 6 the scope (32); 8 the channel index (`u32`, for a channel's duty). Written at every start and in every batch that changes the earliest height; the newest wins. Its layout never changes and it never gains an even field. (b) A stopped member also reads `payouts_held` (`0x0007001a`) from the journal it refuses. Round 2 (B R1-M1): the record is frozen as S3 is. It never gains another even field. Every later exit form puts fully signed transactions there, each with its anchor-only child, which an older watcher publishes by their own locks. An exit form that cannot go there is a floor (3.2.2), and one met anyway is refused and said, never skipped. Round 3 (B R2-M3): the newest `payouts_held` of a factory wins, and every later release that supersedes a held exit writes a new `payouts_held`. A factory with any `exit_ended`, whatever its `ended_how`, known or not, is not published. Round 4 (A R3-L2): an unreadable newest `payouts_held` is refused and said, and never falls back to an older one. A later way of retiring a held exit that this cannot express is a floor (3.2.2) | The designer's deadlines bind a stopped node: the factory timeout forces every client to exit before it (1143/1), an HTLC near its deadline must go on chain (1143/16), and under inversion the LSP must exit itself as `nLockTime` approaches (1143/26, 1242/1). Today a stopped member without a key store knows no `unlock_by` and publishes no exit, and a stopped host knows nothing (#319, `journal.md` 5 step 7) | Read only to tell ("act before height h: run the version that wrote this journal") and, for a member, to publish bytes it already held and checked (`gz_xe_held_decode`): the held payouts, the distribution transaction and their anchor-only children at E, as the key-store watcher does from the bundle (W1's payout procedure). Nothing is signed, and nothing is sent to a peer | Proposed, C6 |
| **Fix-ups** | **A known fault from a known release, repaired at start.** A later release recognises a fault a named earlier release wrote, and appends records that correct it. Where the fault would otherwise be refused as corrupt, the matching shape is accepted only for that repair | The owner's example: a release that wrote something wrong, found after people have data written by it. Without a fix-up the only remedy is a restore, which costs a new epoch and every channel on the restored path | The rules in 3.3.1 | None exists. Built when the first fault is found, as plain code in the journal loader, or in the restore reader for blobs (3.3.1, "Blobs") |

#### 3.3.1 The rules for a fix-up

A fix-up is a short function in one list in the journal loader (`fixups[]` [P]), run after the reader and before the engines, whose batch is saved like any other before anything is sent. Its rules are the ones that keep counterparties safe; everything else is ordinary review.

1. **Keyed on provenance and an exact shape.** It runs only on batches of an incarnation whose own `writer` (3.2.1) names a listed release or build (never on unknown provenance), and only when the records match the exact footprint of the fault. A journal that looks wrong but came from another release is refused as it would be without the fix-up. No "this looks wrong, fix it".
2. **Append only, with record types the affected release already reads.** It never edits or removes a byte. So the release that wrote the fault can still open the corrected journal, and no copy before the fix-up is needed.
3. **Never touches what a counterparty relies on.** Secrets, signatures and anything signed, commitment numbers and balances as last signed, channel ids, funding outpoints, payout scripts sent, a factory's rule identity, and evidence are never changed or superseded. If the fault is in any of these, the fix-up only records it and **stops** that factory or channel, and the person, or the host's operator, is told the protocol's remedy: a cooperative close, a new round, a co-signed update, or the unilateral exit from the held bytes. The counterparty holds its own copy; a one-sided edit makes the two disagree, and that is how revoked states get published.
   - **"Stopped"** (round 1, B M-2, A L1) means: no new state and no new HTLC is offered or accepted in it. Everything that protects money keeps running: watching, penalties, tower uploads, exits at their deadlines, HTLC claims, E-3's deadline, and the signatures the named remedy itself needs. HTLCs in flight are failed back where the protocol allows, and otherwise resolved on chain before their deadline.
   - **Why this is not the quarantine D-compat-12 refuses:** a stopped channel was read and understood by this release; its indexes, counters and budget are loaded and counted like any other, so nothing shared can be reused. A quarantine would stop something the release could **not** read, whose use of the shared indexes it cannot know.
4. **Never lowers a counter** (incarnation, key indexes, `payout_high`, `revoked_high`, the guard): it may raise one only when the footprint proves a higher value was already used.
5. **Deterministic and idempotent.** It reads no clock, network or chain (a fix that needs the chain is a follow-up the engines take after start), and after its batch its own footprint no longer matches, so a second start changes nothing.
6. **Said.** It writes one activity entry ("repaired: …") in the same batch.
7. **Tested on real data:** at least one data folder written by the affected release (3.6), run twice, and once after a crash at each byte of its batch.

**Blobs** (round 1, B M-5). Fix-ups may also run on restore input, under the same seven rules, keyed on the blob's writer:
- **Backup and factory blobs** gain the writer's build id: version 2 of their plaintexts (`watchtower.md` 2.4, 2.4.1) adds it after the fixed fields, shipped read-only one release before any release writes it (rule 2). Only the member decrypts them, so the build id tells nobody else anything. Whether this fits "the program version is never sent to any peer" (owner decision Q2) is [UNCLEAR] D-331-2 (section 5). Version-1 blobs have unknown provenance, and no fix-up runs on them.
- **State blobs** carry no build id: the tower decrypts them, and a build id would fingerprint the member (D-compat-8). A tower refuses a second blob under a locator (`different_blob`), so a faulty state blob cannot be replaced. A fault in one is answered by not counting that tower for the affected states (so they fall under `UNPROTECTED_MAX`, `watchtower.md` 7.2) while the member's own watcher and other copies answer.

**Worked case** (the owner's example). 1.4's `fixups[]` has an entry for `{1.3.0, 1.3.1}` and the footprint "a `channel_index` at state 2 with no later `channel_open` of its `channel_id`". At start, 1.4 finds batches written by 1.3.x with that shape, appends the missing state-3 `channel_index`, writes the activity entry, and starts. A 1.3 journal without the footprint, and any 1.2 journal, start untouched. A 1.3 journal moved back to 1.3 still opens.

#### 3.3.2 Not exceptions, recorded so they are not re-proposed without new reasons

- **Per-factory quarantine** (D-compat-12): one unreadable factory would stop only itself. Not taken: the guard, key and payout indexes and the watch budget are shared, and a half-loaded wallet can re-use them.
- **Read-only mode for a newer journal.** Showing a newer journal through an older reader is the misreading the rule prevents. E-1 gives the safety part without it.

### 3.4 The lobby says what it needs

**Need:** today a member and a host whose software cannot complete a factory together find out at the proposal, after join, ready and the lobby's wait (G3, G9; D-solospec-15, D-b03spec-9). After the first public release, members and hosts will run different releases. Lightning settles this at `init`; we settle it at `join`, before any seat exists, without touching the signed terms.

Two odd records and one reason:

| Message | Record | Content |
|---|---|---|
| `terms_offer` (18) | **1** `lobby_needs` (odd) | A bit set: the features added after the first public release that this lobby's attempts will use, set by the host's software from the terms and the tree form it will propose. Whatever ships in the first public release is the baseline and has no bit of its own (owner decision Q2); which features that is, is the milestone plan's to say, not this document's. The cooperative close of a channel's output is not among them: the first milestone has none (`docs/MILESTONE-TEMPORARY.md` MT-13), so when it ships (early leave's cooperative answer, `docs/full-scope/01-early-leave.md` 4.4, which replaces that milestone-only measure) it takes a bit |
| `join` (20) | **15** `caps` (odd) | A bit set: the features this member's software supports |
| `lobby_status` | reason **21** | "This software lacks a feature the lobby needs" |

- **Member:** on each `terms_offer` (sent for each listed open lobby in answer to a `hello`, so also after an upgrade or downgrade), if `lobby_needs` has a bit it does not support, it does not join, or leaves if it had joined, and tells the person, by name, that the app is too old for this lobby.
- **Host:** on `join`, if `caps` lacks a bit in `lobby_needs`, it refuses with reason 21 and creates no seat. A `join` without `caps` is judged against the **pre-list set** only: the features every build already had when C2 ships. It is never taken to have the first public release's baseline. If the lobby uses any feature outside the pre-list set, with a bit or without one, the host refuses with reason 21.
- **Per attempt** (round 1, A L4): the host proposes no attempt that uses a feature missing from the `lobby_needs` it last sent. Adding a bit is a new `terms_offer`, which every member checks again before the next attempt.
- **At signing, unchanged:** an unknown even record in a proposal is still refused before any nonce. The lobby's needs are a preflight, never a substitute.
- **The baseline is inferred only from a received list** (owner decision Q2, round 1: A H1, B M1, A M4). From the first public release on, every release sends its feature list (`join` 15, `hello` 1, `host_caps`, tower record 37) on every occasion this section names, even when it sets no bit. A peer that sent a list has the baseline plus the bits it set. A peer that sent none, or a build from before the first public release, has only the pre-list set, never the baseline. Silence never stands for a feature. A development build that carries C2 before the first public release sends no list (D-331-6).
- **One bit per feature added after the first public release** (owner decision Q2), listed in one table in `messages.md` with the even items it covers: lobby and signing items, channel items (3.4.1) and, in `watchtower.md`, tower items (3.4.2). A PR that adds an even item a peer must understand adds its bit; the reviewers check it, as they check odd/even today.
- These records are **outside the signed terms**, so T1's bytes, the outer digest and every vector stay as they are. They need no signature: BOLT 8 authenticates the host's key, and the checks at signing stand behind them.
- **What it does not fix:** it is built before the first public release, so every public release has it; builds from before it ships skip `lobby_needs` and still fail at the proposal, as today, unless the host has already refused their list-less `join`. No money moves in either case. Its cost (B N3): the Slice 2 signet run's mixed builds get no check at `join`.

#### 3.4.1 Every live link says what it reads (round 1, B H-2)

**Need:** `join` is sent once per seat. Channel messages (kinds 1024 to 1060, `messages.md` 14.1) run on the same connection for the factory's whole life, so a member that upgrades or goes back after joining, or simply stays behind while the host moves on, is unknown to the host. A host on N+1 that adds an even record to `update_add_htlc` or `commitment_signed` (read by N, so rule 2 is met) stalls a live channel with a member still on N−1, whose remedy is a unilateral exit. Lightning answers this with `init` on every connection (1.2); we take the same half we dropped in draft 2.

| Message | Record | Content |
|---|---|---|
| `hello` (16), member → host | **1** `caps` (odd) | The member's bit set, the same bits as `join` record 15 |
| **`host_caps` (17)**, host → member, a new odd kind | **2** `caps` | The host's bit set. Round 2 (A R1-M1): sent once on **every** connection, in answer to the first `hello` on it, whatever that `hello`'s scope and whether the lobby is listed, open or ended, outside the `hello` rate limit (one message per connection), and again on the connection whenever the host's bits change. Round 3 (B R2-L2): on a scope-zero connection it counts under the 4-per-second cap on scope-zero answers (`messages.md` 6.1); a browsing member has no live channel to wait on, and gets it with its next answered `hello`. `terms_offer` is not sent on every connection (`messages.md` 6.1: one per listed open lobby, `lobby_status` alone for an ended one, none for a rate-limited `hello`), so draft 3's `terms_offer` record 3 is released |

- **The rule, both ways:** neither side sends an even kind or record, or proposes a rule, outside the bits the peer last announced on that connection. It uses the older form or does without; where it cannot (a channel whose next step needs the feature), it says so to the person or operator and waits, never sends and hopes.
- A peer that sends no `caps` is judged against the pre-list set (3.4): nothing beyond what every build had when C2 ships, and never the first public release's baseline. So a host sends a list-less member's live channel no even item outside the pre-list set. Where the channel's next step needs more, the rule above applies: it says so and waits, and the deadlines below still bind.
- The host records `caps` from **every** `hello`, rate-limited ones included; the rate limit only withholds the answer.
- **Waiting never overrides a deadline.** A channel that waits for a feature still fails back or goes on chain at its HTLC deadlines (1143/16) and exits before the factory's timeout (1143/1), as any channel does.
- A member keeps the latest `host_caps` per connection; a host the latest `caps` per connection. Both are reset at each connection (a new connection is judged against the pre-list set until its own `hello` or `host_caps` arrives) and never saved as terms; only the `hello` rate limit counts per member key (round 3, B R2-L1).
- `join` record 15 stays: `join` may come on another connection than the `hello` that carried `caps`.

#### 3.4.2 Towers say which blobs they act on (round 1, A H1)

**Need:** a tower decrypts a state blob and acts on it itself, on a release the member neither controls nor sees. It "MUST ignore a kind it does not implement" and publishes nothing from a header "of a version it implements" (`watchtower.md` 2.2, 4.2). So a member that stores `old_state_response` (kind 3, planned) at a 1.0 tower gets an acknowledgement for a state that tower will not answer; a header version 2 would make it drop the whole blob as `bad_record`, ordinary penalties included.

- **Tower record 37 `caps`** (odd, bit set; free in `watchtower.md` 3.4's record space on `main` and every open branch on 2026-12-18), in `tower_terms` (the tower's: the state-blob header versions and kinds it acts on, and the tower message items it reads) and in `tower_terms_request` (the member's: the tower message items it reads, so a newer tower sends an older member nothing even it cannot read). A tower without it is taken as header version 1, kinds 0 to 2 only (E-1 (d)), whatever the first public release's tower acts on; it is counted for no state whose blob needs more. A tower that sends the record names its header versions and kinds explicitly, so the baseline adds nothing to them (round 1, A H1, B M1).
- **A member counts a tower for a state** (`exit.md` CH-20, `watchtower.md` 5 and 7.2) only if that tower announces every header version and kind the state's blob uses. Otherwise it treats the state as refused at that tower: unprotected there, under `UNPROTECTED_MAX`, as `watchtower.md` 3.3 already says of a refused blob.
- **One form per state** (round 3, B R2-H1). The member fixes a state's blob form once, when it first builds the blob, and sends those exact bytes to every tower (`watchtower.md` 2.1: one plaintext per T). It never builds a second form of a state for a tower that announces less. Round 4 (A R3-H1): a channel's form is recorded in an even journal record [P], written when the form changes, with the first state it applies to; with none, the form is header version 1, kinds 0 to 2. Every build of a state's blob (first upload, the status-check rebuild, a lost-data resend, a restore, a new tower) uses the state's recorded form, so the status check still matches after an upgrade and nothing is sent twice under one locator. The record ships read-only first (rule 2) with the first release that can build another form; it is even so that a build that cannot read it stops (`version_mismatch`) instead of rebuilding in its own form. A release keeps the builder of every form a live channel uses, within E-2's bound. Round 5 (A R4-M1): compaction carries every form record of each channel it keeps, as it carries `writer` (3.2.1), and C3t adds it to W2's keep list; no form record is dropped while a state it covers can still be rebuilt. Round 6 (B R5-H1, A R5-M1): a missing record means header version 1, kinds 0 to 2. That is right wherever no record was ever written, including every channel today, which has only that form. A failed `check` stays a lost-data failure exactly as `watchtower.md` 6 says: the tower is not live and every blob of the session is resent, each state blob in its recorded form. A restore with no form record (no journal) builds no state blob for a channel that existed before the restore, as 2.4 already forbids backup blobs for those channels (A R4-L3).
- The tower learns from the member's bits only which message items it reads, never which kinds its blobs hold.
- **Read again, every time** (round 2, A R1-H1, B R1-H1). The member sends `tower_terms_request` at every connection to the tower and with every status check (`watchtower.md` 6), and reads `caps` again. When a header version or kind it relied on is no longer announced, every acknowledged state whose blob needs it is recounted as refused at that tower, as above, and never re-sent there (round 3). The member seeks cover at a tower that announces the item, with the same bytes; where no counting copy remains, `no_live_tower` and CH-20 (b) apply. The person is told ("your tower stopped answering some old states; it may have gone back to an older version"). A rollback is thus found within one status interval (a quarter of the watch interval), the same bound as a tower that lost blobs.
- **The tower announces what it acts on** (round 2; round 3, B R2-M1; round 4, A R3-M2). A tower announces exactly the header versions and kinds its running build acts on; round 2's one-release lead is withdrawn. It keeps no record of what it announced and never refuses to start: a tower that goes back keeps answering everything it implements, and the member's re-read stops counting it only for the states that need the dropped item. The notes of a release that first announces an item warn tower operators that going back below it makes members stop counting the tower for those states.

### 3.5 Factories keep their rules for life (unchanged)

A factory keeps the rules it was signed under for its whole life: the rule is read from the saved, signed proposal (records 52, 54 and 56; `tree_profile` field 10), the signer derives what it signs from the same record (CN-1b), and nothing signed is rebuilt under a newer rule (MT-78). A builder bug in an old rule set is never fixed in place (a rebuild must still equal the held bytes); new factories get a new rule set, and saved ones are handled by 3.3.1 rule 3. Saved proposals of every rule set a live factory can use stay in CI as vectors. This is what lets a host serve members on several releases at once.

### 3.6 Testing release against release

Bitcoin Core runs its previous releases against new data in CI (1.1). We do the same, minimally:
- **Saved data per release.** A scripted regtest run per release (fixed seeds) saves each role's data folder (journal, mark file, guard, penalty file, bundle, a key file under a test passphrase, the tower's blobs) with the state each engine must restore.
- **UP:** HEAD opens every earlier release's folders back to its upgrade floor (3.2.2) and restores exactly that state, with every fix-up applied once. Round 5: after compaction, the status check still matches for a state in a non-default blob form, and no second `store` is sent. Round 6: WT-T8 still passes for a default-form channel (not live, the whole session resent), and a restore with no form record sends no state blob for a pre-restore channel.
- **DOWN** (round 1, A M2): the previous release opens HEAD's folders. Where HEAD is not a downgrade floor, it restores the same engine state and, on regtest, acts the same (penalty, exit, deadline). Where it is, it stops with `version_mismatch`, changes nothing, and E-1 and E-3 hold: a revoked commitment is answered, the held exit is published at E, and the deadline is named. Round 2: a `payouts_held` with an unknown odd field is still published and one with an unknown even field is refused and said; after old leaf state responses ship (E-1 (e)), the locked watcher answers an old leaf state. Round 3: with two `payouts_held` records only the newer is published, and with an `exit_ended` of unknown `ended_how` nothing is published. Round 4: with a newest `payouts_held` holding an unknown even field and an older readable one, nothing is published. The UP and WIRE jobs give no evidence for this direction.
- **WIRE:** the previous release's member against HEAD's host, and the reverse, on regtest: the factory goes live, or the mismatch is refused at `join` with reason 21, never at the proposal. Also a member two releases behind on a live channel with HEAD's host (no even item outside its `caps`, 3.4.1), and HEAD's member with the previous release's tower (no state counted at a tower that does not announce its blob's kinds, 3.4.2). Round 2: HEAD's member with a tower on N+1 that goes back to N, and one that goes back to N−1, each below an announced item (round 4: both announce less, the member recounts, the affected states stop counting there, kind 0 to 2 penalties are still answered, and no second `store` is sent under any acknowledged locator). Round 4: after HEAD's member upgrades into a release that adds a blob form, the status check still matches and no second `store` is sent under any acknowledged locator (also in UP). A member that gets `host_caps` on a connection whose `hello` was rate-limited and named an ended lobby.
- **Where:** on GitHub's runners. UP on the newest folder in PR CI; the rest nightly and on release branches.
- **Now:** only the capture. Each signet-run build's data is saved, because it is the only real old data a fix-up found during the run could be tested on. The CI jobs start with the first tagged release.

---

## 4. What to build, in which order

| # | Piece | Size | Lane | Before the Slice 2 signet run? | Need |
|---|---|---|---|---|---|
| **C1** | The `writer` record (3.2.1) per incarnation, written and read, carried through compaction; the mismatch message names the writing build; an unknown even record type reported as `version_mismatch` (rule 3); no compaction after skipping an unknown odd item, with its warning (rule 4). **A prerequisite of compaction's W2a** (A L2) | S | SAFE | **Yes** | Builds change during the run; a later fix-up can only key on provenance written before the fault is found |
| **C2** | `lobby_needs`, `caps` and reason 21 (3.4); `hello` 1 `caps` and the odd kind 17 `host_caps` with the per-link rule (3.4.1); the bit table, empty until a feature is added after the first public release | M | SAFE | No: before the first public release (owner decision Q2) | Members and hosts will run different releases, on live channels too |
| **C3** | E-1 as spec text in `journal.md`, `storage-encryption.md` and `watchtower.md` (S3 frozen, state-blob header 1 and kinds 0 to 2 frozen), with the three downgrade tests of #319's watcher (odd 25 answered, even 24 refused and said, a real WV-shaped field 16, 9.5 header with an unknown tag, answered; round 4: a payment record's field 6 likewise); E-2 with its bound in `watchtower.md` | S | SAFE | After #319 merges | Turns today's accidental property into a promise |
| **C3t** | Tower record 37 `caps` both ways, and the member's counting rule (3.4.2); round 2: the member's re-read at every connection and status check with its recount; round 3: one form per state, never re-sent, and no tower-side store item or refusal to start; round 4: the even form record, read-only first, and every rebuild in the recorded form; round 5: every form record carried through compaction (W2's keep list), and its test; round 6: the lost-data resend unchanged (WT-T8), and no state blob for a pre-restore channel after a restore with no form record | S | SAFE | **Yes**, before any tower counts for a balance above `UNPROTECTED_MAX` | A tower on an older release must never be counted for a state it will not answer |
| **C4** | Capture each signet-run build's data folders (3.6) | S | FAST (test tools) | **Yes** (capture only) | The first real old data |
| C5 | UP, DOWN and WIRE jobs on GitHub's runners | M | FAST | No: from the first tagged release | Needs releases to compare |
| **C6** | E-3: `deadline_summary` written by both roles; the stopped member's watcher (no key store) also publishes `payouts_held` at E and names its deadline; the stopped host names its deadline. `deadline_summary` is even, so C6 ships in two builds (round 2, A R1-L1, B R1-N3): first one that reads and keeps it, then one that writes it; otherwise the writer is a floor for every older build. `payouts_held` frozen, with the newest-wins and `exit_ended` rules (round 3) and their DOWN tests | S–M | SAFE | **Yes**, before any build changes a layout tag during the run | Until WV a one-release downgrade across a layout change stops the node; the designer's deadlines still bind it |
| — | Version 2 of the backup and factory blob plaintexts with the writer's build id (3.3.1, "Blobs"), read-only first | S | SAFE | No: before the first tagged release | A fix-up on restore input needs provenance written before the fault |
| — | The first fix-up, with `fixups[]` | S each | SAFE | When a fault is found | — |

Field-by-field snapshot encoding (WV, `JOURNAL-COMPACTION.md` 3.3) stays where it is planned: the gate before phones and restores on another device (D-storeprior-5). This note adds three things to it: its fields follow rule 2 of 3.2; the channel snapshot stays inside S3's field 16, under a new layout tag after the 9.5 header (`layout`, `size`), and S3 gains no field (E-1 (a), rounds 2 and 3); every other snapshot field it re-encodes, payment records' field 6 included, keeps the same header (round 4); it ships its reader one release before its writer, so it is not a floor (round 3); and it is the precondition of the safety margin that the previous release still opens the data (3.2 rule 2; a margin, not a promise, owner decision Q4); until it lands, every layout-changing release is a downgrade floor and E-3 carries the stopped node.

---

## 5. Decisions

Tentative, each for review. Ids of draft 1 are kept so register rows still match; withdrawn ones say so.

**Kept or revised**
- `[OPTIONS] D-compat-1 Where the writer's version lives — the incarnation entry is a fixed 65 bytes and D-jstep1-8 added no record — options: (a) widen the incarnation entry (a frame change, refused before unlock by every older build); (b) a Node record written when the build changes; (c) tags only — chose (b), now odd (0x00040015) with two fields, the program version and the build id: no frame change, per-batch provenance for fix-ups, and an older build skips it — revisit if a start needs the version before decryption.`
- `[CRITICAL] D-compat-3 Fix-ups append and never edit — options: (a) rewrite records; (b) append corrective records, of types the affected release already reads — chose (b): the journal stays monotonic, save-before-send is unchanged, and the release that wrote the fault can still open the result, so no pre-repair copy is needed — revisit never. Draft 1's run-time protected-set digest is dropped (see "Dropped"); rule 3 of 3.3.1 is enforced by review and the test on real data.`
- `[CRITICAL] D-compat-4 A fault in signed or counterparty-relied state is fixed by a protocol action, never by a data edit — options: (a) let a fix-up alter a commitment number, balance or held transaction when the footprint is certain; (b) record it, stop the factory or channel, then cooperative close, a new round, a co-signed update or the unilateral exit — chose (b): the counterparty holds its own copy, and a one-sided edit makes the two disagree — revisit never.`
- `[OPTIONS] D-compat-6 Exceptions — options: (a) none; (b) a governed list with its own CI check and approval rule (draft 1, X-1 to X-5); (c) a handful, each written into the spec it touches with its need, under two SAFE reviews — chose (c): E-1, E-2 and the fix-up rules, and from round 1 E-3, because each answers a named case and nothing else does yet — revisit when a fifth exception is proposed.`
- `[OPTIONS] D-compat-7 Where capabilities travel — options: (a) a new even term in the signed terms (changes T1's bytes and digest); (b) odd records outside the signed terms; (c) BOLT 1 init feature bits — chose (b): terms_offer 1 lobby_needs and join 15 caps for the lobby, and (round 1, B H-2) hello 1 caps, and the host's bits on every connection (round 2: the odd kind 17 host_caps, since terms_offer is not sent on every connection), with one bit per feature added after the first public release, whose contents are the baseline, inferred only from a received list (owner decision Q2; round 1, D-331-6): nothing signed changes, older peers skip the records, and live channels are covered as Lightning's init covers them — revisit when the protocol reaches stage C or D of PROTOCOL.md 3.1.`
- `[OPTIONS] D-compat-8 A program version string on the wire — options: send it in join; bits only — chose bits only: a version string fingerprints the person and lets a host discriminate by build — settled by owner decision Q2: the program version is never sent to any peer.`
- `[OPTIONS] D-compat-12 One unreadable factory stops the whole wallet — options: as today; per-factory quarantine — chose as today: shared indexes and budgets. Round 1 (A H2): this also stops every other factory's exits, which E-3 now carries (the held exits and the deadline are read from the refused journal); a fix-up's stop (3.3.1 rule 3) is not a quarantine, since the stopped channel was read — revisit if wallets routinely hold many factories under several rule sets.`
- `[OPTIONS] D-compat-14 An unknown even journal record type is version_mismatch, not corruption — options: corrupt (remedy: restore); version_mismatch — chose version_mismatch: records are sealed, so only another build can write one — revisit never.`
- `[OPTIONS] D-compat-15 Where fix-ups run — options: inside each engine's load; one list in the loader between the reader and the engines — chose one list: one place to read and review, and the engines stay unaware of history — revisit if a fix needs another engine's live state (then it is a follow-up after start).`

**New**
- `[OPTIONS] D-compat-17 Understand before use — options: (a) draft 1's minimum reader format, raised when a feature is first written, with a format table and a CI check; (b) ship each new even item read-only (every duty it creates implemented) one release before any release writes or requires it — chose (b), round 1: "read-only" means acting, tested by DOWN; the only exceptions are items sent only to peers that announced them, and snapshot layout changes before WV, which are downgrade floors (B H-1); draft 2's open release-notes floor is removed, any other floor needs an owner decision (B M-3) — revisit at WV, when the layout exception ends.`
- `[OPTIONS] D-compat-18 Compaction of a journal holding odd items this build does not know — options: copy unknown odd items verbatim; refuse to compact — chose refuse: one flag set by the reader, and nothing a newer release wrote can be lost — revisit if a downgraded host's journal grows too much before it upgrades again.`

**New in round 1**
- `[OPTIONS] D-compat-19 Towers on older releases — options: (a) as draft 2, later releases read older blobs only; (b) the tower announces the blob header versions and kinds it acts on (record 37), and a member counts it for a state only if it acts on all of them; (c) never add a kind or header version — chose (b): kind 3 is already planned, and (c) blocks it while (a) loses a penalty silently — revisit never.`
- `[OPTIONS] D-compat-20 How frozen S3 is — options: (a) draft 2, only fields 2, 8 and 10 frozen, new penalty data odd; (b) the older watcher reads 2, 8 and 10 whatever other even fields S3 holds; (c) S3 gains no even field ever, later forms put signed penalties in field 10, the even-field refusal stays as a backstop and is said — chose (c): (a) lets the watcher skip needed data silently (A M1) and blinds it on any even field (B H-3); (b) trusts that an unknown even field cannot change field 10's meaning, which is exactly what #319 refuses to assume — revisit if a commitment form cannot express its penalty as signed bytes.`
- `[OPTIONS] D-compat-21 What a node stopped on version_mismatch does about deadlines and exits — options: (a) nothing beyond #319 (penalties only, members only); (b) deadline_summary only (draft 1's X-2, both roles); (c) (b) plus the member publishing payouts_held at E from the refused journal; (d) a host watcher too — chose (c) as E-3: the designer's timeouts bind both roles, held payouts are already frozen by E-2 and fully signed, and nothing new is signed; (d) is not taken, as a reading of owner decision Q4 (forward only), which leaves a stopped host with E-3's deadline message. Round 2 (B R1-M1): payouts_held is frozen as S3 is, so the held exit holds any number of releases back — revisit if the owner asks for a host watcher.`
- `[OPTIONS] D-compat-22 writer provenance — options: (a) draft 2, newest writer at or before; (b) per incarnation, unknown provenance runs no fix-up, carried through compaction as writer records; (c) key fix-ups on the lineage set plus footprint — chose (b): (a) misattributes after a downgrade, (c) cannot tell which batches a release wrote — revisit never.`
- `[OPTIONS] D-compat-23 Stale odd items — options: (a) nothing (draft 2); (b) unsafe-if-stale items are even, and a release re-derives its own odd items after another build wrote — chose (b) (A M3, B L-4) — revisit never.`
- `[OPTIONS] D-compat-24 Fix-ups for blobs — options: (a) none, a blob fault always answered by a new version and re-upload; (b) the build id in backup and factory blobs (version 2), none in state blobs — chose (b): restores read old backup blobs for a factory's life, and a state blob's build id would fingerprint the member to its tower — revisit when blob version 2 is built.`

**New in round 2**
- `[OPTIONS] D-compat-25 A tower that goes back — options: (a) the member re-reads the tower's caps at every connection and status check and recounts states whose needed item disappeared, never re-sending them there; (b) the tower records what it announced and refuses to start below it; (c) both; (d) never count a tower for a kind beyond 0 to 2 — chose (a), with a release-note warning to operators; a tower announces exactly what its running build acts on (round 4, A R3-M2: the one-release lead is withdrawn; round 3, B R2-M1; round 2 chose (c)): (a) catches any tower within one status interval and loses only the states that need the dropped item, while (b)'s refusal to start stops every answer, kind 0 to 2 penalties included; (d) gives up kind 3 — revisit never.`
- `[OPTIONS] D-compat-26 How the host's bits reach the member — options: (a) terms_offer record 3 (draft 3); (b) an odd record in lobby_status; (c) a small odd kind 17 host_caps, sent once per connection outside the hello rate limit — chose (c): neither terms_offer nor lobby_status answers every hello, and one message per connection cannot loop — revisit never.`
- `[OPTIONS] D-compat-27 How WV encodes S3 — options: (a) inside field 16 under a new layout tag, which the locked watcher never reads; (b) WV as E-1's one carve-out, with a test — chose (a): it keeps "S3 never gains an even field" without exception, and #319 reads only fields 2, 8 and 10 — revisit if WV needs S3 data outside the snapshot.`
- `[OPTIONS] D-compat-30 Recording each state blob's form (round 4, A R3-H1) — options: (a) a channel's form fixed at open for its life; (b) an even journal record per change of a channel's form, with the first state it applies to, none meaning header version 1 and kinds 0 to 2; (c) an odd field in S3 per state — chose (b): it records the form of every state blob, lets a live channel use a later kind for new states, and a build that cannot read it stops instead of rebuilding in its own form, which (c) would not do (an older build skips an odd field) and S3 may gain no even field; (a) keeps long-lived channels off kind 3 — revisit when the first non-version-1 form is built.`
- `[OPTIONS] D-compat-31 A missing form record (round 5, A R4-M1; round 6, B R5-H1, A R5-M1) — options: (a) compaction carries every form record and none is dropped while a state it covers can be rebuilt, a missing record meaning the default form; (b) (a) plus no re-send on a status-check mismatch for a state with no record; (c) (a) plus a narrowed guard that compares the answer with each other form before resending — chose (a), with R4-L3 closed (a restore with no form record builds no state blob for a pre-restore channel): it closes the compaction path, and `watchtower.md` 6 and WT-T8 stay unchanged. (b), chosen in round 5, is withdrawn: it switched off lost-data repair for every current channel and still left new towers, seeking cover, session resends and restores rebuilding in the default form. What (a) gives: a record is missing only where none was written, so the default form is the state's real form, which holds for every channel today (one form only). It does not guard against a record lost any other way; the record is protected like any other even record (sealed, carried by compaction, `version_mismatch` when unknown) — revisit if a status-check mismatch is ever traced to a state in a non-default form.`
- `[OPTIONS] D-compat-28 Old leaf state responses for a stopped member — options: (a) out of scope, the locked watcher never answers them; (b) the release that first journals them freezes their record as S3, read-only first, read by the locked watcher; (c) define the record now — chose (b): kind 3 is planned and the loss is a liquidity share, silently; (c) would fix a layout before the feature is designed — revisit when old-state responses are designed.`

**Withdrawn** (draft 1's choice no longer made; see "Dropped" for why): D-compat-2 (minimum reader granularity), D-compat-5 (pre-step copy), D-compat-9 (rule-set retirement), D-compat-10 (corpus storage split), D-compat-11 (deleting step 1's reader at a launch cut, settled by owner decision Q1), D-compat-13 (when the minimum reader rises), D-compat-16 (capability retirement). Replaced: D-compat-29 (the interim host rule, by owner decision Q4).

**OWNER DECISIONS (2026-12-18)** (they replace owner questions Q1 to Q5 and the interim rule D-compat-29)
- **Q1. Data written before the first public release.** It stays readable until the first public release; whether to keep that reader (step 1's sparse decoder and layout tags, D-jcompact-10) is decided then. How it stays readable, and what that means for step 1's `layout-break` label, is derived, not the owner's words: [UNCLEAR] D-331-1 below. The fix-up pattern for reading older **release** formats (3.3) is permanent and unaffected.
- **Q2. The program version and capability bits.** The program version is never sent to any peer (D-compat-8). Capability (feature) bits start at the first public release: everything in that release is the baseline and needs no bit; bits exist only for features added after it (3.4, 3.4.1, 3.4.2). The mechanism is built before the first public release (C2). From that release on, every release sends its feature list, and the baseline is inferred only from a received list, never from silence: a peer or tower that sends none has only the pre-list set (3.4), and a tower without record 37 counts only for header version 1, kinds 0 to 2 (E-1 (d), 3.4.2).
- **Q3. No rug.** A release never changes a setting the person chose. New defaults apply only to new factories or to settings never touched (factory terms are already frozen at creation, 3.5). A feature becoming required is announced a fixed time ahead. The notice period is set at the first public release. The user-facing text is `docs/guides/updates.md`; `docs/DESIGN.md` 13 points to it. Security fixes are an open owner question: [OPTIONS] D-331-7 below.
- **Q4. Forward only**, as LND and Core Lightning (1.4, G11). Going back a release is not supported. An older release refuses cleanly to start on newer data it cannot read, with E-3's deadline message: the release that wrote the data (install it or a later one, from `writer` 3.2.1) and by when channels are at risk. Faults are fixed forward, never by a rollback. Where rule 2 lets an older release still read newer data (3.1, 3.2 rule 2, 3.2.2, DOWN), that is a safety margin, not a promise. E-1 and E-3 are unchanged. Accepted cost: a stopped host waits for a fixed release (G11); meanwhile its HTLCs in flight run to expiry and nothing answers a member's revoked commitment on its side, which can cost a channel's balance.
- **Q5. Raising the upgrade floor.** Only through a stepping-stone release that converts the data first, named in the release notes, and never while a factory or channel written in the old format could still be live (3.2.2). The project strives to need this rarely, and keeps old readers and fix-ups longer when that helps the network.

**Decisions of the owner's-answers PR** (round 1; each tentative, for the owner or the coordinator)
- `[UNCLEAR] D-331-1 How pre-release data stays readable (Q1) — the owner said it stays readable until the first public release; the means is not stated — options: (a) every layout change ships its old-tag decoder, and step 1's layout-break label (JOURNAL-STEP1.md 3) is not used before that release; (b) a conversion at start; (c) leave each layout change to an owner decision — chose (a) tentatively: it is what step 1 already supports, and it keeps the decision at the first public release open; JOURNAL-STEP1.md 3 is not edited here and still offers the label, a follow-up aligns it — revisit at the first public release, or if a layout change needs (b).`
- `[UNCLEAR] D-331-2 Build ids stored or exchanged outside the node (Q2) — the owner said the program version is never sent to any peer; version-2 backup and factory blobs carry the build id encrypted to the member, stored at towers, and the signer halves compare build ids (D-signerspec-9) — options: (a) both stay: no peer can read the blob's id, and the signer halves are one person's two processes, not peers; (b) drop the build id from blobs and find fix-up provenance another way — chose (a) tentatively — revisit if the owner reads "never sent" as "never stored at a peer, even encrypted".`
- `[UNCLEAR] D-331-3 The deadline message's release (Q4) — an older release cannot know a later fix release — options: (a) name the release that wrote the data, from writer, "or a later one" (E-3 as written); (b) a new mechanism to learn fix releases — chose (a): no mechanism is added — revisit when C6 is built.`
- D-331-4 (the tower's baseline) is withdrawn in round 1: a tower without record 37 counts only for header version 1, kinds 0 to 2 (A H1, B M1).
- `[UNCLEAR] D-331-5 What "first public release" means — the owner's Q2 and Q1 use it; the specifications call the first milestone "1.0.0" and the full feature set "the real 1.0" (MT-35) — options: (a) the first milestone, the first release people install (signet-only); (b) the real 1.0 — chose (a) tentatively: mixed releases in people's hands start with the first installable release, and that is when bits and readers matter; "first tagged release" here means the same — revisit if the owner meant the real 1.0 (then bits start later, and the baseline grows).`
- `[UNCLEAR] D-331-6 Peers and towers that send no feature list (Q2) — the owner said baseline features need no bit; a peer that sends no list could be a build from before C2 — options: (a) the baseline is inferred only from a received list, a list-less peer gets the pre-list set, a list-less tower header version 1 and kinds 0 to 2, a development build carrying C2 before the first public release sends no list, and a host refuses a list-less join to a lobby using anything outside the pre-list set; (b) silence means the baseline (the round-0 text) — chose (a): (b) lets a tower be counted for states it will not answer (E-1 (d)) and a live channel be sent items its peer cannot read (3.4.1); (a) adds no message, record or bit — revisit at the first public release, when the pre-list set and the baseline are written down.`
- `[OPTIONS] D-331-7 OWNER QUESTION: may a security fix override a setting the person chose, or skip the notice period? (Q3) — the promise as given has no exception, and a chosen tower or server found hostile, a chosen fee setting below the relay floor, or a protocol flaw that needs a feature required at once can each conflict with it — options: (a) never: a fix ships as a refusal and a warning the person acts on; (b) yes, only for a published security fix, stated in the release notes and shown in the wallet; (c) yes for defaults the person never touched, never for chosen settings — tentative reading (b) until the owner answers; the user-facing page states the question and the tentative reading, and nothing is built on it — revisit when the owner answers.`

**Numbers taken** (proposed; free on `main` and every open branch on 2026-12-18): journal record `0x00040015` `writer` (fields 2, 4, 6) and `0x00080006` `deadline_summary`; `hello` record 1; `terms_offer` record 1; message kind 17 `host_caps` (round 2); `join` record 15; `lobby_status` and `round_abort` reason 21; tower record 37 `caps`. Draft 1's `0x00040014` and `0x00040016` stay released; draft 3's `terms_offer` record 3 is released (round 2).

---

## 6. Sources

**Ours** [C], on `main` at `a0e3c239`:
- `spec/journal.md` (2.1, 3, 5, 6, 9, 9.4); `spec/messages.md` (2, 3, 4, 4.1, 4.2, 6.1 to 6.3, 7.9, 14.1); `spec/terms.md` (3, 4.2a, 4.2b, decisions D-b03spec-9, -10); `spec/PROTOCOL.md` (3.1, 8.3); `spec/watchtower.md` (2.2, 2.4, 2.4.1, 2.6, 3.2 to 3.4, 4.2, 5, 7.2); `spec/storage-encryption.md` (8.7.6, 10.1); `spec/local-api.md` 6;
- `docs/design-2026-12/STORAGE-PRIOR-ART.md`, `JOURNAL-COMPACTION.md`, `JOURNAL-STEP1.md`, `SOLO-TREE.md` (2, D-solospec-15); `docs/MILESTONE-TEMPORARY.md` (MT-78); `docs/notes/signer-process.md` (D-signerspec-9);
- PR #315 (journal step 1, D-jstep1-8 to -16) and PR #319 (jwatch), open, read at their heads `e41432e7` and `7f22273c` (round 1; draft 2 read `a5c1db96` and `fd7375d4`); `journal.md` 5 step 7 and 9.5 as #319 and #315 change them.

**Bitcoin Core** [V], at `v29.0` unless stated:
- `src/wallet/walletutil.h`, `src/wallet/walletdb.cpp`, `src/wallet/wallet.cpp`;
- PRs #9662 (wallet flags), #12134 (previous-releases tests), #26601 (the rename), #32977 (wallet version removed), #29124 (derivation-path repair);
- `test/functional/wallet_backwards_compatibility.py`, `test/get_previous_releases.py`, `ci/test/00_setup_env_native_previous_releases.sh`;
- BIPs 50, 144, 155, 159 and 339 (`github.com/bitcoin/bips`).

**Lightning** [V]:
- `lightning/bolts` `01-messaging.md` and `09-features.md`; PRs #824, #962, #1092, #1232, #1242.
- LDK: `lightning/src/util/ser_macros.rs`, `chain/channelmonitor.rs`, `ln/channelmanager.rs`, `ln/channel.rs`; CHANGELOG 0.2.
- LND: `channeldb/db.go`; issue #6548, PR #6551.
- Core Lightning v26.12.1: `wallet/db.c`, `wallet/migrations.c`.
- Eclair: `ChannelCodecs.scala`; `docs/release-notes/eclair-v0.13.1.md` (PR #3150).
- The pinned commits of `STORAGE-PRIOR-ART.md` 9.

**General** [V]:
- Flyway, "Flyway schema history table" and "Repair" (documentation.red-gate.com); Liquibase, "DATABASECHANGELOG table" (docs.liquibase.com);
- minecraft.wiki "Data version" and "DataFixerUpper"; github.com/Mojang/DataFixerUpper;
- Factorio, "Migrations" (lua-api.factorio.com/latest/auxiliary/migrations.html).

**The designer's posts** (1143/1, 1143/16, 1143/26, 1242/1) prescribe nothing about software versions or storage formats, with one exception that supports the default rule: 1242/1 says the `channel_factory_identifier` TLV "would have to be even, as it cannot be safely ignored", with odd messages for negotiation. What they do bind is the deadlines E-3 carries: the timeout "forces all clients to come online before the timeout and exit the mechanism" (1143/1); participants "MUST drop the construction onchain" when an HTLC's remaining time falls under the Decker-Wattenhofer locktime plus margin (1143/16); under inversion the LSP "must initiate the unilateral exit itself" as the `nLockTime` approaches (1143/26, 1242/1). These quotations are as reviews A and B of draft 2 read them first-hand; this note did not re-read the posts. Everything else above is prior art and our own design, not the designer's authority (`SOURCES.md` 1).
