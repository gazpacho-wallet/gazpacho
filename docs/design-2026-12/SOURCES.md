# Sources

**The order of authority is owner-approved (2026-12-06). The source list is a record of what was read.** Applies to every document in this folder.

## 1. Order of authority

When sources disagree, the higher one wins. Lower sources are evidence, not authority.

1. **The designer's own posts and his later refinements.** ZmnSCPxj on Delving Bitcoin: topic 1143 ("SuperScalar: Laddered Timeout-Tree-Structured Decker-Wattenhofer Factories"), including post 16 (the liquidity stock and its "burn" transaction) and post 26 (the "Inversion of Timelock Default"); and topic 1242 (the pseudo-Spilman version, post 1, and his user-experience notes, post 2). Read as raw markdown at `https://delvingbitcoin.org/raw/<topic>/<post>`, or a whole topic at `https://delvingbitcoin.org/raw/<topic>`, so that quotes are exact. Where a later post of his changes an earlier one, the later one wins (for example, post 26 over post 1 on who gets the money at the timeout). His spoken sources (the Bitcoin Optech deep dive of 2024-10-31 and the #330 recap of 2024-11-26), every source's publication date and design era, and what each says on members with no on-chain coin are in `docs/KNOWLEDGE-BASE.md` 10 (kbsources, 2026-12-17); the same rule applies, by publication date.
2. **Our verified reading of the code.** Gazpacho's own code and specifications, and the imported upstream code, cited by file and line or by section.
3. **Implementations, as evidence only.** superscalar.win, the upstream repository `github.com/8144225309/SuperScalar`, soup wallet and others. In the owner's words they are "good but incomplete" implementations. They show what someone built or wrote down, not what the design requires. Where one disagrees with the designer, we follow the designer and record the difference (for example, upstream's automatic rotation, which pays members' balances to the host's wallet, `LADDERING.md` L-6).
4. **Other projects and standards** (Lightning implementations, BIPs, BOLTs, Ark wallets, design guides) are prior art. A BIP or BOLT is the authority for its own protocol, never for SuperScalar's design.

## 2. Every source read for this folder

Read first-hand on the date shown. "Raw" means the source file itself was downloaded and searched, so quotes are byte-exact.

### 2.1 The designer

| Source | Date read | How |
|---|---|---|
| Delving topic 1143, posts 1 to 35 (post 1: 2024-09-16; post 16: 2024-10-02; post 21: 2024-10-07; post 26: 2024-10-09; post 34: 2026-02-13) | 2026-12-07 | Raw, `delvingbitcoin.org/raw/1143` and `/raw/1143/<n>` |
| Delving topic 1242, posts 1 to 3 (post 1: 2024-11-04; post 2: 2024-11-25) | 2026-12-07 | Raw, `delvingbitcoin.org/raw/1242` and `/raw/1242/<n>` |

### 2.2 Gazpacho

| Source | Date read | How |
|---|---|---|
| This repository at `2a46ec7` (main after #144): `docs/SLICES.md`, `docs/DESIGN.md`, `docs/MULTI-FACTORY.md`, `docs/AWAY.md`, `docs/ux/decisions.md`, `docs/research/channel-groundwork.md`, `spec/exit.md`, `spec/safety-rule.md`, `spec/signing-round.md`, `spec/local-api.md` | 2026-12-07 | Read in the clone |
| Gazpacho pull requests #57, #66, #99, #123, #135, #136, #144 (state and merge commits) | 2026-12-07 | `gh pr list`, `git log` |
| The owner's decisions of 2026-12-03 and 2026-12-06, and the coordinator's decision register (rows 56 to 137) | 2026-12-07 | Private notes, summarised only; not in the repository |

### 2.3 Implementations (evidence only)

| Source | Date read | How |
|---|---|---|
| superscalar.win: core-concepts/laddering, deep-dives/watchtower, deep-dives/security-model, how-it-works/client-recovery, how-it-works/client-migration | 2026-12-07 | Raw page sources (`superscalar.win/<page>.md`). A full browser copy of the site, saved 2026-12-06, was used as a lead |
| Upstream `8144225309/SuperScalar` at `50f7fa13`: `docs/lsp-operator-guide.md`, `include/superscalar/ladder.h` | 2026-12-07 | Raw |
| Upstream pull request #508 (state: open draft, last updated 2026-11-14) | 2026-12-07 | `gh pr view` |
| Soup wallet | Not read for this folder | Listed by the owner among the "good but incomplete" implementations |

### 2.4 Protocols and other projects

| Source | Date read | How |
|---|---|---|
| BIP 327 (MuSig2), `bitcoin/bips` `bip-0327.mediawiki`, last changed 2026-12-04 (`8d36efb`) | 2026-12-07 | Raw |
| BOLTs pull request #995, "extension-bolt: simple taproot channels (feature 80/81)", merged 2026-05-04, and its description | 2026-12-07 | `gh pr view` |
| BOLTs `bolt-simple-taproot.md` on master at `1914628` | 2026-12-07 | Raw |
| BOLT 13 draft (watchtowers), `sr-gi/bolt13` `13-watchtowers.md` | 2026-12-07 | Raw |
| LND `docs/recovery.md` and `docs/watchtower.md`, master | 2026-12-07 | Raw |
| Core Lightning pull request #8140, "Peer storage enable", merged 2025-05-16 | 2026-12-07 | `gh pr view` |
| Core Lightning `doc/beginners-guide/backup.md`, master | 2026-12-07 | Raw |
| Phoenix FAQ, `phoenix.acinq.co/content/faq.md` | 2026-12-07 | Raw |
| ACINQ lightning-kmp at `091a0fa`: `NodeParams.kt`, `io/Peer.kt`, `channel/states/Channel.kt` | 2026-12-07 | Raw |
| ACINQ Phoenix, `phoenix-ios/iOS Multi-Process Architecture.md` (peer storage used for channel backups) | 2026-12-07 | Raw |
| Bitcoin Design Guide, "Automatic cloud backup", `bitcoin.design/guide/how-it-works/private-key-management/cloud-backup/` | 2026-12-07 | Page text |
| Arkade: `docs.arkadeos.com/wallets/advanced/renewal.md`, `/learn/concepts/expiry-and-renewal.md` | 2026-12-07 | Raw |
| Second (bark): `second.tech/docs/learn/lifetime.md`, `/docs/bark-wallet/vtxos.md`, `/docs/patterns/expired-vtxos.md`; `docs.rs/bark-wallet` `RefreshStrategy` | 2026-12-07 | Raw, and page text for docs.rs |

### 2.5 Leads not re-read

Research notes written on 2026-12-06 (on Ark wallets, LSP wallets and watchtowers, and SuperScalar's own user experience) were used to find sources. Each quote used in this folder was re-read at its source, except where marked [U]: rust-teos's subscription slots (`WATCHTOWER.md` TW-7).
