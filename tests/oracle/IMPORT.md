# Test oracle: upstream draft #508 at 6e79b537

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

The second build of design 2's payouts (`docs/design-2026-12/DESIGN-2-BUILD.md` 2.4 (c), piece B5). It is compiled only into test targets (`tests/oracle/CMakeLists.txt`: `gazpacho_oracle_508`, `oracle_508`, `test_oracle_payout`), never into `core/` or a program. `core/superscalar/` and its pin are untouched.

Upstream: https://github.com/8144225309/SuperScalar, pull request 508 ("End-date payouts"), a draft branch, not merged.
Pinned commit: 6e79b53710d4e339f07ca5d234e91e3482528249
Commit subject: tools: forcedexit drill opens channels without LSP-initiated payments
Licence: MIT (`tests/oracle/upstream/LICENSE`, the same file as `core/superscalar/LICENSE`). The upstream source files carry no licence header of their own; the licence file sits beside them, as in `core/superscalar/`.

## The files

Files under `tests/oracle/upstream/` are copied byte for byte from the pinned commit and are never edited. `tests/oracle/check-oracle-import.sh` (CTest `oracle_import`) checks every row below, and that the first table is exactly the boundary check's own list.

| Path in this repository | Upstream path at 6e79b537 | SHA-256 |
|---|---|---|
| tests/oracle/upstream/src/factory_payout.c | src/factory_payout.c | 3525031836d201a9f692508f68695d3615f5c8513e9d4b327818edf35a7b36a3 |
| tests/oracle/upstream/src/factory.c | src/factory.c | e79186448c6f0d3a6d69475e2a394af7962619d5559066d5d248449533e3d537 |
| tests/oracle/upstream/include/superscalar/factory.h | include/superscalar/factory.h | 8026ccc7259da70774d63b15b4faa242bf9006f2f2870331c0e2faeeddfae102 |
| tests/oracle/upstream/include/superscalar/types.h | include/superscalar/types.h | 1c4aed7b34dd17bad76b42f62c11e6ee4045ddc710741795057ab9bbe476b631 |
| tests/oracle/upstream/include/superscalar/channel.h | include/superscalar/channel.h | a42efe06289f56e51caa327a056ddb0de9389bcd0e5f6224707e1dfb39fc28ad |
| tests/oracle/upstream/LICENSE | LICENSE | 0e9630e6a0a088e988aff20eed0bce3dba695e716ca5390e861ca748947c282b |

`factory_payout.c` needs #508's `factory.c` and `factory.h` (DESIGN-2-BUILD.md 2.4 (c)). Of the 17 translation units and their headers in `core/superscalar/`, exactly these four files differ at 6e79b537: `factory.c`, `factory.h`, `types.h` and `channel.h` (#508 branches from upstream `main` before the pin `50f7fa13`, so `types.h` lacks the pin's `SS_MUST_CHECK` and `channel.h` the pin's `revocation_failed`). Every other file the oracle compiles is byte-identical at 6e79b537 to the copy in `core/superscalar/`, so the oracle compiles that copy rather than a second one. Each is listed here with its sum at 6e79b537, which is also its sum in `core/superscalar/IMPORT.md`:

| Path in this repository | Upstream path at 6e79b537 | SHA-256 |
|---|---|---|
| core/superscalar/src/adaptor.c | src/adaptor.c | cd68bc7096429fae6ee905fa385fa13de7da10d3a5278c1d7d4c83be5a74b75a |
| core/superscalar/src/bech32m.c | src/bech32m.c | 56bb3008e56d01cbdb256bd9c3fec537d844cafc017ad46849a52666db6edf04 |
| core/superscalar/src/bip39.c | src/bip39.c | 09748c332229dae846768186bd25654d6096a440ac70c186821da6a612b6e4b4 |
| core/superscalar/src/bip39_wordlist.h | src/bip39_wordlist.h | 8cdf8e0f0aebc22a196291964a0a685072d48bc78e04463940bf714240b5cff9 |
| core/superscalar/src/bolt11.c | src/bolt11.c | 08fe26b202a851fbee0d95e166e563dcf2e3068ae52914452cd76538180632a2 |
| core/superscalar/src/crypto_aead.c | src/crypto_aead.c | 772a507379b3f7b007a6cce7a1ee84c530106c387ffe06e41239c2f8c1338596 |
| core/superscalar/src/dw_state.c | src/dw_state.c | c31596e5cc1f8245f4d3189907fca5deb7b17c4916ec64414a66b52688511035 |
| core/superscalar/src/fee.c | src/fee.c | 3f9c85452f89bb123a63d6ea48539d7bd0ead9339fd8ce17096123e326a5ef59 |
| core/superscalar/src/fee_estimator_static.c | src/fee_estimator_static.c | 1039ed51f7a47a5c48b6237562f91175e0dd506312f646ff3414c29d5e577937 |
| core/superscalar/src/hd_key.c | src/hd_key.c | 671b0d968b965742e5762395686cf4dbe5c87895e5df8d1edb3f6ced92cc78cb |
| core/superscalar/src/htlc_fee_bump.c | src/htlc_fee_bump.c | e9a861767543d523599b80b163c1068d6fd60f4c09ebbe6598df6c8eb83e2517 |
| core/superscalar/src/ladder.c | src/ladder.c | a18fa7a3dc8bdca64b1ecb2264dc4368e6479821936a158f37bcf40e99336c7a |
| core/superscalar/src/musig.c | src/musig.c | 576bc0903fb72b2015010b6d91089e689719b9a38a6255909cc36da039ea85e7 |
| core/superscalar/src/shachain.c | src/shachain.c | ac40525991c58cf63de5e2ae7f5a7bebad8a7b129055c0cdd990646f1c1b84b7 |
| core/superscalar/src/tapscript.c | src/tapscript.c | 192b1d26a495a51974bd96b87e74e6d9911bb4fe4128662e93be08614a33e188 |
| core/superscalar/src/tx_builder.c | src/tx_builder.c | e716e11ec3c377ddb9780e5b71ab8cb347077c9eb00d17314b2594a5d712530f |
| core/superscalar/src/util.c | src/util.c | e3dd642fd4a5b19fca9976aafd1e35a9e178100d38e3c8b6ea1ad2f66acf64db |
| core/superscalar/include/superscalar/adaptor.h | include/superscalar/adaptor.h | e59bc4f471365190835849ab0633ae269267f398f3c22cec7a825f587796c34d |
| core/superscalar/include/superscalar/bech32m.h | include/superscalar/bech32m.h | f589c120e1ed23e4c0aa21c4906914d83f9e1cfc604cdb0b91b4c7d3bfae8a06 |
| core/superscalar/include/superscalar/bip39.h | include/superscalar/bip39.h | 9abe1facdd28860139e9827402844cbbaff794d904a7e6f64f7a6e7156d6e5c4 |
| core/superscalar/include/superscalar/bolt11.h | include/superscalar/bolt11.h | 440c94432bbf748e83875a8720e6a5dbe89567a79b1d19d9bb766b3256563915 |
| core/superscalar/include/superscalar/crypto_aead.h | include/superscalar/crypto_aead.h | 4b32bcae21251eedda081353de00622c7fd2b4a124537ca1c4d2daa9fc352e12 |
| core/superscalar/include/superscalar/dw_state.h | include/superscalar/dw_state.h | df4699e20a3b09616fb75c71eeb4faff81800b3d08981d3826ed752e2201740b |
| core/superscalar/include/superscalar/fee_estimator.h | include/superscalar/fee_estimator.h | fe6ec3ea55ad7ace1c192975a36a56c628a70ad64f1662fb993e3055d576908a |
| core/superscalar/include/superscalar/fee.h | include/superscalar/fee.h | 7c5ded47499893c7a9e7ffc1334bfa6e3d2c03fc147d9bf4b3cfb04313332dad |
| core/superscalar/include/superscalar/hd_key.h | include/superscalar/hd_key.h | 6adde85fc2f4cff08956caf6ce3e81630b96011f6e9538aba68fcb994ff3d1d7 |
| core/superscalar/include/superscalar/htlc_fee_bump.h | include/superscalar/htlc_fee_bump.h | 0488b79e75b6aed22beb76f48780b319f9bbdf4e1889d4252c8dce585a5299ce |
| core/superscalar/include/superscalar/ladder.h | include/superscalar/ladder.h | 48a7e74d90ee493d88b78f6b8f14faaa71fc86171498b8da913d364e8b494a9f |
| core/superscalar/include/superscalar/musig.h | include/superscalar/musig.h | 0e076462b8055de8bceca5a3d8a87529af54d9d2350c9afa10d124ddbabbb08a |
| core/superscalar/include/superscalar/sha256.h | include/superscalar/sha256.h | 919b0863ff2aa09b178bb13817035e170b4f227f07a98b253ccae207c02e75fd |
| core/superscalar/include/superscalar/shachain.h | include/superscalar/shachain.h | 027bfd938dec93d9083df9400825e6751c0d51c721273c5ddb3828b5182c9d0d |
| core/superscalar/include/superscalar/tapscript.h | include/superscalar/tapscript.h | 7403755ad5e3628258d9c3af3a8e5195566a0873c71501c61e1c2c7d786d26fb |
| core/superscalar/include/superscalar/tx_builder.h | include/superscalar/tx_builder.h | ffa822a913e4e0888ddd3a8f1f579f2b2131070b5918e9b022cc2727c9cac080 |

The build assembles one header folder (`tests/oracle/CMakeLists.txt`): the pinned headers with #508's `factory.h`, `types.h` and `channel.h` in their place, which is upstream's own header set at 6e79b537. One folder, because the headers include their neighbours by bare name (`ladder.h` includes `"factory.h"`): so every unit is compiled against #508's three headers, as upstream compiles it.

## How it is driven

`oracle_508.c` (ours) calls #508's builder in `core/tree/import/tree_import.c`'s order, with one difference: `cltv_timeout = E`, because #508 builds no payout at 0 (`factory_build_payouts`). It prints the tree, every payout `factory_build_tree` built, and the distribution transaction as #508's daemons build it (`factory_compute_distribution_outputs_balanced` with no client amounts, `factory_distribution_fee`, lock time `cltv_timeout`). It is its own process because #508's `factory.c` and the pinned one define the same symbols. `test_oracle_payout.c` normalises nSequence, outpoints and payout scripts top-down (DESIGN-2-BUILD.md 2.4 (c)) and compares every byte with `core/tree/payout.c` (CTest `oracle_payout`).

Scope: #508 at 6e79b537 builds no payout on a leaf kickoff's output, and `core/tree/payout.c` builds the kickoff payout there (B0-1). Those payouts (one per member, K = 1: 2,923 over the 176 cases) have no second build and are excluded by kind and position, with both counts checked; every other transaction must still be equal byte for byte. [MILESTONE-ONLY] As P-8 of `docs/MILESTONE-TEMPORARY.md`; the real 1.0's K > 1 kickoff payout (02 C-16) will need a second build of its own.

Signer boundary: these files are test-only. `tools/check-signer-boundary.sh` does not count their uses of signer-only symbols, nor refuse the imported close builder they define (D18, as in `core/superscalar/`); every other hard finding in them still fails. Which files are left uncounted is a fixed list with their SHA-256 sums held in the script itself (`ORACLE_PINS`), not this table: a row here widens nothing. Any file in `tests/oracle/upstream/` not on that list, and any listed file missing, changed or a symlink, is a hard finding. CTest `oracle_import` checks that the table above and the script's list are the same pairs.

That the oracle never reaches the signer or a shipped program is checked on the linked files. The build renames every symbol the two vendored `.c` files define to `gz_oracle508_<name>` in the compiled objects (`rename_508.sh`, before the archive is made; the driver's references likewise), because #508's `factory.c` defines exactly the pinned `factory.c`'s names. CTest `oracle_never_linked` (`never_linked.sh`) then reads `libgazpacho_signer.a`, every shipped program and every shared library of the tree, and fails on any `gz_oracle508_` symbol, on any of `factory_payout.c`'s functions under its upstream name (a copied source, or stubs for a copied `factory.c`), and on the text of a message only #508's `factory.c` has (a copy of it under any names). CTest `oracle_bypasses` builds each known way round (an ALIAS, link options, an imported library, a copy of the archive, the raw objects, copied sources) and shows each refused by `oracle_guard.cmake` at configure time and found by `never_linked.sh` in the program. `oracle_guard.cmake` is the early warning; `tools/check-signer-boundary.sh` also refuses any other build file naming `gazpacho_oracle_508` or `tests/oracle/upstream`.

## A new pin

When upstream merges design 2, re-fetch, rewrite both tables and `ORACLE_PINS` in `tools/check-signer-boundary.sh` (a change the boundary's owner reviews), and keep `test_oracle_payout` passing; a difference is a finding about one of the two builders, never a reason to edit a vendored file.
