# S12: packages and TRUC on our chain servers

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

The per-server report that `docs/SLICE-1.5-PLAN.md` 2.12 (S12, X-2; `THREAT-MODEL.md` 2.4) asks for, step 5: does each chain server accept TRUC (version 3), P2A spends, and a sub-floor version-3 parent in a package. Regtest first (it decides the design), then the signet servers of the chain view (`docs/CHAIN-SERVERS.md`).

Marks as in the specifications: **[M]** measured (the run named), **[C]** read in code, **[S]** a primary source, **[R]** reasoning.

## Regtest: `program_packages`

`tests/program/packages.py` (ctest `program_packages`, skipped without `GZ_BITCOIN_BIN`). Two peered Bitcoin Core 29.1 regtest nodes: **alpha** at a relay floor of 0.1 sat/vB, **beta** at 1 sat/vB (the default before 29.1). Each sits behind an Esplora look-alike with the package endpoint. A third look-alike, **gamma**, sits over alpha with no endpoint (404). Every call goes through `gz-chain-test`, the same source as `gz-chain` built with `--test-regtest` (tests only; the shipped `gz-chain` refuses the option, and ctest `chain_tool_release_has_no_regtest` checks that).

Run on 2026-12-07 [M: `program_packages`, Core 29.1.0]:

| Step | alpha (floor 0.1 sat/vB) | beta (floor 1 sat/vB) | gamma (no endpoint) |
|---|---|---|---|
| 1. Probe | present: HTTP 400 at `/txs/package` (Core: "Array must contain between 1 and 25 transactions") | present, same | absent: HTTP 404 at every package path |
| 2. Zero-fee v3 parent alone (123 vB) | refused: `min relay fee not met, 0 < 13` | refused: `min relay fee not met, 0 < 123` | (not sent) |
| 3. Parent + anchor-only child, one package | accepted | accepted: 240 sat over 189 vB, 1.27 sat/vB | not sent at all; its coin stays unspent |
| 3. The same package sent again to both | accepted | accepted | |
| 4. Host's signed root kickoff alone (17 sat, 167 vB, 0.1 sat/vB) | would be accepted (testmempoolaccept) | refused: `min relay fee not met, 17 < 167` | |
| 4. Root kickoff + anchor-only child, one package | accepted | accepted: 257 sat over 233 vB, 1.10 sat/vB | |

The test checks outcomes, not just answers. Nothing is in a mempool after the probe or after a refusal. Each mined parent pays its coin back to the coin's own script less exactly 240 sat; the parent's fee is 0 and the child's the whole 240. For the tree step: the root spends the funding output, its anchor is spent by the child and nothing else, every other root output is unspent, no other tree transaction is on chain, and funding 802,811 = root fee 17 + outputs 802,794.

**Margin [R].** At a 1 sat/vB floor the anchor-only package clears by little: 1.10 sat/vB for a two-output root kickoff. A wider kickoff is below 1 sat/vB with the anchor alone (0.84 sat/vB at width 4, `exit.md` X6) and needs a wallet child there. At 29.1's 0.1 sat/vB floor every step is accepted alone, and the package is only the fee bump.

## Signet: the chain view's two servers

Run 2026-12-07T01:13Z at tip 334089 [M: `gz-chain package --probe`, and `curl` for the no-such-path check]. Nothing was broadcast and no coin moved, so `FUNDS.md` is unchanged.

| Server | `/txs/package` | `/v1/txs/package` | No-such-path check |
|---|---|---|---|
| `https://mempool.space/signet/api` | 400 `submitpackage RPC error: ... between 1 and 25 transactions` | 400 | 404 |
| `https://blockstream.info/signet/api` | 400 `RPC error` | 404 | 404 |

**Finding: blockstream.info now has a package endpoint on signet.** `docs/CHAIN-SERVERS.md` (checked 2026-11-14) lists none. The no-such-path check answers 404, so its 400 at `/txs/package` is the endpoint's own refusal and not a framework's answer to any body. Both operators of the chain view can now take a package; whether either accepts a zero-fee version-3 parent in one is step 3, not run (below).

What earlier runs already show, without a new coin moved:
- **TRUC alone at 0.1 sat/vB, on both servers.** The Slice 1 root kickoffs are version 3 with a 240-sat P2A last, 17 sat over 167 vB. `28cdf675…bff6` was accepted by both operators and mined in block 333805 (`FUNDS.md`, 2026-12-05). `8d737b4e…c1f5` was mined in block 333949; for it, `FUNDS.md` does not record which servers accepted it.
- **P2A spends relay on signet.** Third parties sweep our left-over anchors: signet-4's anchor `8d737b4e…:2` was spent by `63d6f991…4dd5` in block 333950, one block after its kickoff. This does not show which server relayed the spend.

## The report (plan step 5)

| Server | Package endpoint (step 1) | TRUC alone at 0.1 sat/vB | P2A spend (child of a package) | Zero-fee v3 parent alone (step 2) | Zero-fee v3 parent + anchor child as a package (step 3) |
|---|---|---|---|---|---|
| alpha (regtest, 0.1 sat/vB) | yes | yes | yes | refused (fee) | accepted |
| beta (regtest, 1 sat/vB) | yes | refused (fee); accepted in a package | yes | refused (fee) | accepted |
| gamma (regtest, no endpoint) | no (404) | n/a | n/a | n/a | not sent |
| mempool.space signet | yes (400) | yes [M: Slice 1 kickoffs] | not measured per server | not run | not run |
| blockstream.info signet | yes (400, new) | yes [M: Slice 1 kickoffs] | not measured per server | not run | not run |

## What is not done, and why

- **Signet steps 2 and 3 were not run.** No program on `main` can sign the plan's self-payment: a zero-fee version-3 parent (one host coin to the host's own address, plus a 240-sat P2A) and its anchor-only child. `gazpacho-test --test-spend-coin` builds version 2 only, with no P2A output [C: `program/sweep.c`, `gzp_spend_make`]. `gz-wallet-tx` builds fundings only [C: its header]. A signer for it is new transaction-building code, which is SAFE-lane work. It also needs a funded wallet's phrase file, which this job was not given. Next step: a small test-build option (for example `--test-truc-pair COIN`, beside `--test-spend-coin`), reviewed as SAFE, then one run at the plan's cost of about 240 sat. Regtest shows the same pair's behaviour at both floors.
- **Signet step 4 was not run.** It needs an S2 factory (P4, the member's "publish my path"), which is not on `main`. On regtest, the host's signed root kickoff stands in for it (above). The exit engine builds its steps as packages [C: `core/exit/exit_engine.c`, `GZ_ACTION_BROADCAST_PACKAGE`], but no program runs the engine yet.
- **The program half of step 5 is not built.** `chain_no_truc_server`, with its rule "a server that refuses a version-3 step as non-standard is not used for exits", exists only in `spec/exit.md` 5.9 (open point 30). No code has it yet.

## Design decisions

- `[OPTIONS] gz-chain on regtest — the port allows regtest only in test programs (chain.h, P4.6) — options: a --test-regtest switch in the shipped gz-chain, a separate test-only build, or a new test driver — chose a separate test-only build (gz-chain-test, never installed) so the shipped tool is unchanged and the rule holds — revisit if walkthroughs need regtest in the shipped tool.`
- `[UNCLEAR] Signet S12 steps 2–4 not run — the plan expects a real self-payment and an S2 factory — options: add a test-build signer now (SAFE lane) or defer — chose to defer; regtest covers the same behaviour at floors of 1 and 0.1 sat/vB — revisit when a SAFE-lane --test-truc-pair option and P4 land.`
- `[UNCLEAR] How tree transactions pay fees — the designer's posts give a 0-fee v3 state transaction with P2A (delvingbitcoin.org/t/1143 post 16) and discuss a 0-fee P2A kickoff whose fee the client pays (1242 post 1); they say nothing on package relay or relay floors — the options are pre-paid at 0.1 sat/vB plus a 240-sat anchor (our current design) or zero-fee with ephemeral anchors — keep the current design, since both public signet servers now take packages — revisit if a server refuses version 3 or sub-floor packages.`
- `[UNCLEAR] Step 4 stands in the host's root kickoff for the exit engine — the plan wants the exit engine's package path end to end in an S2 factory — options: wait for P4, or send the host's signed root kickoff through gz-chain-test now — chose the root kickoff now; it is a real signed tree step and the same package call — revisit when P4 lets a program run the exit engine.`
- `[UNCLEAR] CHAIN-SERVERS.md is out of date on Blockstream's package endpoint — the file says none — options: update it here or leave it to its owner — recorded here only, since this PR changes no rule — revisit when CHAIN-SERVERS.md is next updated.`
