# Roadmap, December 2026

Proposed, for review. Nothing here is built yet. **For 1.0 as the whole of SuperScalar (every feature, its status on `main`, the order and the gates), see `docs/ROADMAP-1.0.md`;** this file keeps its December 2026 scope: the must-haves before Slice 2. Extends [`docs/SLICES.md`](../SLICES.md) and [`docs/DESIGN.md`](../DESIGN.md) section 16; edits neither. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

## 1. Where we are

### Slice 1: done

Slice 1 (form a factory on signet, through the local web interface) is merged. Pull request #66 (`integration-slice1`) merged into main as commit `dc62dcd` [V: `git log`]. The owner approved retiring the integration branch after #66; Slice 1.5 pull requests now go to main through the merge queue.

### Slice 1.5: in progress

Slice 1.5 runs every tree path on regtest, with a signet set at milestones (plan in draft PR #99). Its parts, in the order the owner approved on 2026-12-06:

| Part | What it is | State |
|---|---|---|
| P5 | The host's automatic recovery of an INTERIM factory after its timeout | **Spec merged**: PR #144, merge commit `2a46ec7` [V: `git log`]. No code pull request open yet [V: `gh pr list`, 2026-12-07] |
| P4 | The exit engines in the program: the exit plan at Live, leave-alone preview and confirm | **In progress**: draft PRs #135 (core half) and #136 (program half) [V: `gh pr list`, 2026-12-07] |
| P6e | A test hook to abort a round after partial signatures (scenario S9) | **In progress**: draft PR #123 [V: same] |
| Deep checks | Long fuzzing, sharded mutation testing, full valgrind and MSan on GitHub's runners | **In progress**: PR #57 [V: same] |

## 2. Must-haves before Slice 2

Slice 2 is the first slice where a member holds a balance (a payment, `docs/SLICES.md`). Each item below must exist, in code and tested, before any member's balance can be more than zero.

### 2.1 The member-side zero-balance gate for INTERIM trees

[MILESTONE-ONLY] MT-47, The zero-balance gate's INTERIM parts. Here: the gate's INTERIM branch (its design-2 re-run stays). Real 1.0: the INTERIM branch retired; the design-2 re-run stays. Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

**What.** The member's own wallet credits nothing to a factory unless the tree and payouts it holds pass every design-2 check again. On an INTERIM tree that means no balance, ever [V: `spec/safety-rule.md` section 12, "The zero-balance gate"].

**Why it must come first.** On an INTERIM tree the host alone can take every output after its timeout. The host-side rules (the H15 hold, the owed snapshot that fails closed, the tree-type checks) are the host's own policy. A hostile host just does not run them. Only the member's own wallet can protect the member [I; the coordinator's fidelity review of P5, 2026-12-06].

**State.** Specified, not coded: no `.c` or `.h` file outside the import mentions the gate or its attention code `gate_failed` [V: search of the tree at `2a46ec7`]. Design 2 (§4) replaces INTERIM trees; until then the gate is the only member protection.

### 2.2 The key-less watchtower (owner-approved 2026-12-06)

A tower that holds pre-signed transactions only and has no keys. See `WATCHTOWER.md`; the protocol is specified in `spec/watchtower.md` of PR #145 (not yet merged). The owner set it to ship before Slice 2 on 2026-12-07. It must be ready when Slice 2 starts, because a member with a balance needs someone to answer a revoked host state while the app is closed [V: `spec/exit.md` 4.4: something holding the penalty file must run at least every W − B − A − M blocks].

### 2.3 Member backups (owner-approved 2026-12-07)

A copy of the member's penalty record that the host does not choose. See `BACKUPS.md`. Without it, a member who restores from the host's copy can lose a channel to a host that returns an old copy [V: `spec/safety-rule.md` R8; `spec/exit.md` 6.7]. The owner approved `BACKUPS.md`, CH-20's option C (decision P7), on 2026-12-07, and on the same day approved shipping the watchtower before Slice 2.

### 2.4 Pre-signed safety actions that run without an unlock

**What.** Every action that protects a member's money must be possible from pre-signed transactions, so that it runs while the wallet is locked or the app is closed, from the device's watcher or a tower.

**Where it stands.**
- Under design 2, the payouts are signed once and never revoked, so the watcher may publish them from the end date without an unlock [V: `spec/exit.md` 6.6].
- A penalty against a revoked host state is pre-signed at revocation, as a ladder of fee rates [V: `spec/exit.md` O-1 step 2, CH-17].
- **Payment outputs: P3 is decided as option C** (tentative owner decision 2026-12-07; recorded in `spec/exit.md` CH-OP-2, CH-24 and CH-25 on PR #145): two-stage payment outputs with fixed second-stage txids and one penalty per output. So every penalty of a revoked state, second stages included, is pre-signed at revocation and held by the tower and the device's watcher, with no unlock (`spec/watchtower.md` 2.2, #145).
- **Still needing an unlock:** claiming an incoming payment whose secret was released; sweeping the member's own outputs; fee bumps from a payout's own output [V: `spec/exit.md` 6.6]; and a host second-stage transaction after a breach **only** when its second-stage penalty is not held, which happens only after a restore with no counting copy (#145, `spec/exit.md` 4.4, 6.6).
- A locked Slice 1 wallet watches nothing (`watching.state = nobody_locked`) [V: `spec/local-api.md` 4.7]. That must change before Slice 2.

**[P] Must-have:** before Slice 2, list every protective action, mark which need an unlock, and for each one either pre-sign it or show the person a dated "unlock by" warning. The list is a spec change to `spec/exit.md` 6.6 and the planned `channel.md`.

## 3. Laddering's timing

Laddering is the host running many factories with staggered end dates, and members moving from a dying factory into a new one. It is core SuperScalar [V: Delving topic 1143 post 1, "## Laddering"; topic 1242 post 1, "## Laddering"]. Gazpacho planned it for **1.1.0** (as written 2026-12-07; superseded: there is no 1.1, 1.0 is the whole SuperScalar and renewal is step 3 of the owner's build order, owner 2026-12-09 and 2026-12-17, `docs/PLAN.md`) in [`docs/MULTI-FACTORY.md`](../MULTI-FACTORY.md) (draft 1, 2026-11-12, not reviewed) and `docs/DESIGN.md` line 85 [V]. Rotation into the next factory is milestone M4, listed before M6, the first release candidate on signet [V: `docs/DESIGN.md` section 16].

Without laddering in the first milestone, every factory end pays its members out on chain through design 2's payouts [I: follows from `spec/exit.md` 3.1].

**[OPTIONS] The choice.** On 2026-12-07 the owner gave a **tentative yes to (b)**, pulling laddering forward alongside Slice 2, to be compared with the owner's final answer after review:

| Option | What it means | For | Against |
|---|---|---|---|
| (a) Keep 1.0, as planned | The first milestone has rotation by paying across (M4) but no automatic moves | Smaller first release; `MULTI-FACTORY.md` gets its review first | Every member must act by hand each month, or is paid out on chain at the end |
| (b) Pull forward, alongside Slice 2 | The host's automatic rotation (a successor lobby per ending factory) and the member's automatic migration (on app open, within the member's rules) ship with payments | Matches the designer's model, where moving is the normal monthly event [V: topic 1242 post 2, "paying the monthly maintenance fee is actually moving from an old, dying SuperScalar"] | More to build and review before Slice 2; needs two live factories per member in the core (`MULTI-FACTORY.md` P1) |

**Recommendation [P]:** work proceeds on (b), as the tentative decision says. Review `MULTI-FACTORY.md` first, since it is unreviewed. Build only the host's successor lobby and the member's "roll forward with the same host" rule early; leave cross-host moves, caps and the member's own ladder for later in 1.0, after that path (renewal, step 3 of the owner's build order). Details in `LADDERING.md`.

## 4. Signing-ceremony improvements

See `SIGNING-CEREMONIES.md`. In short [P]:
- pre-shared next-round nonces, in memory only, for ceremonies that repeat with the same people;
- the host as BIP 327's stateless last signer, so the host needs no saved nonce state;
- migration as a window of several hours or days, not a meeting everyone must attend at once;
- keep message-bound nonces at factory formation, as today.

None changes the current rules S1, S2 and "no recreation" of `spec/signing-round.md`. They are for the rotation ceremony (M4) and later.

## 5. The path to mainnet

All three are needed. None is done.

1. **Design 2 in the code.** The owner chose design 2 on 2026-12-03 and requires it before any member holds a balance. It comes from upstream PR #508 ("End-date payouts: no LSP-alone path at the end date…"), which is still an open draft, last updated 2026-11-14 [V: `gh pr view 508 -R 8144225309/SuperScalar`, 2026-12-07]. Gazpacho re-imports it pinned once fixed upstream (owner decision 5).
2. **An independent audit.** The owner accepted independent verification once design 2 lands (owner decision 6). Scope and auditor are not chosen. Its date follows the threat model's SC-5: before a public signet binary (PR #146, `THREAT-MODEL-2.md`), which also puts it before release and mainnet (§6).
3. **The owner's timing decision.** The programs refuse mainnet today [V: `docs/SLICES.md`, rule 3]. Only the owner decides when that changes.

Also listed as "before mainnet" in older documents, unchanged here: compact block filters as the default private light mode, and reconsidering a version-3 funding [V: `docs/SLICES.md`, "Chain sources" and "A stuck funding"]; a separate signer process before the first milestone [V: `docs/SLICES.md`, "Key exposure, next steps"].

## 6. Before release: the software supply chain

This section is **not** part of the protocol's trust model. Trustlessness is a property of the protocol and the code: a member never trusts the host, and the member's wallet and the watchtower verify everything (owner, 2026-12-07). The items below are release hygiene: they protect people from a compromised build or account, not from a dishonest host. They are owed before public release and before mainnet (owner, 2026-12-07).

| Item | What it means | State |
|---|---|---|
| Accounts | No single account controls the repository, the upstream import and the build server together; the build server works with an unprivileged identity and the admin account stays offline | Proposed by the coordinator; owner to decide |
| Reviews | Every merge to main has a required human review | Not yet required |
| Signing | Release artefacts and tags are signed, by independent signers | A multi-signer quorum is specified in draft PR #40 (release engineering baseline); signer names and custody stay owner decisions [V: the PR's description, 2026-12-07] |
| Reproducible builds | Anyone can rebuild a release and get the same bytes | Not yet |
| The audit | An independent audit once design 2 lands (§5), and before a public signet binary (threat model SC-5, PR #146) | Accepted in principle (owner decision 6); no date |

## 7. Design decisions raised here

- `[CRITICAL] Zero-balance gate before Slice 2 — the designer's original design (t/1143 #1) gives the LSP the timeout; his inversion (t/1143 #26, t/1242 #1) gives it to the clients; our INTERIM trees follow the original — options: (a) code the member-side gate before Slice 2, (b) no channels at all on INTERIM trees until #508 — choice: both: (a) as the defence, (b) in practice — revisit at the #508 re-import, when INTERIM trees go.`
- `[OPTIONS] Laddering in 1.1.0 (history: there is no 1.1 now) or alongside Slice 2 — designer: laddering is core (t/1143 #1, t/1242 #1); MULTI-FACTORY.md: 1.1.0 — options in §3 — choice: (b), the owner's tentative yes of 2026-12-07; build the same-host path first and review MULTI-FACTORY.md before building — revisit when the owner's final answer differs.`
- `[UNCLEAR] Which safety actions need an unlock — spec/exit.md 6.6 lists four; P3 option C (#145) leaves the second-stage one only after a restore with no counting copy — options: pre-sign each, or warn with an unlock-by date — choice: pre-sign where the format allows, warn otherwise, fail closed — revisit when channel.md is written.`
