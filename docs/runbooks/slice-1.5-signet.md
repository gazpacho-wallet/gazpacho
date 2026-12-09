# Runbook: the Slice 1.5 signet milestone run (phase F)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Draft 1, 2026-12-09. Nothing in it has been run on signet.** The regtest dry run of the whole set passes with the same driver (section 8). The signet run waits until every Slice 1.5 pull request is merged; the coordinator starts it under the owner's standing approval (signet runs and recoveries, every coin recovered). Nobody else starts it.

Sources: `docs/SLICE-1.5-PLAN.md` (2.1, 2.2 to 2.5, 2.12, 6.2, 6.3), `spec/exit.md` 3.2 and 11.2, the funds record (`FUNDS.md`, kept on the build server, not in this repository), and the S1 to S13 regtest tests in `tests/program/`.

## 1. What runs, in order

The driver is `tools/signet-milestones.py`. It runs **one milestone per invocation**, against `--chain regtest` (a node pair of its own) or `--chain signet` (the public servers of mempool.space and blockstream.info). `--list --chain signet` prints which milestones may run on signet today.

| # | Run (its `--out`) | Milestone | Plan | Parties | Switches | Signet today |
|---|---|---|---|---|---|---|
| 1 | `s12` | `s12` | S12 step 1 | none | none | yes |
| 2 | `s1a` | `s1 --kickoff package` | S1 run 1, and S12 step 4 | host + 3 | `--test-sweep`, `--test-sweep-force` (the host's tool) | yes |
| 3 | `s1b` | `s1 --kickoff alone` | S1 run 2 | host + 3 | as s1a | yes |
| 4 | `s5a` | `s5` | S5 run 1 | host + 3 | `--test-never-fund`, `--test-spend-coin` | yes |
| 5 | `s5b` | `s5` | S5 run 2 | host + 3 | as s5a | yes |
| 6 | `life` | `life` | the full life: S2 at depth 2, S3, S4 | host + 4 | `--test-sweep`, `--test-sweep-force`, `--test-owed 3` | **no**: needs P4 and P5 (section 7) |
| 7 | `s2d3` | `s2d3` | S2 at depth 3 (m2: the 9-member tree is uneven, m1 sits at depth 2) | host + 9 | `--test-sweep`, `--test-sweep-force` | **no**: as life |

Runs 2 to 5 start together, each from its own folder (plan 6.2: one host folder per switch; one factory per folder here, so that a failure in one never touches another's coins). Run 1 comes first because S12 decides whether exits need packages (plan 6.1).

Every party is a separate `gazpacho-test` process (the test build) on the build server, each with its own data folder under the run's `PRIVATE/`, and every party reads both public servers (`--chain-url`, two operators). Wallets, by role:

- **The paying wallet:** wallet 1 ("host") of the funds record. It pays each run's host its coin, and nothing else.
- **Each run's host:** a new wallet made by the driver in `PRIVATE/host`. It receives the coin, funds the factory and gets every satoshi back through its timeout spends or, in S5, through its spend of the planned input.
- **Members `m1` to `m9`:** new wallets in `PRIVATE/m1` ...; they are owed nothing (no channels in Slice 1.5) and hold no coin.

No key, phrase or passphrase is printed, copied or passed on a command line. The run's wallets use the test harness's passphrase file, which the harness makes per run and closes to others.

## 2. Terms, fee rate and timelocks

- **Terms:** T1 (`spec/terms.md` vector T1) with `channel_sat` 10,000, the tree rate 100 sat/kvB, lifetime 144, wind-down 36. **E = the tip at the begin + 180.** Target and minimum = the number of members.
- **Fee rate: 0.1 sat/vB for everything** (the owner's rule): the coins from the paying wallet, the funding, the pre-signed tree, the host's spends. The driver refuses any other `--fee-rate`. Before the coins move, check the signet mempool (mempool.space's signet fee page): if 0.1 sat/vB would not be mined within a few blocks, wait (owner, Q1 A).
- **Real timelocks (INTERIM, `exit.md` 3.2):** a root output is the host's alone from lock time **L = E − 5**: its spend is refused as non-final at tip L − 1, accepted at tip L and mined from block L + 1. Deeper outputs (life, s2d3) at E − 5·(2j − 1) and H_leaf = E − 10·d; the spare liquidity 144 blocks after a leaf transaction confirms.
- **The members' funding deadline:** the tip at their ack + 36 (S5).
- **Burial:** 3 blocks.

## 3. Schedule (US Eastern time; signet blocks about every 10 minutes)

The server restarts itself at about **03:30 UTC = 22:30 EST** (23:30 EDT). A step with live parties must end before 22:00 ET; the chain-only steps resume (section 5). The plan below starts on a weekday **D at 09:00 ET** (14:00 UTC); heights are what counts, the clock times are estimates.

| When (ET) | Blocks from the begin | What | Runs |
|---|---|---|---|
| D 08:30 | | Preflight (section 4); check the mempool at 0.1 sat/vB | all |
| D 09:00 | | S12 probe; nothing broadcast; minutes | s12 |
| D 09:15 | | Four coins of 100,000 sat paid to four new hosts (one funding command each) | s1a, s1b, s5a, s5b |
| D 09:30 to 10:15 | 0 | The coins confirm on both servers; lobbies, rounds, acks: **the begin** (tip B0) | s1a, s1b, s5a, s5b |
| D 10:15 to 11:00 | +1 to +4 | s1a, s1b: the funding confirms and is buried; everyone Live; every party stopped; the root kickoffs go out (s1a as a package) and confirm | s1a, s1b |
| D 16:30 | +36 | s5a, s5b: every member shows the creation abandoned; the host's spend of its input goes out | s5a, s5b |
| D 17:15 | +40 | s5a, s5b: the spend buried, members show it dead, ledger; **S5 done** | s5a, s5b |
| D 22:30 | | **Server restart.** Only s1a and s1b are waiting (chain-only). Start them again after 22:45 (section 5) | s1a, s1b |
| D+1 14:20 | +174 = L − 1 | s1a, s1b: the host's spends refused by both servers as non-final | s1a, s1b |
| D+1 14:30 | +175 = L | the spends sent; mined from L + 1 | s1a, s1b |
| D+1 15:10 | +179 | buried; the ledger; **S1 done** | s1a, s1b |

Nothing with live parties may be running at 22:30 ET. If the begin slips past **12:00 ET**, S5's live wait (6 to 7 hours) no longer ends before 22:00 ET: start s5a and s5b the next morning instead. (When life and s2d3 can run, their member steps take about an hour after burial and fit the same morning; their last host sweeps fall at D+1 about 14:30 ET, and the spare-liquidity sweep 144 blocks after the leaf confirms, at about D+1 11:00 ET.)

## 4. Preflight

1. `main` holds every Slice 1.5 piece; build the test build: `cmake -S . -B build-rel -DCMAKE_BUILD_TYPE=Release -DGZ_WERROR=ON` with the ccache launchers, then `cmake --build build-rel -j2 --target gazpacho-test gz-chain gz-chain-test`.
2. The dry run passes on that commit: `ctest --test-dir build-rel -R program_signet_dryrun` (with `GZ_BITCOIN_BIN` set; label `slow`, about 15 minutes).
3. `python3 -I tools/signet-milestones.py --list --chain signet`: the runs you are about to start say `ready`.
4. The funds record: the paying wallet's balance covers 4 × 100,000 sat plus fees; note its **next unused change index** (one per funding command; the funds record says which is next).
5. The mempool at 0.1 sat/vB (section 2).
6. Each run's `--out` is a new folder outside any clone, under the run area the coordinator names.

The command for one run (signet; `{address}`, `{sat}` and `{change}` are filled by the driver; nothing in it is a secret, the phrase file is read by the tool):

```
python3 -I tools/signet-milestones.py --chain signet --standing-approval \
  --program build-rel/program/gazpacho-test --chain-tool build-rel/ports/chain/gz-chain \
  --milestone s1 --kickoff package --out RUN_AREA/s1a \
  --fund-cmd 'build-rel/tools/gz-wallet-tx/gz-wallet-tx fund --network signet --in WALLET_1_PHRASE_FILE --to-address {address} --amount {sat} --change-index {change} --feerate 100' \
  --change-index N
```

Run each under `nohup` (or `tmux`), one change index per run. Without `--fund-cmd`, the driver writes `FUND-REQUEST.txt` and waits until both servers show the coin confirmed.

## 5. Restarts and resume

- Run the **same command on the same `--out`** to resume. The driver reads `state.json` and carries on from the last finished step: the root kickoff, the wait for L − 1, the non-final check, the sweep, the burial and the ledger all resume.
- The lobby, the round and the burial wait (`form`), and S5's live part, have live parties and do **not** resume. The driver refuses to resume them and says so (see section 6, "a step with live parties was interrupted").
- A regtest run never resumes (its chain is gone); give it a new `--out`.

## 6. Checks, and what to do when one fails

Every check is written to the run's `WALKTHROUGH.md` (time in UTC and ET, the tip, who, what, the txids) and the result to `results.json`. The amounts below are from the dry run on regtest with the same terms (section 8); on signet the txids are new, the amounts must match.

**s12**
- The probe: each server answers 400 (endpoint present) or 404 (absent). Record both. Nothing is broadcast.
- *Fails* (a server unreachable): run it again later; it costs nothing. A 404 is a result, not a failure: exits then go alone to that server.
- Steps 2 and 3 (a zero-fee parent from a host coin) run on regtest only: on signet they need a host-wallet builder for a version-3 parent (blank, section 9). Step 4 runs in s1a.

**s1a, s1b** (host + 3; amounts per factory)
- The coin: 100,000 sat. The funding: one transaction at 0.1 sat/vB, its fee about 16 sat; the factory output **82,811 sat**, the rest is the host's change (stays in the host's wallet: recover it, section 7).
- The root kickoff's txid equals the held tree's (`tree.txt`, node 0). s1a: sent as a package with its anchor-only child (S12 step 4: the 240-sat anchor spent by the child). s1b: sent alone; if both servers refuse it alone for its fee, the driver sends it as a package and records why.
- At tip L − 1: the host's tool refuses both root-output spends (`not-yet`); built anyway (`--test-sweep-force`) both servers refuse them as **non-final**.
- At tip L: two spends, lock time L, each about 130 vB and 13 sat; mined from block L + 1.
- The ledger (`tools/chain-ledger.py`, from both servers' confirmed transactions alone): 100,000 (the coin) = 16 (funding fee) + 17,173 (the host's change) + 82,811 (the factory output), and 82,811 = 17 (root fee) + 240 (anchor: left on chain in s1b, the child's fee in s1a) + 26 (two spends of 41,277 less 13 each) + **82,528 back to the host**; every root output spent once, by the host; no other tree transaction on chain. (Dry run: exactly these numbers.)
- *Fails before the funding is broadcast:* nothing is committed; the coin is in the run's host wallet. Recover it as S5's step 4 does (section 7).
- *Fails after the funding, before Live:* do not delete anything. The factory's coins come back only through the root kickoff and the timeout spends at L: resume the run (section 5) or, if `form` stopped, run the host's tool by hand on a copy of `PRIVATE/host` (section 7).
- *The non-final check fails* (a server takes the spend at L − 1): stop; that is a CRITICAL finding. The coins are not at risk (the spend pays the host).
- *A spend is not mined by L + 6:* rebroadcast it (resume the run); if a server's floor refuses 0.1 sat/vB, the other server's is enough.
- *The ledger fails:* keep everything; it is a finding to report. Never "fix" the totals.

**s5a, s5b** (host + 3, `--test-never-fund`)
- The funding is signed and held, never broadcast; it is never on chain.
- At tip ack + 36 every member shows the creation abandoned (`fund-report kind=3`).
- The host spends the planned funding's input to itself (`--test-spend-coin`, broadcast by the program); about 110 vB, 12 sat. Once buried, every member shows it dead (`kind=2`); nobody shows it Live.
- The ledger: 100,000 = the spend's fee + what it pays the host.
- *Fails before the spend:* the coin is still the host's; run the spend by hand (section 7).

**A step with live parties was interrupted** (the restart, a crash): the driver will not resume it.
- Before the funding was broadcast (no `funding_txid` in `state.json`): no coin is committed. Recover the host's coin (section 7) and start the run again in a new `--out`.
- After it: resume is refused, but the factory is on chain. Recover it by its timeouts with the host's tool (section 7). Record the run as failed.

## 7. Getting every coin back, and the funds record

Every run ends with its coins back in its host wallet; then **one sweep per host wallet back to the paying wallet** (wallet 1, its next unused receive index), at 0.1 sat/vB, logged in `FUNDS.md`.

- **By the run itself:** S1 brings the factory output back at L; S5 brings the coin back by the spend of the planned input.
- **The host's change** (S1: the coin less the funding): it stays in the run's host wallet.
- **By hand, if a run stopped:** the host's tool on a copy of `PRIVATE/host`: `gazpacho-test --data-dir COPY --role host --name host --network signet --chain-url ... --test-sweep HEIGHT` prints the root kickoff (`sweep-tree node=0 ... tx=`) and, from L, the spends (`sweep-spend`); broadcast them with `gz-chain --network signet broadcast HEX`. An S5 coin: `--test-spend-coin TXID:VOUT:AMOUNT:SCRIPT --test-never-fund`.
- **Back to the paying wallet:** the host wallet's coins (the S1 spends and change, the S5 spend) are swept to wallet 1 with the recovery tool the Slice 1 recoveries used, at 0.1 sat/vB. The anchors left on chain (240 sat each) are counted by name, not recovered.
- **`FUNDS.md`:** one section per run, in the form of the Slice 1 recoveries: the date, network, from, to, amount, txid, fee and vsize of every transaction (the coin in, the funding, the root kickoff and its child, the spends, the S5 spend, the sweep back), the block, and the totals check (paid in = back + fees + anchors left), by role and receive index, never a key or a phrase.
- **Then** delete each run's `PRIVATE/` by its exact path, only after its coins are back and logged; keep everything else of the run (it is the public proof, plan 6.3).

Spend, if all goes to plan (measured in the dry run): s1a 299 sat of fees (16 funding + 17 root kickoff + 240 the anchor-only child + 2 × 13 spends); s1b 59 sat of fees and the 240-sat anchor left on chain; s5a and s5b about 12 sat each; plus the four coins in and the sweeps back (about 15 sat each). About 900 sat in all. Capital in flight: 400,000 sat at most, back within about 30 hours.

## 8. The regtest dry run

`tests/program/signet_dryrun.py` (ctest `program_signet_dryrun`, label `slow`) runs the whole set above, in this order, through the same driver on a pair of regtest nodes of its own: **alpha** at a 0.1 sat/vB relay floor and **beta** at 1 sat/vB, peered, each behind an Esplora look-alike with a package endpoint, named as two operators (what the programs see on signet). Same terms, amounts, timelocks and fee rate; blocks mined instead of waited for. It also checks the driver's refusals: signet without `--standing-approval`, life and s2d3 on signet, a fee rate other than 0.1, `gz-chain-test` on signet, resuming a regtest run.

## 9. Not ready yet (each blocks a signet run of the milestone named)

- **life and s2d3 (S2, S3, S4):** the member's own path is published here from the host's held tree, a stand-in for P4's leave-alone call (#135, #136); the host's deeper sweeps (E − 15, H_leaf, the spare liquidity after 144 blocks) need P5's recover call (#181). On regtest the dry run publishes the paths and sweeps the root outputs, and the ledger lists the deeper outputs as left (`--allow-unnamed`, stand-in only). On signet those coins would stay in the tree: the driver refuses both until it uses P4 and P5.
- **S1's automated half:** the driver uses the host's test tool, which counts as the walkthrough half (plan 5.1); the automated half is P5's `recover/preview` and `recover`.
- **S1 steps 6 and 7** (`ended_how = host_timeout_recovered`, the members' classes): need P5's views.
- **S12 steps 2 and 3 on signet:** need a builder for a zero-fee version-3 parent from a host coin.

What the dry run measured for these two, for when they can run: **life** (host + 4) a 150,000-sat coin, a factory output of 82,811 sat, m1's four steps and m2's two own steps one block each, the host's sweep of the untouched root output (41,264 sat back) at L; **s2d3** (host + 9) a 350,000-sat coin, a factory output of **331,510 sat** (a four-output root kickoff, 253 vB), m2's five steps one block each, and the heights of its branch: E − 5 (depth 1), E − 15 (depth 2), E − 25 and H_leaf = E − 30 (depth 3).
