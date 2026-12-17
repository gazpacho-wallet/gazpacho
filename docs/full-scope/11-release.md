# 11. Release requirements for the full product

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Gazpacho has never shipped a binary. Every program refuses the main network in code, and only the owner can change that. This file gathers what has to be true before a public release and before the owner turns on the main network: an outside audit (what first, and when), reproducible builds, signed releases with more than one signer, a dependency inventory, account and review hygiene, the constants still open for the main network, the diagnostic-mode launch note, a disclosure process, and one checklist per milestone. Most of the pieces already exist as drafts: release engineering in draft PR #40 (`spec/release.md` draft 3, not merged), the supply-chain rows SC-1 to SC-12 in `docs/design-2026-12/THREAT-MODEL-2.md` section 9, `docs/design-2026-12/ROADMAP.md` sections 5 and 6, and the launch note in `spec/diagnostics.md`. The owner set the frame on 2026-12-07: the supply chain is **release hygiene** owed before public release and the main network, **not part of the trust model**. On 2026-12-09 the owner said the real 1.0 is all the features. So the gate before the main network (section 5.3) includes every feature this folder puts in the real 1.0. **The current build is a milestone, not the product**: an advanceless timeout tree with one member per leaf and the inversion is, in substance, the designer's first version, the one he called "lousy … just laddered timeout trees" (1143/29), without in-factory liquidity. It ships as a 0.x milestone and is never presented as full SuperScalar (section 10). After the independent check of 2026-12-10 this file also adds one release requirement (its M4): the **watch interval must be disclosed**, and a **default tower** offered, because the designer promises far less online time than our member needs. Nothing here moves coins. Lane: **SAFE** for the network switch and anything in the release build's code; FAST for documents and settings checks.

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

A wallet that people trust with money must be checkable from the outside, not only correct. Four questions decide that:

1. **Is the design and code right?** Outside eyes on the parts that hold keys and money: an audit.
2. **Is the binary the code?** Anyone can rebuild the release and get the same bytes: reproducible builds.
3. **Is the binary from the project?** Independent people sign it: signed releases with a quorum.
4. **Can one stolen account ship theft?** Not if no single account controls the repository, the upstream import and the build server, and every merge needs a second human: account hygiene.

Then two decisions that only the owner makes: when the main network is switched on, and how problems are reported and paid for.

**Who gains.** Members gain software they can verify without trusting the people who wrote it, which matches the protocol's own promise: "every user is verifying everything on chain" (owner, 2026-12-07). Hosts gain the same for the host program, which holds their capital. The project gains a record that outsiders can check.

## 2. The designer's version

The designer writes about the protocol, not about how software is released. He is **silent** on audits, reproducible builds, release signing, dependency pinning and disclosure. One principle of his carries over: protection against a misbehaving host must not be left to the host. In his words, the member's protection "***is protection against the LSP misbehaving***, and thus should really not be handled by the LSP ... we cannot trust the LSP to implement it correctly!" (Delving 1242/2, section Deposit Insurance Coverage Management) [V]. A host that also ships the member's wallet is in the same position: the member must be able to check the wallet without trusting its maker. That is the reason for sections 4 to 6 of this file [I].

**How often a member must be online.** The designer promises that a client need "come online at least once in the lifetime of the factory" (1143/3) [V: as read by the independent check, 1143/3 line 8]. Our member must run, or have a tower run for it, at least once per **watch interval**, W − B − A − M = 121 blocks (about 20 hours) on signet with W = 144 (`spec/exit.md` 4.4), because the channel's revoked host commitments must be answered (penalty, O-1). That is far stricter than the designer's promise, and it is a property of every Poon-Dryja channel, not of the tree. The tower is the only way to meet the designer's promise: a member whose tower holds its penalties may be away for the factory's life and is still paid at E (design 2). Gate G19 below makes this a release requirement.

**What the current build is.** "The initial SuperScalar was lousy --- it was just laddered timeout trees, without the Decker-Wattenhofer" (1143/29) [V]. The current scope (advanceless trees, K = 1, no sales) is close to that first version, with the inversion added. It is a sound, safe milestone; the real 1.0 adds the features of this folder.

## 3. Where Gazpacho stands today

**The network switch** [V, at `main` 9814e522]:
- `docs/SLICES.md` rule 3: "The slice programs refuse to start on mainnet."
- `program/options.c` refuses `--network mainnet` (and `bitcoin`) first, before any other check, with exit code 2.
- The program's broadcast and package paths (`program/pchain.c`) refuse again if the network is not a test network ("never reached: options.c refuses mainnet"); so does the chain watcher (`ports/chain/chainw.c`), and the local API lists the main network as `"available": false, "reason": "switched_off_in_release"` (`program/api.c`).
- A zeroed network setting never means the main network (`ports/chain/include/gazpacho/chain.h`).
- The member key path has a network step `net'` with values 1 (testnet4) and 2 (signet) only (`spec/messages.md` 2): **no main-network value exists**.
- `docs/design-2026-12/ROADMAP.md` 5 item 3: "The programs refuse mainnet today ... Only the owner decides when that changes."

**The audit.** Owner decision 6 (2026-12-03): "independent verification once design 2 lands" (owner decisions record). `THREAT-MODEL-2.md` SC-5: "No independent audit"; defence "An outside audit: signer boundary, import, storage crypto, release pipeline (the restore-rule review is B-26, a protocol item)"; status NOT PLANNED; deadline "before release (the audit: before a public signet binary)"; severity High. B-26 (an outside review of the restore rules R1 to R8, EXP-2) has deadline "before Slice 2". `docs/PLAN.md` "Steps towards real funds": design fixes, **legal advice before anyone hosts on the main network**, an outside audit, a capped beta [V].

**Release engineering (draft PR #40, `release-engineering-baseline`, opened 2026-11-13).** `spec/release.md` draft 3: an official candidate names one commit and one signed annotated tag `vMAJOR.MINOR.PATCH` or `-rcN`; inputs acquired and hash-checked first, then built offline; an OCI image pinned by digest plus one dated Debian or Ubuntu snapshot first, "Guix is the longer-term bootstrappability target"; OpenSSL and libcurl from hash-pinned source, statically linked, glibc dynamic; two isolated builds must give identical unsigned archives and executables; a state machine "source approved -> built -> verified -> signed -> uploaded as draft -> final download verified -> published by release manager" with **abandoned** and **withdrawn**; `SHA256SUMS.asc` with detached **OpenPGP** signatures from the release manager and at least one independent reproducing builder; signer names, key custody and repository settings left to the owner. Its own description: "No reproducibility implementation, source-static linkage, hardened production profile, packaging/signing code, key ceremony, public release or security audit is delivered." It observed (read-only, 2026-11-14): private vulnerability reporting enabled; immutable releases disabled; no tag rulesets; 12 required checks [V: `gh pr view 40`; `git show origin/release-engineering-baseline:spec/release.md`; the settings themselves U, not re-read].

**Signatures in use.** `tools/minisign-verify.py` verifies a **minisign** signature; it is used by `tools/verify-libsodium.sh` to check libsodium's own release signature. It verifies a dependency; it does not sign anything of ours [V].

**Dependencies** [V: `core/superscalar/IMPORT.md`, root `CMakeLists.txt`; PR #40's `docs/release/dependencies.md`, dated 2026-11-14]:

| Input | Pin today | Check today | Open |
|---|---|---|---|
| SuperScalar imported files (`core/superscalar/`) | Commit `50f7fa13` (imported 2026-11-15), per-file SHA-256 | `tools/check-import.sh`, against hashes in this repository | UP-5: the check trusts its own table; upstream is owned by the same account (SC-1). Design 2's upstream PR #508 is an open draft (UP-2). PR #40's inventory still names the older pin `e6573950` [V] |
| secp256k1-zkp | Commit `6152622613fd…`, fetched at configure time by commit | None beyond git | SC-10: retained archive with SHA-256 |
| libsodium | 1.0.22, SHA-256 pinned | Upstream minisign signature, `tools/verify-libsodium.sh` | Production flags (PR #40) |
| utf8proc | 2.12.0, SHA-256 pinned | Hash | — |
| llhttp | Vendored v9.4.3, per-file hashes | `tools/check-llhttp.sh` | — |
| OpenSSL libcrypto, libcurl | System packages | None | SC-7: build from hashed source |
| Compilers, CMake, CI actions | Ubuntu packages; actions pinned to full commits | Partly | RE3b lock (PR #40) |

**Accounts and reviews.** `THREAT-MODEL-2.md` 9, SC-1 (Critical): one GitHub account is sole admin of the repository, author of every commit, owner of upstream SuperScalar, and holds a token on the build server; `main` requires CI checks but no approving review and no signed commits; status NOT PLANNED, deadline before release. SC-2 to SC-12 cover reproducibility, tags, commit signing, the audit, system libraries, advisories, `docs/VERIFY.md`, secp's archive, the build server's bitcoind and CI hardening; **none has a check today** [V].

**Disclosure.** `SECURITY.md`: report privately through GitHub's "Report a vulnerability"; report imported-file problems upstream as well; "There is no bounty." `CONTRIBUTING.md`: C11, no warnings, memory checkers, imported files unchanged, every safety rule with a test and a rule-removed run that must fail [V].

**The diagnostic-mode launch note.** Owner, 2026-12-08, 5:03 pm ET: "diagnostic mode ON by default everywhere during development; LAUNCH NOTE: flip the default to OFF for mainnet release builds." `spec/diagnostics.md` carries it: one build setting `GZ_DIAG_DEFAULT_ON`; `gzp_diag_default_on(network)` "returns 0 for mainnet whatever the option" (DG-T20, built); DG-T12 "fails a configure that accepts mainnet with the default on"; redacted exports on the main network to be re-decided (DG-D6) [V].

**Main-network constants still open** (`spec/exit.md` 4.3; open points 17 and 21) [V]:

| Constant | Signet | Main network | State |
|---|---|---|---|
| B, burial depth | 3 | proposed 6 | Open |
| A, confirmation allowance per transaction | 6 [measured] | — | Open, "Measured by S2" |
| M_safe | 6 | — | Open |
| M_spike, fee-spike allowance | 6 | proposed 144 | Open |
| M_host | 8 | — | Open |
| W, the member's revocation window | 144 minimum | proposed at least 2,016 | Open point 21 |
| `WARN_LEAD` | 36 | proposed 432 | Proposed |
| `OPEN_MARGIN` | 36 | proposed 144 | Proposed |
| `HOST_SILENT_OFFER`, `HOST_SILENT_WD` | 1,008; 36 | 1,008; 36 proposed | Proposed |
| F, the member's funding deadline | 36 | — | Open |
| `FORCE_NOTICE_LEAD` (open PR #205) | 144 | — | Owner, "the owner's row to come" |

"Every value except S_spare ... is **proposed, owner to confirm**" (`exit.md` 4.3). Open point 17: set "From signet and regtest measurements, before any mainnet build".

**Other "before the main network" items already written down** [V]: compact block filters as the default private light mode, and reconsidering a version-3 funding (`docs/SLICES.md`); a separate signer process "before 1.0.0" (owner, 2026-11-26) [1.0.0 then meant the first release; see `ROADMAP-1.0.md` 6.1] (`docs/SLICES.md`, "Key exposure, next steps"); `THREAT-MODEL-2.md`'s planning gaps marked "before mainnet" (Z-6, B-15, B-27, HO-3, HO-4, HO-5, HO-9, HO-10, HO-16, T-5, T-7, DV-4, DV-16, LN-1).

**What the audit would look at, by size** [V: line counts of non-test `.c` and `.h` files at `main` 9814e522]: `signer/` 1,814; `core/tree` 4,810; `core/signing` 5,164; `core/exit` 3,127; `core/superscalar` (imported) 16,023; `ports/storage` 18,839 (journal and storage crypto); `wallet` 4,358.

## 4. Transactions and who signs each

**No on-chain transaction.** Release work moves no coins. What is signed instead:

| Artefact | Content | Signers | When |
|---|---|---|---|
| Release tag `vX.Y.Z` or `-rcN` | Annotated tag on one commit on `main` | Release manager's key, held off the build server (SC-4) | At source approval (`release.md` 1) |
| `SHA256SUMS` | Hashes of every artefact | Release manager plus at least one independent builder who reproduced the bytes (`release.md` 3, 5.1) | Before upload as draft |
| Builder attestations | "I built commit C with recipe R and got these hashes" | Each independent builder | After each reproduction |
| Withdrawal advisory | Which version, why, what to do | Release manager plus one other signer [P] | On withdrawal (`release.md` 5.3) |
| Network-switch record | "The main network is enabled in version X" | The owner [P] | Once, at the switch (section 5.3) |

## 5. States and paths

### 5.1 A release candidate (from `release.md` 5)

| Path | Trigger | Who acts | End state | Worst loss, member | Worst loss, project |
|---|---|---|---|---|---|
| RL-1 Normal | Release manager approves a commit and tag | Builders, signers, manager | Published | 0 | 0 |
| RL-2 Builds differ | Two builders' bytes differ | Builders | Abandoned; version retired; the cause fixed | 0 | A version number |
| RL-3 Quorum missing | An independent signer does not reproduce or sign | Manager waits | Stays as draft; never published below quorum | 0 | Time |
| RL-4 A required check fails or is missing for the exact commit | CI | Manager | Abandoned | 0 | Time |
| RL-5 Upload interrupted | Network | Uploader | Retry with the same bytes only | 0 | 0 |
| RL-6 Bug found after publication | Report | Manager, owner | Withdrawn with an advisory; a new version; the tag never moved | Depends on the bug (section 8); signet coins only until the switch | Reputation |
| RL-7 Signing key compromised | Report or detection | Owner | Key revoked; affected releases withdrawn; new key announced on a separate channel; an old key's cross-signature alone does not authenticate the new one (`release.md` 5.1) | Only if a member installed a forged build | Re-sign everything still supported |
| RL-8 Account taken over | SC-1 | Owner | Repository frozen; releases checked against independent builders' attestations | As RL-7 | Severe until SC-1 is closed |

### 5.2 The network switch [P]

| State | Meaning | Who moves it |
|---|---|---|
| S-0 Test networks only | Today. Every refusal in section 3 in force | — |
| S-1 Gate met | Every item of 5.3 checked, each with evidence | The coordinator prepares; the owner reads |
| S-2 Switch built | One build-time constant, off by default, enables the main network in one release branch; the key path's main-network value is fixed; every other refusal reads that constant; tests prove each refusal still fires with it off | A SAFE PR, two reviews |
| S-3 Capped main network | A published release with the switch on and hard caps in code (per member, per factory, per host) [P, from `PLAN.md` "a capped beta"] | **The owner only** |
| S-4 Caps raised | A later release raises or removes caps | **The owner only** |
| S-back Switch off | A withdrawal turns the main network off again in a new release; running programs keep watching and exiting existing factories but join none | The owner, or the release manager in an emergency [P] |

**Failure paths.** A test build that accepts the main network: DG-T12-style configure checks fail the build. A configuration file that names the main network in a build without the switch: refused at start, as today. The switch on with diagnostic mode defaulting on: refused at configure (DG-T12). A restore of a main-network wallet into a test-network build: refused by the key path's network step.

### 5.3 The "real 1.0" gate: what must be true before the owner flips the main network [P]

Every line needs evidence a second person can check. The owner flips nothing until all are true.

| # | Condition | Evidence |
|---|---|---|
| G1 | **Every feature of the real 1.0 is built and has graduated on signet**, as scoped in this folder's index: early leave, K > 1 liquidity sales, rotation and laddering, the member cap at 64, wider Lightning, discovery by direct query and Nostr, notices, and the wake-up interface on the host's side; **the one timed leaf layer only if it was built** (`03-timed-levels.md` TLV-1: after K > 1 sales, and only if signet shows stock running out between rotations); a phone client only if the owner revises Q16 (a), desktop first; covenant interfaces and the discovery overlay are not in it. Each with its signet milestone | Each file's section 11 milestone passed; funds log shows every coin recovered |
| G2 | Design 2 in the code for every factory that can hold a balance; no INTERIM tree can be made | `check-zero-balance-gate`; the #508 re-import or Gazpacho's own payout builder (`exit.md` 1.2), reviewed outside this operator (UP-2) |
| G3 | **Outside audit done**, phases A and B (section 10), no open High or Critical finding, each finding a test | The auditor's report; each finding's test flipping to pass (SC-5) |
| G4 | No provisional piece left: every SAFE piece fully reviewed (two reviews, mutants of its lines) | Workflow rule of 2026-12-08; the register shows none open |
| G5 | `THREAT-MODEL-2.md`: every row with deadline "before mainnet", "before balances" or "before release" closed or accepted by the owner in writing | The gap list empty or signed off |
| G6 | Main-network constants set from measurements (section 3's table), copied into the release, never loosened for a live factory | A measurement note per constant; vectors |
| G7 | Separate signer process (`SLICES.md`) | `check-signer-boundary` plus a process-separation test |
| G8 | Compact block filters as the default private light mode; the comparing chain backend for the rest (`SLICES.md`) | Their slice tests |
| G9 | Diagnostic default OFF in main-network release builds; redacted exports re-decided (DG-D6) | DG-T11 output for the release build; DG-T12; the owner's DG-D6 answer |
| G10 | Reproducible: two independent builders, on separately controlled infrastructure, get identical bytes for the candidate | Their signed attestations (SC-2) |
| G11 | Signed: tag and `SHA256SUMS` by the quorum; trusted fingerprints published on a channel separate from the downloads | `docs/VERIFY.md` followed end to end by a second person (SC-3, SC-9) |
| G12 | Accounts: SC-1 and SC-4 closed (separate unprivileged build identity, admin off the build server, required review by a different human, signed commits, code owners on `core/superscalar/` and the import tools) | A scheduled read-only CI job that fails if the branch rules weaken (SC-1 check) |
| G13 | Dependencies: every input hash-pinned and retained, OpenSSL and libcurl from source (SC-7, SC-10), advisories monitored (SC-8), the upstream import checked against an independent fetch (UP-5) | RE3a manifest; the SC-8 report |
| G14 | Disclosure process published (section 8) and a bounty decision taken by the owner | `SECURITY.md` |
| G15 | Legal advice on running and publishing host software (`PLAN.md`, "Steps towards real funds") | The owner's note that it was taken |
| G16 | A public tower and member backups as approved (owner, 2026-12-06 and 2026-12-07) | Their milestones |
| G17 | Signet soak: at least one host ladder through three full rotations at 0.1 sat/vB with members who renew, members who are forced and members paid at E [P] | Funds log, txids |
| G18 | **The owner's decision**, written and dated | The network-switch record (section 4) |
| G19 | **Online duty disclosed, and a default tower** (the independent check's M4): the join screen and the release notes state the watch interval in hours and in plain words ("run Gazpacho, or let a tower run for you, at least once every N hours") against the designer's "once in the lifetime of the factory"; every new wallet is offered a tower by default, with the choice explained; **the default tower is never operated by any host of the member's factories** (the owner, 2026-12-06: "we run a public one"; review of decision row 265), and until a tower acknowledges, balances stay at `UNPROTECTED_MAX`; **G19 depends on Q18 (a)**, the pre-signed penalty fee levels: a key-less tower can meet the designer's promise in a fee spike only with them (Q18 is a scoped exception to owner decision 3: member-alone penalties only, never shared tree or channel transactions, the top level within the member's absolute fee cap); a member with no tower is warned when the interval nears | The join-screen text in the release build; a test that the default setup registers a tower; the release notes |
| G20 | **The R floor is set** (owner Q19 (a), tentative 2026-12-09): a member's minimum prepaid fee rate R for the main network, written into the terms and the member's conditions; it is the agreed mitigation for a coinless member frozen in a fee spike (independent check M2, the leaf kickoff's output without a payout) until `02-liquidity-sales.md` C-16 or PR #215 settles that output | The terms' default and the conditions check in the release build; a test that a lobby below the floor is refused on the main network |

## 6. Accounting to the satoshi

**No money moves**, so nothing can be lost by this feature itself: release work signs no transaction and spends no coin. The network switch is the exception in effect, not in coins: before S-3 every program refuses the main network in at least three places (section 3), so no main-network coin can be touched. What is counted instead is cost and effort.

| Item | Builder-days | Outside cost | Who decides |
|---|---|---|---|
| Finish and confirm `spec/release.md` (PR #40 draft 3) | 2 | — | Coordinator, one reviewer |
| RE3a to RE3c: input manifest, pinned image and snapshot, OpenSSL and curl from source, production profile | 8 | — | — |
| RE4, RE5: reproducibility of executables, then archives; the comparison and its negative test | 8 | A second builder's machine on separate infrastructure | Owner (who is the second builder) |
| Guix (bootstrappable) build of the same release | 15 to 25 [I] | — | Owner (option, section 10) |
| Signing and publication pipeline, uploader separation, withdrawal procedure | 6 | Hardware keys for signers [U] | Owner: names, custody |
| `docs/VERIFY.md` and a second person following it | 1.5 | — | — |
| Account hygiene (SC-1, SC-4) and the settings-check job | 2 | A second maintainer's time | Owner |
| Audit preparation: scope document, threat model update, build for the auditor | 4 | — | — |
| Audit phase A support and fixes | 10 [I; depends on findings] | Auditor's fee: quote needed | Owner |
| Audit phase B support and fixes | 15 [I] | Auditor's fee: quote needed | Owner |
| Main-network constants: measurement runs and notes | 5 | Signet and regtest only | Owner confirms |
| Network switch PR (S-2) and its tests | 3 | — | Owner merges only at S-3 |
| G19: online-duty disclosure and the default tower offered at setup | 3 | — | Owner (default tower operator, never a host) |
| G20: the R floor in terms, conditions and a test | 1 | — | Owner (the value) |
| Disclosure process and `SECURITY.md` expansion | 1 | Bounty pool, if any | Owner |
| Legal advice | — | Lawyer's fee | Owner |
| **Total, without Guix and audit fixes beyond the estimates** | **about 70** | | |

## 7. What must be online when

| Party | When | Why |
|---|---|---|
| Release manager | At approval, signing and publication | Advances the state machine |
| At least one independent builder | Between "built" and "signed" | Reproduces and signs |
| CI (GitHub's hosted runners) | For every candidate | The required checks on the exact commit |
| Auditor | During phases A and B | — |
| Owner | At S-3 and every cap change; at key ceremonies | Only the owner decides |
| Advisory monitor (SC-8) | Continuously, a scheduled job | Dependency advisories |
| Members and hosts | Never for release work | Updating is their choice; a running program keeps working until they update |

## 8. Threat model

These threats sit outside the protocol trust model by the owner's instruction (2026-12-07); they are release hygiene.

| Attacker | Gain | Answer |
|---|---|---|
| Whoever takes the one admin account (SC-1) | Lands theft code and matching upstream | G12; independent builders' attestations do not depend on the account |
| A compromised build machine (SC-2) | A binary that is not the source | Reproducible builds on separate infrastructure (G10) |
| A stolen signing key (SC-3) | A signed forged release | Quorum of two independent principals; offline primary keys; revocation plan (`release.md` 5.1) |
| A dependency or its host (SC-7, SC-10) | Code in the build | Hash-pinned, retained inputs; offline builds; monitored advisories |
| Upstream SuperScalar changed to match a bad import (UP-5) | Protocol code changes unseen | Independent fetch of the pinned commit without credentials; code owners on the import |
| A dishonest host shipping its own "Gazpacho" | Wallets that trust it | Members verify signatures and fingerprints from a separate channel; the protocol still checks everything the host sends |
| A researcher who finds a bug | — (an ally) | Private reporting, a stated timeline, credit, and a bounty if the owner funds one |
| A careless switch | Coins at risk on the main network early | One constant, off by default; only the owner merges it; caps in code |
| Diagnostic traces on the main network | Linkable records of a person's transactions | Default off (DG-T20, DG-T12); redaction re-decided (DG-D6) |

**The disclosure process** [P]: reports through GitHub's private reporting (already on, [U]); acknowledgement within 3 days; a fix target of 90 days, shorter for anything that can lose money; coordinated with upstream SuperScalar for imported files (`SECURITY.md`); a GitHub advisory and, where it applies, a CVE; withdrawal per `release.md` 5.3; credit by default. A bounty is the owner's decision (section 10).

## 9. Spec changes

| Spec file and section | Change |
|---|---|
| `spec/release.md` (PR #40) | Merge after confirmation; add the network-switch record and S-0 to S-back; name the second signature format if chosen (section 10) |
| `spec/messages.md` 2 | The main-network value of `net'` in the key path, fixed only in the switch PR |
| `spec/exit.md` 4.3 | Main-network column filled from measurements; open points 17 and 21 closed |
| `spec/diagnostics.md` | DG-D6 answer; DG-T12 run on the release profile |
| `spec/local-api.md` | `switched_off_in_release` kept; a capped-network status and the caps in the network list |
| `docs/SLICES.md` rule 3 | "until the owner enables the main network in a release (`11-release.md` 5.3)" |
| `SECURITY.md` | The disclosure process of section 8; the bounty decision |
| `CONTRIBUTING.md` | Signed commits required; required review by a different human; code owners |
| `docs/design-2026-12/THREAT-MODEL-2.md` 9 | Each SC row's status as it closes, with its check |
| `docs/design-2026-12/ROADMAP.md` 5 and 6 | Point to this file's gate |
| New `docs/VERIFY.md` | How anyone checks a release (SC-9) |

## 10. Options and recommendation

- `[OPTIONS] When the audit happens, and in what order — owner decision 6: after design 2 lands; THREAT-MODEL-2 SC-5: before a public signet binary; B-26: the restore rules before Slice 2 — options: (a) one audit before the main network; (b) phase A before a public signet binary: signer/ and the key path, the safety rule's checks (C-rules) and the member's rebuild of the tree, the exit engine and payouts, the import of the tree builder, the journal and storage crypto, the release pipeline; phase B before the main-network switch: everything built after phase A (sales and the poison, rotation, early leave, the channel engine, the tower's blob logic, discovery) and a re-check of phase A's fixes — (b): SC-5's date is earlier than the full product, and the parts that hold keys and money are ready first; B-26 stays its own earlier review — revisit if an auditor prefers one engagement and the dates allow it.`
- `[OPTIONS] How builds are made reproducible — release.md: an OCI image by digest plus a dated snapshot first, Guix later — options: pinned image only; Nix; Guix — pinned image for signet candidates, as PR #40 specifies, then Guix before the main-network switch, since a pinned image still trusts its compiler binaries and Bitcoin Core's practice is Guix [U] — revisit if Guix costs more than about 25 builder-days or the auditor accepts the pinned image for the main network.`
- `[OPTIONS] Signature format — release.md: detached OpenPGP over SHA256SUMS; the repository already verifies minisign (tools/minisign-verify.py) for libsodium — options: OpenPGP only; minisign only; OpenPGP as the required quorum and minisign as an optional second format — OpenPGP as PR #40 specifies, since its quorum and key policy are written and reviewed once; minisign only as an extra, never counted toward the quorum — revisit if verifiers in practice skip GnuPG.`
- `[OPTIONS] What counts as an independent signer — release.md 5.1: two keys of one person do not count — options: one maintainer plus one outside builder; two outside builders plus the maintainer — at least the release manager plus one independent builder on separately controlled infrastructure for signet candidates; two independent builders for the main-network switch [P] — revisit when a second maintainer exists.`
- `[CRITICAL] One account controls repository, upstream and build server (SC-1) — THREAT-MODEL-2 9; owner (2026-12-07): release hygiene, outside the trust model — options: as now until release; close before a public signet binary; close before the main network — close before any public binary, as SC-1's deadline says, and in any case before the switch (G12); a scheduled check fails if the rules weaken — revisit when a second maintainer and a separate build identity exist.`
- `[OPTIONS] How the network switch is built — today the refusal is hard-coded in at least four places — options: (a) a runtime flag; (b) one build-time constant, off by default, read by every refusal; (c) remove the refusals in the release branch — (b): a runtime flag can be set by mistake or by an attacker with the config file; removing code loses the tests; one constant keeps every refusal and its test, and only the owner merges the PR that sets it — revisit never; fail closed.`
- `[OPTIONS] A capped main network before 1.0 — PLAN.md: "A capped beta" among the steps towards real funds; owner (2026-12-09): the real 1.0 is all the features — options: (a) no main network until the full gate (5.3); (b) a capped beta on the main network before all features exist; (c) the full gate, then a capped first main-network release — (c): the owner's scope statement puts every feature before 1.0, and caps limit the damage of what the audit missed — revisit if the owner wants earlier main-network experience with small amounts.`
- `[UNCLEAR] Version names for today's build and the full product — owner (2026-12-09): the current build becomes an earlier milestone, name to be proposed; independent check of 2026-12-10: call it a milestone, the designer's first version (1143/29), not full SuperScalar; release.md's tag grammar is vMAJOR.MINOR.PATCH — options: keep 1.0.0 for today's scope and call the full product 2.0; rename today's scope 0.x and keep 1.0.0 for the full product — the current scope is a 0.x milestone (every signet release until the gate is 0.x), and 1.0.0 is the full set, the first main-network release, so "1.0" means what the owner said; no 0.x release text calls itself SuperScalar-complete — revisit when the owner names the milestone.`
- `[DEVIATION] Online duty stricter than the designer's promise — designer: "come online at least once in the lifetime of the factory" (1143/3); spec/exit.md 4.4: once per watch interval (121 blocks on signet) for the channel's penalties; independent check M4 — options: (a) leave it in the spec only; (b) disclose it and offer a default tower; (c) lengthen W until the interval nears a factory's life — choice: (b), gate G19: it cannot be removed while channels are Poon-Dryja, a tower restores the designer's promise for the member, and (c) also lengthens every exit and payment timelock; W stays a member's condition it may raise — revisit if channel penalties move to a construction without revocation (then the duty falls away).`
- `[OPTIONS] A bug bounty — SECURITY.md: "There is no bounty" — options: none; a fixed pool run by the project; a platform — none while only signet exists; a pool the owner funds, announced with phase A's report and live before the switch, paying for findings that could lose money or keys [P] — revisit at the owner's budget decision.`
- `[UNCLEAR] The diagnostic default on signet release binaries — owner: ON everywhere during development, OFF for mainnet release builds; spec/diagnostics.md 3.2: never on the main network at run time — options: public signet binaries keep it on; public signet binaries turn it off — keep it on for signet binaries (they are still development, and the owner's words name only mainnet release builds), with the banner; off in every main-network build — revisit if public signet users object to the trace.`

## 11. Tests and signet proofs

- **Switch tests** (unit, SAFE): with the constant off, each refusal fires (options, broadcast, package, chain watcher, API list, key path); with it on in a test build, the configure check refuses (as DG-T12); a zeroed network setting never means the main network (exists). Mutants: removing any one refusal must fail a test.
- **Reproducibility test** (CI): two builds in different directories, users, time zones and start times give identical executables; a one-byte change is detected (`release.md` R3).
- **Signature test**: a `SHA256SUMS.asc` with one valid and one invalid signature, two subkeys of one key, a revoked key, an expired key: each counted as `release.md` 5.1 says.
- **Settings-check job** (SC-1, SC-3, SC-8): fails when required review, signed commits, tag protection or alerts are turned off (tested by a dry run on a fork).
- **`docs/VERIFY.md` walk-through** by a second person, recorded.
- **Audit findings**: each becomes a failing test first, then the fix (workflow rule, 2026-12-08).
- **Signet proof**: the first public signet candidate is built by two builders, signed by the quorum, downloaded and verified from a clean machine, then used for one factory at 0.1 sat/vB with every coin recovered and logged.

**The checklist per milestone** [P]:

| Milestone | Release requirements |
|---|---|
| Slice 1.5 graduation (today's work) | No binary. Source only. Required checks green; nothing provisional in the signet run |
| Slice 2 (payments with balances) | B-26 outside review of the restore rules done; zero-balance gate; UP-5 independent import check before the #508 re-import |
| Slice 3 and M6 (first signet release candidate, `PLAN.md`) | PR #40 merged; RE3 and RE4 done; one independent builder; signed tag and sums; `docs/VERIFY.md`; still no public binary |
| Public signet binary | Audit phase A done, no open High or Critical (SC-5); SC-1 to SC-4 closed; reproducible executables and archives (RE5); disclosure process published; diagnostic default as decided |
| Full scope on signet (files 01 to 10 graduated) | Audit phase B under way; Guix build; constants measured; soak (G17) |
| Main-network switch, capped | Every line of 5.3; the owner's written decision |
| Caps raised | A period without High findings on the main network [P: length for the owner]; the owner's decision |

## 12. Dependencies

- Every other file of this folder (01 to 10): G1 needs each graduated; their SAFE pieces feed audit phase B.
- `09-host-notices.md`: `WARN_LEAD` and `FORCE_NOTICE_LEAD` among the main-network constants.
- Draft PR #40 (`spec/release.md` draft 3) and its review response.
- Open PR #205 (`FORCE_NOTICE_LEAD`); PR #210 (the close, part of Slice 1.5's graduation).
- Upstream PR #508 (design 2's payouts) or Gazpacho's own payout builder (`exit.md` 1.2).
- `docs/design-2026-12/THREAT-MODEL-2.md` 9 (SC-1 to SC-12), 2 (B-26, UP-2, UP-5); `ROADMAP.md` 5 and 6.
- `spec/diagnostics.md` launch note.
- Owner decisions: 1 (design 2), 6 (independent verification), 2026-12-07 (supply chain is release hygiene), 2026-12-08 (diagnostic launch note), 2026-12-09 (the real 1.0 is all the features).

## 13. Effort estimate

| Piece | Lane | Builder-days |
|---|---|---|
| `spec/release.md` confirmation and the additions of section 9 | FAST (documents) | 3 |
| RE3a to RE5 build pipeline and reproducibility | FAST (no wallet code), with one crypto reviewer for build flags | 16 |
| Signing, publication, withdrawal; `docs/VERIFY.md` | FAST | 7.5 |
| Guix build | FAST | 15 to 25 |
| Account hygiene and settings checks | FAST | 2 |
| Audit preparation and support, phases A and B | SAFE (fixes touch keys and money) | 29 |
| Main-network constants measured | SAFE | 5 |
| Network switch PR and its tests | SAFE | 3 |
| G19: online-duty disclosure and the default tower in setup (the tower itself is its own project) | SAFE (setup decides who holds penalties) | 3 |
| G20: the R floor (Q19) | SAFE | 1 |
| Disclosure process | FAST | 1 |
| Reviews (two for each SAFE piece, one for FAST) | — | 6 |
| **Total** | | **about 92 to 102**, plus the auditor's time and fixes beyond the estimate |
