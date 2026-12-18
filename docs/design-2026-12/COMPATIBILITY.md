# Compatibility and versioning across Gazpacho releases

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Design study and specification draft 1, 2026-12-18 (job compat). **Docs only**: nothing here changes code, a record, a rule or a spec in force. Every number it names is a proposal, checked free on `main` and on every open branch on 2026-12-18, to be checked again by the code PR that takes it. **Lane: SAFE** (storage and protocol: the journal, the safety of repairs, and member and host checks before signing). The owner approved putting this in the plan on 2026-12-18.

**What the owner asked for** (2026-12-18), quoted so the design can be held to it: "be careful not to oversimplify, we are an elite cryptography application, there may be times we add special behaviors per version or exceptions to ideas like our app never allowing future schemas it doesn't recognize and any other exotic solutions that break the normal model, but only if we really need them ... someday version 1.4 may need to detect a version 1.3 journal and make adjustments rather than flat out ignore it ... bitcoin and LN are good at forward-looking feature recognition and backwards compatibility by default, are we up to their level?" His example was a game that spots a save written by a buggy old version when it loads, and repairs it on the spot.

**The short answer.**
- On the wire, yes. We use Lightning's own rules: odd and even message kinds and record types, with every field a record.
- On terms and signing, we are stricter than Lightning, on purpose. Anything that can cost money is even, so an unknown one is refused.
- On storage, capability negotiation and release-to-release testing, **no**. The journal has no writer version, no minimum reader version and no upgrade path. Its snapshots are raw C structs. A member and a host on different software first find out at the signing proposal. And nothing tests one release's data against the next.

Section 2 goes area by area. Section 3 is the design that closes the gaps, including the owner's exceptions and repairs. Section 4 gives the build order, and section 5 the decisions.

Marks, as in this folder: **[V]** verified first-hand at the pinned source on 2026-12-17 or 2026-12-18; **[C]** read in our own code or specs on `main` at `a0e3c239`; **[I]** inferred; **[P]** proposed here.

## Contents

1. Prior art
2. Honest gap assessment
3. The design
   - 3.1 The tagged journal format
   - 3.2 Upgrade steps and repair steps
   - 3.3 Named exceptions to "refuse what you don't know"
   - 3.4 Capabilities between member and host software
   - 3.5 Per-factory rules for life, and how that scales
   - 3.6 The compatibility corpus and the release matrix
4. What to build, in which order
5. Decisions
6. Sources

---

## 1. Prior art

The five systems that `STORAGE-PRIOR-ART.md` read at pinned commits (LDK v0.2.9, LND v0.21.8-beta, Core Lightning v26.12.1, Eclair v0.14.9, upstream SuperScalar `50f7fa13`) are cited from it. Bitcoin Core, the BOLTs and the general practice below were read for this note.

### 1.1 Bitcoin Core

**The wallet's minimum version** [V `src/wallet/walletutil.h`, `walletdb.cpp`, `wallet.cpp` at `v29.0`]:
- `enum WalletFeature` numbers each wallet feature by the client version that introduced it (`FEATURE_HD = 130000`, `FEATURE_HD_SPLIT = 139900`, `FEATURE_LATEST = FEATURE_PRE_SPLIT_KEYPOOL = 169900`).
- A wallet stores `minversion`, raised only when a feature that needs it is first used. A load that finds `minversion > FEATURE_LATEST` returns `DBErrors::TOO_NEW`, shown as "Error loading %s: Wallet requires newer version of %s".
- The enum and the version machinery were removed after the legacy wallet, in PR #32977 ("wallet: Remove wallet version and several legacy related functions", merged 2025-08-15, so gone in v30.0). The `"minversion"` key is still defined, and no longer read [V].
- **What it gets right:** the minimum reader version rises only when a feature is used. So most wallets stayed readable by older releases for years.
- **Its limit:** one integer for the whole wallet. It cannot say "only this part needs a newer reader".

**Wallet flags: an explicit, named exception to "refuse unknown"** [V `walletutil.h`, `wallet.cpp`; PR #9662, merged 2018-07-20]:
- The flags are a 64-bit field split in two. The comment reads: "wallet flags in the upper section (> 1 << 31) will lead to not opening the wallet if flag is unknown / unknown wallet flags in the lower section <= (1 << 31) will be tolerated".
- `LoadWalletFlags` logs "Unknown non-tolerable wallet flags found" and returns `TOO_NEW`.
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
- PR #1092 ("remove two unused features, assume four more", merged 2024-05-20) added the `ASSUMED` marker: `option_data_loss_protect`, `option_static_remotekey` and `var_onion_optin` may be relied on without negotiation. PRs #1242 and #1232 later assumed `payment_secret` and `option_channel_type`.
- #1092 also removed `option_anchor_outputs` (bits 20/21) and renamed 22/23 `option_anchors`. The zero-fee-HTLC form came from PR #824, whose body says it "hinders the fee siphoning attack" (lightning-dev, September 2020).

**What it gets right:**
- The receiver decides, per item, whether ignoring it is safe. The writer marks that choice in the number, so an old receiver needs no knowledge of the new feature to make the right call.
- Lightning also has a path to retirement: compulsory, then assumed, then the old code deleted.

**Where it failed:**
- `option_anchor_outputs` shipped, was found to leak value (fee siphoning), and needed a second bit pair and years to retire. The feature bit worked as intended; the feature itself was flawed.
- **Lesson:** negotiation must be able to *withdraw* a feature as well as add one (3.4, X-4).

### 1.3 LDK

[V `STORAGE-PRIOR-ART.md` 2.1; `lightning/src/util/ser_macros.rs`, `chain/channelmonitor.rs`, `ln/channelmanager.rs`, `ln/channel.rs`; CHANGELOG]
- **Every persisted object starts with two numbers:** the version that wrote it and the minimum version that can read it. `read_ver_prefix!` returns `DecodeError::UnknownVersion` when that minimum is above its own.
  - Both are 1 for `ChannelMonitor` and `ChannelManager`, and 4 for `Channel`.
  - Fields are TLV with the odd/even rule.
  - So most additions need no version bump, and the minimum is raised only when old readers would misread.
- **Each release states its downgrade limit.** 0.2's CHANGELOG (2025-12-02): "After upgrading to 0.2, downgrading to versions of LDK prior to 0.0.123 is no longer supported (#2933)."
- **What it gets right:** versions are per object, so one monitor can need a newer reader without the others; and the downgrade limit is stated, not discovered.
- **Where it failed** (`STORAGE-PRIOR-ART.md` 2.1): asynchronous persistence carried a long tail of fund-safety fixes (#3120, #3907, #5787), and archiving once lost a preimage (#3450).
- **Lesson:** a format can be perfectly versioned while the logic that writes it is wrong. Repairs (3.2) exist for that case.

### 1.4 LND and Core Lightning: numbered migrations, refuse what is newer

**LND** [V `channeldb/db.go`; `STORAGE-PRIOR-ART.md` 2.2]:
- `dbVersions` is a numbered list of one-way migrations, run in one bbolt transaction.
- A database newer than the binary is refused: "Refusing to revert from db_version=%d to lower version=%d" (`ErrDBReversion`).
- Optional migrations are chunked and can be re-run.
- **An incident** [V lnd issue #6548, PR #6551, merged 2022-05-19]: after migration 25, `lncli closedchannels` failed with "unable to fetch chan info: unexpected EOF". It was caught on master before v0.15.0. Migrations 26 and 27 were added, and `MigrateHistoricalBalances` "patches" the historical channels migration 25 had not handled.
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
- **The cost:** operators are forced through an intermediate release. That is acceptable for a server, and harder for a phone wallet that may skip releases. Our factories have a bounded life, so 3.5 can use the same stepping stone more gently.

### 1.6 Database migration frameworks

[V Flyway docs, "Flyway schema history table" and "Repair"; Liquibase docs, "DATABASECHANGELOG table"]
- **Flyway** keeps a schema history table (by default `flyway_schema_history`) that "tracks migration checksums and whether or not the migrations were successful". It refuses to run when a migration it already applied has changed (checksum mismatch).
  - Its `repair` command removes failed entries, realigns checksums and marks missing migrations as deleted. It repairs the *history*, not the data.
- **Liquibase** records each applied changeset in `DATABASECHANGELOG` with an MD5 sum "used on each run to ensure no unexpected changes to the changesets".
- **What they get right:** every step is numbered and recorded in the data itself, together with a digest of the step. A step is never run twice, and a changed step is noticed.
- **What does not carry over:** both assume a database an operator can roll back from a backup. For us, an old copy is a hazard (`journal.md` 8.2), so the backup taken before an upgrade needs rules of its own (3.2.5).

### 1.7 Games: detect the old save and repair it

[V `minecraft.wiki/w/Data_version`, `minecraft.wiki/w/DataFixerUpper`, `github.com/Mojang/DataFixerUpper`; `lua-api.factorio.com/latest/auxiliary/migrations.html`]
- **Minecraft** stores a `DataVersion` integer in each chunk, in `level.dat` and in other saved files. Its DataFixerUpper library handles "world upgrades and version changes". That the version picks which fixes run at load is our inference [I]; the pages do not say so.
- **Factorio** mods ship scripts in a `migrations` folder, and each save "remembers (by name) which migrations from which mods have been applied". So a fix runs exactly once per save, whenever that save is next loaded, even many releases later.
- **What they get right:**
  - The save carries the version that wrote it, so the loader can recognise "this was written by the buggy version" without guessing.
  - Fixes are named, run once, and recorded in the save.
- **Where the model stops for us:** a game save is owned by one party and can be changed freely. Ours holds signatures, revocation secrets and promises to counterparties. A repair may only change what no counterparty relies on (3.2.3).

### 1.8 What we take

| Idea | From | Where here |
|---|---|---|
| The writer's version and the minimum reader version, stored with the data; the minimum raised only when a feature is used | Bitcoin Core `minversion`, LDK | 3.1 |
| Odd/even for every field and record, in storage as on the wire | BOLT 1, Core's wallet flags | 3.1 (as today) |
| Numbered one-way steps, recorded with a digest, never run twice | LND, CLN, Flyway, Liquibase | 3.2 |
| Repairs as ordinary numbered steps keyed on a known footprint | CLN's C migrations, LND #6551, Core #29124, Factorio | 3.2 |
| A named, small exception to "refuse unknown" | Core's tolerable flags | 3.3 |
| Capabilities agreed before anything is relied on | BIP 339 and BIP 155 before `verack`, BOLT 9 on `init` | 3.4 |
| A way to retire a feature: compulsory, then assumed, then deleted | BOLTs #962, #1092 | 3.4, 3.5 |
| Stepping-stone releases to drop old formats | Eclair v0.13 | 3.5, 4 |
| Old releases run against new data and new against old, in CI | Core's previous-releases tests | 3.6 |
| Byte-exact fixtures of every saved shape | Eclair's non-regression fixtures | 3.6 |

---

## 2. Honest gap assessment

Each area is compared with what Bitcoin Core and the Lightning implementations do in the same place. "At" means the same level, "below" means behind them, and "stricter" means we refuse more than they do, on purpose.

| # | Area | Gazpacho today [C] | Level | Gap |
|---|---|---|---|---|
| G1 | **Wire messages** | One odd custom type (52791) carries everything, so a node that does not speak Gazpacho ignores it. Kinds and records follow BOLT 1's odd/even rule, every field is a record, and sizes are exact. The `protocol` bytes `gzf\x01` refuse a format that odd/even cannot express (`messages.md` 3, 4, 4.1, 4.2) | **At** | None in the format. Retirement (compulsory, then assumed) is not written down |
| G2 | **Terms** | Even types are what the member must understand: "Every term that can cost the member money or affect what it signs has an even type". Odd types are for display, and are still covered by the digest and signature (`terms.md` 3, rules 3 and 4) | **Stricter** (on purpose) | A new term changes the outer terms' bytes and digest (D-b03spec-9's cost), so a lobby signal is expensive |
| G3 | **Signing rounds** | A proposal's new even record (52 spare rule 1, 54 the solo tree) is refused by older members before any nonce, so no money moves (`terms.md` test 23, `SOLO-TREE.md` 2) | **At**, but late | The mismatch is found only at the proposal, after join, ready and the lobby's wait. D-b03spec-9 and D-solospec-15 accept this as liveness only. Lightning would refuse at `init` |
| G4 | **Factory rules per factory** | Every factory keeps the rule it was signed under for life. The rule is read from the saved proposal's records, and a `tree_profile` builder version (1, 2, 3) above the software's own is refused with "this factory needs newer software". Leaf-pair code is kept for saved factories (MT-78) | **At or above**, like a per-channel `channel_type` | There is no registry or retirement policy, and the code grows with every rule set (3.5) |
| G5 | **Journal state** | Records are typed `u32` with odd/even: an unknown even type stops the start (`journal.md` 6). But channel and payment records hold raw C structs. Step 1 (#315, open) adds a layout tag and `GZ_ERR_VERSION` / `version_mismatch`, which fails closed. Missing: which program wrote the journal (D-jstep1-8), a minimum reader version, any upgrade step, any repair step | **Below** | The largest gap. Nothing can migrate, nothing can detect "written by the buggy 1.3", and raw structs are not portable (D-jcompact-10). Refusing cleanly is the only tool |
| G6 | **Penalty data** | The penalty file (`watch.gzp`, format 2) and S3's fields 2, 8 and 10 are what the locked watcher reads. jwatch (#319) makes a build stopped on `version_mismatch` read them from the journal (owner outcome of D-jstep1-11) | **At**, by accident | Nothing *declares* those fields frozen. A later version could change field 10's meaning under an even field and silently break every older watcher. The host has no watcher and no deadline message yet (D-jstep1-11's outcome asks for one) |
| G7 | **Backups and tower blobs** | Tower plaintexts carry `version` 1, and a reader refuses any other (`watchtower.md` 2.4, 2.6). The guard reads formats 1 to 3. A restore checks the builder version (`journal.md` 9.4) | **At**, like Eclair's codec byte | Blobs live for months on towers the member cannot rewrite, so every later member must read every blob version ever written. Nothing says so, and nothing tests it |
| G8 | **Local API** | `/api/v1`. `api` is `major.minor`, and a minor step only adds. Unknown fields in a request are refused; unknown values in an answer are shown as "unknown state", never as success. The interface is built into the same program (`local-api.md` 6) | **At or above** | None for 1.0 |
| G9 | **Member and host capabilities** | None. `hello` has no fields. The feature bit 449 is for discovery only (`messages.md` 2, `PROTOCOL.md` 8.3). The signer's two halves must run the same build, checked by build id (D-signerspec-9: stricter) | **Below** | Mismatches surface at join (an unknown even `join` record), at ready or at the proposal: always after the person chose the lobby, sometimes after waiting for it to fill |
| G10 | **Release-to-release testing** | None. There is no tagged release except `prototype-v1`, no saved data from earlier builds, no previous-binaries job, and no wire test between builds | **Below** | Core has done this since 2020. BIP 50 is what it prevents |
| G11 | **Downgrades** | Refused: an unknown even record or field gives `version_mismatch`, nothing is written, and no restore is offered (#315). A stopped member's locked watcher sends penalties (#319). Owner outcome of D-jstep1-11: no host watcher; downgrades refused cleanly; a stopped member still sends penalties; a deadline message to the host's operator | **At** (like LND's and CLN's refusals), **above** for members | No release states its downgrade floor (LDK does). The host's deadline message is not designed |

**In one line each: where we are at Bitcoin and Lightning's level, where below, and where stricter on purpose.**
- **At:** the wire format, rule identity per factory, tower and guard version bytes, the local API, refusing downgrades cleanly.
- **Below:**
  - the journal: no writer version, no minimum reader version, no upgrade or repair path, raw structs;
  - capability negotiation between member and host;
  - release-to-release tests;
  - a declared frozen format for penalties.
- **Stricter on purpose:**
  - money terms must be understood (even);
  - a whole journal stops on one unknown even record;
  - the signer's halves must be the same build;
  - a factory that needs newer software is never half-loaded.

---

## 3. The design

### 3.1 The tagged journal format

**Goal:** every journal says which software wrote it and what a reader must know to read it, and no record depends on a compiler's struct layout.

#### 3.1.1 Three levels of version, each with one job

| Level | What it is | Who checks it | When it changes |
|---|---|---|---|
| **Frame** | The header's `format` byte (`journal.md` 2.1, today 1) and the entry framing | Before the passphrase is asked (magic, format, chain) | Only for a change in framing or sealing. A new value is refused by every older build, before unlock. Expected never or almost never |
| **Journal** [P] | `writer` record (3.1.2): the writing program's version and build, the **writer format** and the **minimum reader format** | At start, before any other record is decoded | The minimum reader format is raised only when a record that older readers would misread is first written (Bitcoin Core's rule). The writer format rises with each release that adds a record or field |
| **Record and field** | Record types and TLV field types, odd/even (`journal.md` 6, 9) | Per record, at decode | Every addition. Odd if older readers may skip it, even if they must not |

The journal level is the new one. It turns "an unknown even record stops the start" from a blunt instrument into a precise message: "this journal needs Gazpacho with journal format ≥ N; you have M". It also gives repairs (3.2) the provenance they key on.

#### 3.1.2 The `writer` record [P]

**`0x00040014` `writer`** (Node area, even). It is checked free on `main` and every open branch on 2026-12-18; `0x00040012` is `JOURNAL-COMPACTION.md`'s `journal_lineage`. Fields:

| Field | Type | Meaning |
|---|---|---|
| 2 | `u32` | **writer format**: the journal format this build writes (a single integer, raised by any release that adds a record type or an even field) |
| 4 | `u32` | **minimum reader format**: the lowest journal format that reads everything in this journal correctly |
| 6 | 1 to 32 bytes ASCII | the program's version (`GET /api/v1/version`'s `program`) |
| 8 | 32 | the build id (the same id the signer halves compare, D-signerspec-9) |
| 10 | `u8` | 1 if written by a development build (3.1.6), absent otherwise |

**When it is written:**
- In the journal's first batch.
- In the first batch of the first start of a build whose writer format or build id differs from the newest `writer` record. Such a start already writes its incarnation entry, and the `writer` record rides in the node's first save, before any send.
- In the batch that first writes a record whose minimum reader format is above the journal's current one. The batch holds the record and the raised `writer` together, so the journal is never ahead of its own declaration.

**How it is read:**
- The reader takes the **largest** minimum reader format over all `writer` records (it only ever rises within one file).
- If that is above the build's own format, the start stops with `version_mismatch` (journal step 1's outcome, `journal.md` 5 step 7 as #315 writes it). The message is now exact: "needs journal format N or later; this build reads up to M; the build that wrote it was <program version>".
- Each batch's **provenance** is the newest `writer` record at or before it. Repairs (3.2) key on that.

**Compaction** (W2) writes a new file. Its first batch carries a `writer` record whose minimum reader format is recomputed from the records actually kept, so it may be lower than the old file's. That is the only place the minimum can fall. The lineage (`journal_lineage`) keeps the provenance of every earlier file: per earlier `file_id`, the list of `(writer format, program version, build id)` seen, so a repair keyed on provenance still works after compaction [P].

**Unknown even record types become `version_mismatch` too** [P, D-compat-14]. `journal.md` 6 says an unknown even type "stops the start" without saying how. Records are sealed (AEAD), so an unknown type can only come from another build, never from damage, which is the same argument as D-jstep1-7. So it is `GZ_ERR_VERSION`, never corruption, and no restore is offered.

#### 3.1.3 Odd/even, kept and sharpened

- Record types and fields stay odd/even (`journal.md` 6 and 9; every field a TLV record).
- **New rule [P]:** a new even record type or even field must also raise the minimum reader format *when written*. Odd ones need not.
  - This makes the two mechanisms agree: an older reader never meets an unknown even item without first being told "needs format N".
  - A CI check (`tools/check-journal-formats.py`, 4) holds a table of every record type and even field, with the format that introduced it. A PR that adds one without a table row fails.

#### 3.1.4 No raw structs

- Raw C structs (`gz_che_persist_t`, `gz_pay_persist_t`) are replaced by field-by-field TLV: `JOURNAL-COMPACTION.md` 3.3's WV and 3.2's W2p, already planned, and here a **gate before launch** (3.1.6).
- Step 1's layout tag stays the guard until then: a struct change fails the build or is refused at load, never misread.
- What WV adds to this design: every WV field gets a row in the format table (3.1.3), and its snapshot record carries no version of its own. The `writer` record is the version.

#### 3.1.5 Other files

| File | Version today | Rule [P] |
|---|---|---|
| Key file, guard, mark file, restore marker, start counter, signer file | `format` byte in a clear head (storage 4.5, 10.1 to 10.3; signer `signer.gzs`) | Unchanged. Each reader keeps reading every format ever released (the guard already reads 1 to 3). A new format of a file older builds must read for safety is an exception (3.3) |
| Penalty file `watch.gzp`, bundle `watch.gzw`, claims log `watch.gzl` | Each its own clear head with a `format` byte; the penalty file's is 2 (storage 8.7.6) | The penalty entry's layout is **frozen** (X-1, 3.3). The bundle and the log follow the ordinary rule |
| Tower plaintexts, the folder copy, exports | `version` u8 = 1 (`watchtower.md` 2.4, 2.6) | **Read for ever:** a blob version, once released, is readable by every later member, because blobs outlive the software that wrote them on towers the member cannot rewrite. A new version is written only by a release that has read it for at least one release before (X-1b) |

#### 3.1.6 The pre-launch rule: today's development journals are not legacy

The owner's rule: there is no legacy for today's development journals, which hold only test channels. So the stop-gap step-1 format need not be read for ever. Stated explicitly, with what it implies:

1. **A launch format.**
   - The first release that holds value outside a test network (the real 1.0, or earlier if the owner says so: question Q1) sets **journal format F_L**, the first format every later release reads for ever.
   - Every format before F_L is a **development format**. Its journals carry `writer` field 10 = 1, or no `writer` record at all if written before 3.1.2 is built.
2. **What a launch build does with a development journal.**
   - It refuses it with its own start state, `dev_journal`: not corrupt, nothing written, no restore offered, the person told to finish or exit those factories with the build that wrote them.
   - On a test network only, it may run the locked watcher from the frozen penalty subset (X-1), as `version_mismatch` does today.
3. **Step 1's legacy reader is deleted, not kept.** `JOURNAL-STEP1.md` 8 keeps the sparse decoder, the layout tags, `gen-layout-tags.py` and `check-layout-tags.py` as a "read-only legacy" reader until the owner decides old journals need not open (D-jcompact-10). Under this rule:
   - WV needs **no old-tag decoder and no migration from step 1's format**;
   - those parts are deleted in the PR that makes WV the only writer;
   - D-jcompact-10 closes as "not read after the cut".
4. **Layout changes before launch.**
   - Until launch, a PR that changes a layout tag may take `check-layout-tags.py`'s `layout-break` label under a standing owner decision: "development journals stop with `version_mismatch`; they hold only test channels". This is the decision the label must link.
   - This does not loosen the check. It still fails without the label, and the label still needs the linked decision.
   - Whether the standing decision may be given once for all of development, or must be given per break, is the owner's (Q2).
5. **Signet runs.**
   - A signet run's factories are finished, exited or abandoned with the build that wrote them. A build that cannot read them stops cleanly, and its member's locked watcher still answers revoked commitments.
   - A bug found **mid-run** is the one case where we want a repair before launch. 3.2 is built so a fix build can repair a run's journals live, without waiting for launch (4, C3).
6. **The corpus starts at launch** (3.6). Development corpora exist only to test repairs during development, and are dropped at the cut.
7. **Every other file** (key file, guard, penalty file, tower blob versions): the formats in force at launch are the first ones read for ever. Any earlier format may be dropped at the cut by the same rule.

### 3.2 Upgrade steps and repair steps

Two kinds of numbered step, run at start, between reading the journal and handing its records to the engines.

| | **Upgrade step** `U-n` | **Repair step** `R-k` |
|---|---|---|
| Why | The format moves on: a new encoding (WV), a new index record, a record split in two | A **known bug** left a known footprint in journals written by known builds |
| Keyed on | The journal's writer format being below n | The batch's **provenance** (`writer` records: program version or build id in a stated set) **and** an exact footprint predicate over the records |
| Prior art | LND's and CLN's numbered migrations | CLN's `fillin_*` functions; LND #6551; Core #29124; Factorio's migrations; the owner's "1.4 detects a 1.3 journal" |
| Output | New records appended, or (only inside W2's compaction) old records re-encoded into the new file | New records appended: corrective records that supersede the faulty ones by the engines' ordinary "newest wins" rule |

#### 3.2.1 Where they run

- In the core, as a pure step (`core/compat/` [P]): input the records and the provenance, output one batch.
- Order: after `journal.md` 5 step 7's reader, after the minimum reader check (3.1.2), and before `gz_node_start` hands records to the engines.
- The batch goes through the runner like any other save: saved and confirmed before anything is sent, so save-before-send holds unchanged.
- Upgrade steps that **re-encode** (WV) run only inside W2's compaction, which already writes a new file, keeps the evidence set, and switches files atomically (`JOURNAL-COMPACTION.md` 4.3 to 4.6). Everything else appends.
- **A repair never edits or removes a byte of the journal.**

#### 3.2.2 The `compat_step` record [P]

**`0x00040016` `compat_step`** (Node area, even), checked free 2026-12-18. One per step run, in the step's own batch:

| Field | Type | Meaning |
|---|---|---|
| 2 | `u8` | 1 upgrade, 2 repair |
| 4 | `u32` | the step's number (n or k), never reused |
| 6 | 32 | the step's code digest: SHA-256 of the step's table entry (number, version set, predicate name, the program version that introduced it), as Flyway's and Liquibase's checksums |
| 8 | 32 | **protected-set digest before** (3.2.4) |
| 10 | 32 | **protected-set digest after**; must equal field 8 |
| 12 | `u32` | how many records the step appended |
| 14 | `u64` | the start's `clock_ms` (diagnosis only) |

A step whose `compat_step` exists is never run again in this journal, or in any journal descending from it: the record is carried through compaction, as Factorio's save "remembers which migrations ... have been applied".

#### 3.2.3 Hard rules: what a step may never touch

Each rule has a test that fails if it is broken (3.6, the REPAIR column), and a rule-off mutant.

- **RH-1, append only.** A repair appends one batch. Rewriting happens only in W2's compaction, under its rules, and only for an upgrade step.
- **RH-2, the protected set is never changed.** The protected set is:
  - **secrets:** every revocation secret (CH-19 entries, S3 field 22) and every `local_secret`;
  - **signatures and anything signed:**
    - saved message bytes: proposals, `ready`, `start`, partial signatures, acks, aborts;
    - `exposure`, `round_signed`, `round_completed`;
    - `funding_signed`, `payouts_held`, `commit0`, `signed_other`, `own_commitment`;
    - `exit_sweep`, `fee_child`, `exit_spend` field 21;
    - close records;
    - the terms records;
  - **values the counterparty relies on:** commitment numbers, balances and HTLC sets as last signed, `channel_id`s, funding outpoints and amounts, the payout scripts sent, and the tree's rule identity (records 52, 54 and 56, `tree_profile` field 10);
  - **evidence:** `host_fault`, `round_ended` reasons, the order of `round_started`.
  
  No step changes, removes or supersedes any of these.
- **RH-3, never lower a monotonic value.** The incarnation, `key_epoch` list, `key_index`, the guard counter, `payout_high`, `revoked_high`, the channel index allocator, activity numbers, backup counters, the bundle counter, request ids and the `compat_step` numbers. A repair may **raise** one, and only when the footprint proves that a higher value was already used (for example, a key index used in a handshake but not recorded). Raising never re-uses.
- **RH-4, signed state is fixed by protocol, never by a data edit.** If a bug affected anything signed or relied on by the counterparty, the repair only **records the finding and stops the affected factory or channel** (fail closed: nothing more is signed in it). The fix is then one of the protocol's own actions:
  - the cooperative close, or a new round under correct state;
  - the unilateral exit from the held bytes;
  - a channel update the counterparty co-signs;
  - for a host's own accounting, an ordinary payment.

  The person and, for a host, the operator are told which.
- **RH-5, deterministic.** A step is a pure function of the records and their provenance. It reads no clock, randomness, network or chain. A fix that needs the chain (a coin to re-check, a txid to look up) is a **follow-up action** the engines take after start, not a repair.
- **RH-6, idempotent.** After the step's batch, its predicate is false; the `compat_step` record makes it skip in any case. A test runs every step twice, and once more after a crash at every byte of its batch.
- **RH-7, exact footprint.** A repair is keyed on **both** the provenance set and the predicate. A journal whose records match the predicate but whose provenance is outside the set is **not** repaired: it is refused as it would be without the step (corrupt or `version_mismatch`). Heuristic repair ("this looks wrong, fix it") is forbidden.
- **RH-8, backup first.** The first step of a start is preceded by the pre-step copy (3.2.5).
- **RH-9, tested on real data.** Each repair ships with at least one journal written by an affected build (3.6), and its expected result.
- **RH-10, reviewed as SAFE, and the owner told.** Two reviews and mutants of the step. A repair that touches any Channel (0x0005), Payment (0x0006), Round (0x0002) or Exit (0x0007) record also needs the owner's yes, recorded as a decision.
- **RH-11, said.** Each step writes one activity entry ("repaired: <step's short description>") in the same batch. The local API lists the steps applied (`GET /api/v1/about`, a new field, a minor step).
- **RH-12, files outside the journal are rebuilt, never patched.** The guard, mark file, penalty file, bundle and tower blobs are made again from the journal by their own writers, under their own rules (for example, the penalty file is rebuilt from S3 records). No step edits them. A guard or mark file is never lowered by a rebuild (RH-3).

#### 3.2.4 The protected-set digest: enforcing RH-2 at run time

- Before the step, the core computes a SHA-256 over the protected set: the bytes of every protected record, and every protected field, in journal order, through one table, `compat_protected[]`, that lists per record type which fields are protected.
- After building the step's batch, it recomputes the digest *as the engines will see it*: the newest record of each stream after the batch.
- If the two differ, the step is a bug (`gz_c_bug`): nothing is saved, the node stops (fail closed), and the start reports `compat_step_refused` with the step's number.
- Both digests go in `compat_step` (fields 8 and 10), so a reviewer or support can check them.
- The table itself is CI-checked: every record type in `journal.md` 9 has a row, so a new record cannot be forgotten.

#### 3.2.5 The pre-step copy, and going back

- Before the first step of a start, the program copies the data set to `pre-<step>/` in the data folder: journal, mark file, guard, penalty file, bundle and claims log, each still sealed. It syncs it and records its existence in the step's `compat_step` batch.
- **The copy is not a backup in `journal.md` 8.2's sense, and putting it back is governed:**
  - If the upgraded journal has saved **nothing but the step's own batch** (the mark file's newest entry is the step's), the older build may be run on the copy directly. Nothing happened in between, so nothing is stale.
  - If anything was saved after the step, putting the copy back **is a restore** (new epoch, guard merged as the larger, no pre-restore commitment broadcast). The program says so before it allows it (`local-api.md` `start-as-restore`).
- The copy is kept until the next successful compaction after the step, or 30 days, whichever is later, then removed [P].

This closes the hole that Flyway and CLN leave (1.4, 1.6): a bad migration has a way back. It does not reopen the hazard of old copies, which the restore rules already handle.

#### 3.2.6 The exact detect-and-adjust case the owner named

"Version 1.4 detects a version 1.3 journal and makes adjustments":
- 1.4's table has `R-k` with the provenance set `{1.3.0, 1.3.1}` and a predicate naming the bug's footprint, for example "a `channel_index` at state 2 with no `channel_open` of its `channel_id` in a later batch".
- At start, 1.4 finds batches written by 1.3.x and evaluates the predicate.
- If it holds, R-k appends corrective records (for example, the missing state-3 `channel_index`), checks the protected-set digest, saves `compat_step`, tells the person, and starts.
- A 1.3 journal without the footprint starts untouched, and so does any 1.2 journal, whatever it holds.
- A footprint that touches the protected set gets RH-4 instead: the factory is stopped and the protocol action proposed.

#### 3.2.7 A worked example from our own history

`JOURNAL-STEP1.md` 3, the S3 field 22 check (#315):
- Journals written before step 1 lack field 22, and #315 reads them by "the record lacks the field" (the `js-old-s3-refused` mutant). That is an implicit repair keyed on absence.
- Under this design, it would be an explicit upgrade step: "U-1, provenance below writer format F_s1: S3 without field 22 is accepted, and the secret is taken from the snapshot".
- With its own record, it would be tested by the corpus rather than by a test-mode switch that writes the old shape.
- The secret is protected (RH-2), so the step **appends nothing**. It only declares that the old shape is accepted. That is the right outcome, and the step makes it visible.

### 3.3 Named exceptions to "refuse what you don't know"

The rule stays the rule: an unknown even item stops the reader. The owner asked for exceptions "only if we really need them". This section is that list, and the only place one can be added.

**How an exception is made [P]:**
- It is named `X-n`, gets a row below, and its own spec text where it applies.
- It states what is frozen or tolerated, why the rule would cause harm here, what keeps it safe, and its test.
- It needs two SAFE reviews and the owner's yes.
- It can be withdrawn only by a release that keeps reading it for one more release.
- A CI check (`tools/check-compat-exceptions.py` [P]) refuses code that tolerates an unknown even item unless the code site names an `X-n` that is listed here.

| Id | Exception | Why it is needed | What keeps it safe | Status |
|---|---|---|---|---|
| **X-1** | **Frozen penalty subset.** These bytes keep their meaning for ever, from launch: S3's fields 2 (channel), 8 (n) and 10 (signed penalties); the penalty file's entry layout (`watch.gzp`, format 2, storage 8.7.6); and the CH-19 fixed fields as the tower's channel blob carries them (`watchtower.md` 2.4). An older reader may read them **from a journal it otherwise refuses**. A later release may add fields to S3 only as odd, or put new penalty data in a **new record type**. It may never change what 2, 8 or 10 mean, and never make a penalty readable only through an even field | A member stopped on a newer journal (a downgrade, a restore into an older build, a build that cannot read a layout) still answers a revoked host commitment. This is what jwatch (#319) already does; X-1 makes it a promise every later format keeps | The subset is a penalty: published only against a revoked commitment, checked by `gz_chpf_entry_check` before use, and it moves money only to the member. The reader refuses an S3 with an even field it does not know (as #319 does), so a change that breaks X-1 fails closed rather than being misread | Proposed. Built in effect by #319; the declaration, its CI check and a corpus test are new |
| **X-1b** | **Tower and backup blobs read for ever.** Every blob version a release has written is read by every later release | Blobs live on towers the member cannot rewrite; a restore years later must read them | A version is written only by a release that has read it for one release before. Each version keeps its own corpus entry | Proposed |
| **X-2** | **The host's deadline summary** [P]. A small even record, `0x00080006` `deadline_summary` (Watch area, checked free 2026-12-18), frozen like X-1 and read by every release from launch even from a journal it refuses. Fields: 2 the earliest height at which the host must act (an HTLC's expiry less its margin, `host_force_by`, a penalty window), 4 what kind of duty it is (u8), 6 the scope or channel. It is written whenever that height changes, in the batch that changes it | D-jstep1-11's owner outcome: a host stopped on `version_mismatch` has no watcher, but its operator gets a deadline message. The stopped host cannot read the records that hold its deadlines, so the deadline must sit in a record it can read | It is read only to *tell* the operator ("act before height h: run the version that wrote this journal"). Nothing is signed or sent from it | Proposed; it is the design of the outcome's "deadline message" |
| **X-3** | **Known-bug footprints accepted for repair.** A reader that would refuse a record as corrupt (an order rule of `journal.md` 3.4 or 9.2 broken, for example) accepts it **only** when its batch's provenance and the exact shape match a listed repair step R-k, and hands it to R-k | Without it, a bug that wrote a "corrupt" journal can be fixed only by a restore, which costs a new epoch and every channel on the restored path (CN-9). That is the outcome the owner's game example avoids | RH-7: provenance and exact footprint, never heuristics. The record is sealed, so it can only come from that build. The repair's protected-set digest must hold | Framework proposed; no instance yet |
| **X-4** | **Known-bad peer builds** (reserved, not built). A release may carry a short list of peer software (by capability set, 3.4) known to have a safety bug, and refuse to join or host with it | Lightning had to withdraw `option_anchor_outputs` (1.2). We may one day need to stop a member build that, say, mis-checks a proposal, without waiting for every peer to upgrade | Only by capability bits (3.4), never by a version string, since strings can lie and bits are what the peer claims to implement. Only to refuse **before** anything is signed (at join). Each entry needs the owner's yes | Reserved; build only when first needed |
| **X-5** | **Unknown odd items carried through compaction.** An older build's compaction copies unknown odd fields and odd records verbatim. A build never compacts a journal whose writer format is above its own | Without it, a downgraded build that compacts would silently drop data a newer build wrote "optionally". That is fine for a display name and not fine for, say, a later odd field that helps a tower restore | Copying bytes it does not understand is safe because compaction re-seals but does not reinterpret. Refusing to compact a newer journal removes the case entirely, at the cost of growth while downgraded | Proposed; a rule for W2 |

**Considered and not taken**, recorded so they are not re-proposed without new reasons:
- **Per-factory quarantine.** An unknown even record in one factory's records would stop that factory only, and the rest of the wallet would run. Rejected for now (D-compat-12): the guard, key indexes, payout indexes and the watch budget are shared across factories, and a half-loaded wallet can re-use them. Revisit if wallets hold many factories and a single unreadable one is common.
- **Read-only mode for a newer journal.** The older build would show balances and exit, but not sign. Rejected: showing a newer journal's state through an older reader is exactly the misreading the rule prevents. X-1's watcher and X-2's message give the safety part without it.

### 3.4 Capabilities between member and host software

**Goal:** a member and a host that cannot complete a factory together find out at `join`, before any seat exists, and before anything is signed. That closes G3 and G9, and D-solospec-15's and D-b03spec-9's "fails at the proposal", **without** touching the terms' bytes or digest.

#### 3.4.1 The bits

- **Pairs, BOLT 9's semantics:** the even bit means "I require this of you", the odd bit "I support it".
- One table, `spec/capabilities.md` [P], with a row per bit giving what it means, the even records and fields it covers, and the release that introduced it.

| Bits | Name | Covers (the even items an older peer would refuse) |
|---|---|---|
| 0/1 | `design2_ready_payout` | `ready` record 64 (`payout_script`) |
| 2/3 | `spare_rule_1` | `round_propose` record 52 |
| 4/5 | `solo_tree` | `round_propose` record 54 (and 56 later) |
| 6/7 | `host_reserve` | `join` record 10, `accept_channel` record 34 |
| 8/9 | `invitations` | `join` record 9, `join_answer` (kind 36), terms type 38 |
| 10/11 | `coop_close` | kinds 518 to 522 |
| 12/13 | `ext_payments` | Slice 5's payment records and messages |
| 14 to 63 | free | |

- **The rule that keeps the table honest:** a new even record, kind or term that a peer must understand gets a bit in the same PR. CI checks it (`tools/check-caps.py` [P]: every even record or kind added after the baseline names a bit).
- The baseline (everything before the table exists) needs no bit. A peer that sends no capabilities is treated as having exactly the baseline.

#### 3.4.2 Where they travel [P]

| Message | Record | Odd, so | Content |
|---|---|---|---|
| `hello` (16) | **1** `caps` | an older host skips it | The member's bits |
| `join` (20) | **15** `caps` | an older host skips it | The member's bits again: `join` may come on another connection than the `hello` that carried them |
| `terms_offer` (18) | **1** `host_caps` | an older member skips it | The host's bits |
| `terms_offer` (18) | **3** `lobby_needs` | an older member skips it | The bits **this lobby's attempts will use**, set by the host's software from the terms and the tree form it proposes |
| `lobby_status` | reason **21** | — | "This software lacks a capability the lobby needs" (generic layer-2 reason, next free; checked 2026-12-18) |

These records are **outside the signed terms**, so the outer terms digest, T1's bytes and every vector are unchanged (the cost that D-b03spec-9 and D-solospec-15 avoided). They are not evidence and need no signature: BOLT 8 authenticates the connection to the pinned host key, and the checks at signing stay in force behind them.

#### 3.4.3 Who checks what, and when

1. **Member, on `terms_offer`, before `join`:**
   - if `lobby_needs` has a bit it does not support, or the host lacks a bit the member requires, the member does not join;
   - it tells the person which side needs newer software, by name ("this lobby uses the solo tree; this app is too old" or "this host is too old for your settings").
2. **Host, on `join`:**
   - if the member's `caps` lack a bit in `lobby_needs`, it refuses with reason 21 and creates no seat;
   - a member that sends no `caps` (older software) is judged on the baseline alone.
3. **On every later `hello`** (the member may have upgraded or downgraded): both sides check again. A seat that no longer fits is unreadied (member) or refused at the next `ready` (host), always before the proposal.
4. **At signing, unchanged:** an unknown even record in a proposal is still refused before any nonce.
   - Capabilities are a **preflight**, never a substitute for the even-record rule (defence in depth).
   - A host that lies in `lobby_needs` wastes a lobby, exactly as today, and gets nothing signed.

**Other links:**
- **Tower:** `tower_terms` gains the same odd `caps` record, for blob versions and penalty kinds (X-1b). The tower is a blind store, so this matters only for features it acts on (new trigger kinds).
- **Signer halves:** the same build id stays the rule (stricter, D-signerspec-9).
- **Local API:** unchanged (`/api/v1`, `major.minor`).
- **No program version string on the wire by default** (D-compat-8): bits only. A version string helps support but fingerprints the person, and a host could discriminate by it. The `writer` record keeps the version locally for support.

#### 3.4.4 Retiring a bit

Lightning's path, from 1.2:
1. **Optional.** The odd bit is sent.
2. **Required by new lobbies.** The host's software sets the even bit in `lobby_needs` for every new lobby.
3. **Assumed.** A release declares the bit assumed. Peers without it are below the floor and are refused at join with reason 21. The bit stays reserved for ever, never reused.
4. **Code for the absence deleted.** Only if no live factory can need it (3.5).

### 3.5 Per-factory rules for life, and how that scales

**What stays:**
- A factory keeps the rules it was signed under for its whole life.
- The rule is read from the saved, signed proposal (records 52, 54 and 56) and checked against the held bytes, and `tree_profile` field 10 names it (`SOLO-TREE.md` 2; `journal.md` 9.4).
- The signer derives what it signs (for example, the commitment's nSequence) from the same saved record (CN-1b).
- Nothing already signed is rebuilt under a newer rule (MT-78).

This is above Lightning's per-channel `channel_type`: the rule is in the bytes the counterparty signed, so no flag can drift from it.

**How it scales [P]:**

1. **A rule-set registry.** `spec/rule-sets.md` gets one row per rule set (today 1 INTERIM and rule 0, 2 rule 1, 3 the solo tree). Each row gives:
   - the records that select it, and its builder version;
   - the first release that proposes it, and the last;
   - its status: proposing, held only, or retired;
   - its vectors;
   - the capability bit that covers it.
2. **One module per rule set.** The builder, the checks, the exit plan and the signer's derivations sit behind one table per rule set (`gz_ruleset_t` [P]), chosen by the saved records.
   - New work adds a module and never edits an old one.
   - A bug in an old module is a **repair** (3.2) if it touched only local data, or an **RH-4 protocol action** if it touched what was signed.
3. **A builder bug in an old rule set never "fixes" its builder in place.** A rebuild must still equal the held bytes, or every saved factory of that set would be refused.
   - The fix is a new rule set for new factories.
   - The saved factories are handled under RH-4: their held bytes are what was signed, and the exit engine acts on those.
   - If the held bytes themselves are unsafe, the remedy is the cooperative close or an exit, never a rebuild.
4. **Retirement is bounded in time.** Unlike a Lightning channel, a factory has a bounded life: its lifetime, its wind-down, then the exit window and the channels' penalty watch until their outputs are spent and buried.
   - A rule set that stopped being proposed at release R can be retired once that bound has passed for any factory proposed under R.
   - Eclair's stepping stone, made gentler:
     - release R′ **warns**, in status, for any live factory on a set due for retirement ("close or exit before <date>");
     - release R″ refuses to start with such a factory: "this factory needs Gazpacho R′; finish it there". That is a start state like `dev_journal`, writing nothing, with the locked watcher running from X-1.
   - Each retirement needs the owner's yes (Q4).
5. **Frozen vectors per rule set.** Saved proposals, and the exact bytes of every tree they rebuild to, stay in CI for as long as the set is held. That is Eclair's non-regression fixtures, per rule set.

Expected cost: about three rule sets held at once in steady state (the one proposed, the previous one, and the one being retired). Each new rule set costs one module and one vector set.

### 3.6 The compatibility corpus and the release matrix

**The corpus [P].** For each release, and from 4's step C4 for development builds too, scripted regtest scenarios (`tools/compat-capture.py`, deterministic seeds) save a data folder per role and scenario. The scenarios:
- a member and a host with a live factory;
- open channels with revoked states;
- payments in flight;
- an exit under way;
- a restore;
- the tower's stored blobs;
- for repairs, the affected build's own data.

Each saved folder holds:
- the data set: journal, mark file, guard, penalty file, bundle, claims log, a key file under a fixed test passphrase, and the tower's blobs;
- the wire transcript of the scenario;
- `expect.json`, with a digest per engine of what it must restore (balances, commitment numbers, `revoked_high`, penalty counts, rule sets, activity count), the protected-set digest, and the expected start state.

Small corpora go in the repository (a budget of 5 MB per release). Larger ones are release assets, with their SHA-256 pinned in the repository.

**The matrix:**

| Column | What runs | Must hold |
|---|---|---|
| **UP** | Every corpus entry opened by HEAD | The expected start state; engine digests equal `expect.json` (after the listed steps); every step's `compat_step` written once; a second start changes nothing; protected-set digest unchanged |
| **DOWN** | HEAD's corpus opened by the previous two releases' binaries | `version_mismatch` (or `dev_journal`), files byte-identical apart from the incarnation entry; the member's locked watcher reads X-1 and, on regtest, answers a revoked commitment; a host reports X-2's deadline |
| **WIRE** | The previous two releases' member against HEAD's host, and the reverse, on regtest | The lobby forms and the factory goes live, or the mismatch is refused at join with reason 21. **Never** at the proposal, and never with a partial signature sent |
| **REPAIR** | Each R-k on its affected build's data | Applies once, idempotent, crash-safe at every byte of its batch; protected-set digest unchanged; rule-off mutants killed |
| **BLOBS** | Every tower and backup blob version ever written, restored by HEAD | Restores exactly (X-1b) |
| **RULES** | Every held rule set's saved proposals rebuilt by HEAD | Byte-identical trees and payouts |

**Where it runs:** on GitHub's runners (heavy runs are not made on the build server).
- PR CI runs UP and RULES on the newest corpus only (fast).
- The merge queue adds REPAIR and BLOBS.
- Nightly, and on every release branch, the full matrix with the downloaded previous binaries, as Core's `get_previous_releases.py`.

---

## 4. What to build, in which order

Sizes are rough: **S** about a day's PR (under 300 lines with tests); **M** two to four days; **L** a week or more.

| # | Piece | Size | Lane | Before the Slice 2 signet run? | Why then |
|---|---|---|---|---|---|
| **C0** | This note reviewed; numbers kept reserved (`0x00040014`, `0x00040016`, `0x00080006`, `hello` 1, `join` 15, `terms_offer` 1 and 3, reason 21); `spec/capabilities.md`, `spec/rule-sets.md` and the X-list as spec text | S | SAFE | **Yes** | Cheap, and stops parallel branches taking these numbers |
| **C1** | The `writer` record (3.1.2), written and read; the start message names the writing build; unknown even record types reported as `version_mismatch` (D-compat-14) | S | SAFE | **Yes** | A signet run is where builds change mid-run; without provenance, no later repair can key on "written by build X" (closes D-jstep1-8) |
| **C2** | Capabilities at `hello`, `join` and `terms_offer`; reason 21; the CI check that every new even item has a bit | M | SAFE | **Yes** | Members and the host will run different builds during the run; mismatches must fail at join, not at the proposal (closes D-solospec-15, D-b03spec-9) |
| **C3** | The step framework in the core: the `compat_step` record, the table, the protected-set digest and its table with its CI check, the pre-step copy, `compat_step_refused`, the activity entry; **zero steps** | M | SAFE | **Yes** (framework only) | So a bug found mid-run can ship as a repair in a fix build instead of a restore |
| **C4** | Corpus capture (`tools/compat-capture.py`) and UP/REPAIR harness; capture each signet-run build's data as development corpus | M | FAST (test tools) | **Yes** (capture); the matrix runs later | The run's builds are the first real old data we will have |
| **C5** | X-1's declaration with its CI check (S3 fields 2/8/10 and the penalty entry frozen) and a DOWN test of jwatch's reading | S | SAFE | Yes if #319 has merged; otherwise right after | Turns today's accidental property into a promise |
| **C6** | X-2 `deadline_summary` and the host's deadline message on `version_mismatch` | S–M | SAFE | Preferably yes | The owner's D-jstep1-11 outcome; a host on signet with forwarded HTLCs is the case |
| C7 | WV (field-by-field TLV snapshots) and W2p, already planned (`JOURNAL-COMPACTION.md` 3.2, 3.3), each with its rows in the format table (3.1.3); step 1's legacy reader deleted (3.1.6) | L | SAFE | No: after W2 | Gate before launch, phones and restores on another device |
| C8 | `journal-format` table and `check-journal-formats.py` (3.1.3), the minimum-reader rule enforced | S | SAFE | No; with C7 | Needs WV's fields to mean anything |
| C9 | The launch cut: `dev_journal` start state, F_L fixed, development formats dropped (3.1.6) | S | SAFE | No: at launch | The owner's pre-launch rule |
| C10 | The full matrix (DOWN, WIRE, BLOBS, RULES) on GitHub's runners with previous binaries | M–L | FAST | No: from the first tagged release | Needs releases to compare |
| C11 | Rule-set modules (`gz_ruleset_t`) and the retirement procedure | M | SAFE | No: when the solo tree's code lands (solo-6) or before rule set 1 is retired | Pays off when the second retirement comes |
| C12 | X-4, known-bad peer builds | S | SAFE | No: only when first needed | Reserved |

**Before the Slice 2 signet run:** C0 to C4 (about S + S + M + M + M: roughly two weeks of one builder, or one week in parallel, since C1/C3 and C2 touch different code), plus C5 and C6 if their prerequisites have merged. None of these is on the run's critical path for money: C1 and C2 cut wasted lobbies and give provenance; C3 turns a mid-run bug from "restore and lose the channels" into "ship a repair".

**Later:** C7 to C9 before launch (C7 is already the gate before phones), C10 from the first tagged release, C11 and C12 when needed.

**What the pre-launch rule removes from the plan:** an old-tag decoder for step 1's sparse snapshots, a migration from step 1's format into WV, and keeping the layout-tag generator after WV. That is roughly two thirds of step 1's code, which `JOURNAL-STEP1.md` 8 said would otherwise be kept as legacy (D-compat-11).

---

## 5. Decisions

Tentative, each for review. **Owner questions** are listed after them.

- `[OPTIONS] D-compat-1 Where the writer's version lives — journal.md 3.1's incarnation entry is a fixed 65 bytes and D-jstep1-8 added no record — options: (a) widen the incarnation entry (a frame format change, refused by every older build before unlock); (b) an even Node record written when the build changes (0x00040014 writer); (c) nothing, tags only — chose (b): it costs no frame change, is sealed like every record, gives per-batch provenance for repairs, and survives compaction through the lineage — revisit if a start needs the version before decryption (then a clear hint in the header, never trusted).`
- `[OPTIONS] D-compat-2 Granularity of the minimum reader version — options: (a) per journal (Bitcoin Core's minversion); (b) per object (LDK); (c) per journal plus per-field odd/even, with per-object version bytes only on objects that leave the journal (tower blobs, exports, files) — chose (c): the journal is read whole and refused whole today, so a per-record minimum buys nothing until per-factory quarantine (D-compat-12) exists, while objects outside the journal are read by other code and other builds — revisit with D-compat-12.`
- `[CRITICAL] D-compat-3 Repairs append and never edit; a protected-set digest is checked at run time — options: (a) rewrite records in place at compaction; (b) append superseding records, with a run-time digest over secrets, signatures, signed bytes and counterparty-relied values that must be equal before and after — chose (b): the journal stays monotonic, crash safety and save-before-send are the runner's as for any batch, and RH-2 is enforced by a check rather than review alone — revisit never for the protected set; the append-only rule yields only inside W2's compaction, for upgrade steps.`
- `[CRITICAL] D-compat-4 A bug in signed or counterparty-relied state is fixed by a protocol action, never by a data edit (RH-4) — options: (a) allow a repair to alter a commitment number, balance or held transaction when the footprint is certain; (b) record and stop the factory or channel, then cooperative close, a new round, a co-signed update or the unilateral exit — chose (b): the counterparty holds its own copy, and a one-sided edit makes the two disagree, which is how revoked-state publication and penalties happen — revisit never.`
- `[OPTIONS] D-compat-5 The copy before a step, and going back — options: (a) no copy (CLN, LND); (b) a sealed copy treated as any backup (a restore); (c) a sealed copy that the older build may run directly only while nothing but the step's batch was saved after it, and otherwise as a restore — chose (c): a bad step has a way back without the cost of a new epoch, and an old copy is never treated as current once anything happened after it — revisit if copies of large host journals strain disk (then a copy only of the last checkpoint and tail).`
- `[OPTIONS] D-compat-6 The exceptions list — options: (a) no exceptions ("refuse what you don't know" everywhere); (b) exceptions where needed, case by case in code; (c) a closed, named list (X-1 frozen penalty subset, X-1b blobs read for ever, X-2 the host's deadline summary, X-3 known-bug footprints, X-4 known-bad peer builds reserved, X-5 unknown odd items kept through compaction), each reviewed and enforced by a CI check at its code sites — chose (c), as the owner asked ("only if we really need them") — revisit at each proposed addition.`
- `[OPTIONS] D-compat-7 Where member and host capabilities travel — options: (a) a new even term in the signed outer terms (changes T1's bytes and digest, D-b03spec-9's objection); (b) odd records in hello, join and terms_offer, outside the signed terms; (c) BOLT 1 init feature bits (visible to every Lightning peer, and a bLIP-range number per capability) — chose (b): nothing signed changes, older peers skip the records, and a mismatch fails at join; the signing-time even-record rule stays behind it — revisit when the protocol reaches stage C or D of PROTOCOL.md 3.1, where init bits become natural.`
- `[UNCLEAR] D-compat-8 A program version string on the wire — options: (a) send it in hello (support, diagnostics); (b) bits only — chose (b): a version string fingerprints the person and lets a host discriminate by build, and bits carry everything a decision needs; the writer record keeps the version locally — revisit if support needs it (owner question Q3).`
- `[OPTIONS] D-compat-9 Retiring an old rule set — options: (a) never (code grows for ever); (b) Eclair's stepping stone (a named release must be run first); (c) bounded by the factory's life: warn in R′, refuse to start with such a factory in R″, each retirement approved by the owner — chose (c): factories, unlike channels, have a bounded life, so the stepping stone is rarely felt — revisit with laddering, whose rotations may keep a person in factories continuously.`
- `[OPTIONS] D-compat-10 Where the corpus is kept — options: all in the repository; all as release assets; small in the repository (5 MB a release) and large as assets pinned by SHA-256 — chose the split — revisit if the repository grows past the owner's limit.`
- `[DEVIATION] D-compat-11 Step 1's sparse decoder, layout tags and their CI check are deleted at the launch cut, not kept as a read-only legacy reader — JOURNAL-STEP1.md 8 and D-jcompact-10 keep them until the owner decides — options: keep as legacy; delete when WV becomes the only writer, under the owner's pre-launch rule (2026-12-18: no legacy for today's development journals) — chose delete: the rule is the owner's decision that D-jcompact-10 waited for; launch builds refuse development journals with dev_journal, and the locked watcher still reads X-1 on test networks — revisit if the owner wants signet journals carried into launch (Q1).`
- `[OPTIONS] D-compat-12 One unreadable factory stops the whole wallet — options: (a) as today: the whole journal is refused; (b) per-factory quarantine (the rest runs) — chose (a): the guard, key and payout indexes and the watch budget are shared, and a half-loaded wallet can re-use them — revisit if wallets routinely hold many factories under several rule sets.`
- `[OPTIONS] D-compat-13 When the minimum reader version rises — options: (a) at every release (LND's and CLN's whole-database numbering); (b) only when a feature that older readers would misread is first written (Bitcoin Core's minversion), with each release's notes stating its downgrade floor (LDK) — chose (b) — revisit if a feature must be written by default from its first release (then one release that reads it before any release writes it, as for X-1b).`
- `[OPTIONS] D-compat-14 An unknown even record type in the journal is a version mismatch, not corruption — journal.md 6 says only that it stops the start — options: corrupt (remedy: restore); version_mismatch (no restore) — chose version_mismatch: records are sealed, so an unknown type comes only from another build (D-jstep1-7's argument), and a restore would cost a new epoch and every channel on the restored path — revisit never.`
- `[OPTIONS] D-compat-15 Where steps run — options: (a) inside each engine's load; (b) one core step between the reader and the engines, with one table — chose (b): one place to audit, one protected-set check, one record per step, and the engines stay unaware of history — revisit if an engine needs a step that depends on another engine's live state (then the step becomes a follow-up action, RH-5).`
- `[OPTIONS] D-compat-16 Capability retirement — options: keep every bit for ever as optional; BOLT #1092's path: optional, required by new lobbies, assumed (below the floor, refused at join), then code deleted only when no live factory needs it — chose the latter — revisit with the first retirement.`

**Owner questions:**
- **Q1.** What is "launch" for the pre-launch rule: the real 1.0's first release, the first mainnet build, or the first public signet release? Development journals written before it are refused by launch builds (3.1.6).
- **Q2.** May one standing decision cover every `layout-break` before launch ("development journals stop with `version_mismatch`"), or must each break be approved?
- **Q3.** May the wallet ever send its program version to a host (D-compat-8)? Recommended: no.
- **Q4.** For rule-set retirement (3.5): the minimum warning time between R′ and R″, and whether the owner approves each retirement.
- **Q5.** Do you approve the exception list X-1 to X-5 and the rule that a new exception needs two SAFE reviews and your yes (D-compat-6)?
- **Q6.** Should a repair that touches a Channel, Payment, Round or Exit record need your yes each time (RH-10), or only two SAFE reviews?

**Numbers taken (proposed, checked free on `main` and every open branch on 2026-12-18):**
- journal records `0x00040014` `writer`, `0x00040016` `compat_step` and `0x00080006` `deadline_summary`;
- message records: `hello` record 1, `join` record 15, `terms_offer` records 1 and 3;
- `lobby_status` and `round_abort` reason 21.

---

## 6. Sources

**Ours** [C], on `main` at `a0e3c239`:
- `spec/journal.md` (2.1, 3, 5, 6, 9, 9.4); `spec/messages.md` (2, 3, 4, 4.1, 4.2, 6.1 to 6.3, 7.9); `spec/terms.md` (3, 4.2a, 4.2b, decisions D-b03spec-9, -10); `spec/PROTOCOL.md` (3.1, 8.3); `spec/watchtower.md` (2.4, 2.6); `spec/storage-encryption.md` (8.7.6, 10.1); `spec/local-api.md` 6;
- `docs/design-2026-12/STORAGE-PRIOR-ART.md`, `JOURNAL-COMPACTION.md`, `JOURNAL-STEP1.md`, `SOLO-TREE.md` (2, D-solospec-15); `docs/MILESTONE-TEMPORARY.md` (MT-78); `docs/notes/signer-process.md` (D-signerspec-9);
- PR #315 (journal step 1, D-jstep1-8 to -16) and PR #319 (jwatch), open, read at their heads `a5c1db96` and `fd7375d4`.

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

**The designer's posts** (1143/1, 1143/16, 1143/26, 1242/1) prescribe nothing about software versions or storage formats. Everything above is prior art and our own design, not the designer's authority (`SOURCES.md` 1).
