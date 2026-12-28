# Runbook: the Slice 1.5 signet milestone run (phase F)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Draft 2, 2026-12-09. Nothing in it has been run on signet.** Section 10 (the owner, 2026-12-09) widens the set to ten factories (F10 ends by the cooperative close, S14, #214) started together, each member of the largest on a path of its own; it **replaces** the set of sections 1 and 3 (whose per-milestone checks, section 6, still hold). The regtest dry run of the whole wide set passes with the same driver (section 8). The signet run waits until every Slice 1.5 pull request is merged; the coordinator starts it under the owner's standing approval (signet runs and recoveries, every coin recovered). Nobody else starts it.

**The host** (2026-12-19): the build server this runbook was written on is gone. Its node, run area, phrase file and daily restart are replaced as `docs/runbooks/signet-new-host.md` says: a host config (`--host-config`) names the node, the run area and the phrase file, and a spot machine's interruptions replace the 03:30 UTC restart of section 3 (chain-only steps resume as section 5 says).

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
| 6 | `life` | `life` | the full life: S2 at depth 2, S3, S4 | host + 4 | `--test-sweep`, `--test-sweep-force`, `--test-owed N`; then the host's own program sweeps the rest (P5) | yes (since P5, #181) |
| 7 | `wide` | `wide` | F1 of section 10 (replaces `s2d3`, S2 at depth 3): host + 9, nine paths | host + 9 | `--test-sweep`, `--test-sweep-force`, `--test-restore-from`; as life | yes (since P5, #181) |

Section 10 adds `s6`, `s9` and `s10` and starts every run at once.

Runs 2 to 5 start together, each from its own folder (plan 6.2: one host folder per switch; one factory per folder here, so that a failure in one never touches another's coins). Run 1 comes first because S12 decides whether exits need packages (plan 6.1).

Every party is a separate `gazpacho-test` process (the test build) on the build server, each with its own data folder under the run's `PRIVATE/`, and every party reads both public servers (`--chain-url`, two operators). Wallets, by role:

- **The paying wallet:** wallet 1 ("host") of the funds record. It pays each run's host its coin, and nothing else.
- **Each run's host:** a new wallet made by the driver in `PRIVATE/host`. It receives the coin, funds the factory and gets every satoshi back through its timeout spends or, in S5, through its spend of the planned input.
- **Members `m1` to `m9`:** new wallets in `PRIVATE/m1` ...; they are owed nothing (no channels in Slice 1.5) and hold no coin.

No key, phrase or passphrase is printed, copied or passed on a command line. The run's wallets use the test harness's passphrase file, which the harness makes per run and closes to others. **The passphrase itself is the harness's fixed test passphrase, which is in the public repository:** a run's wallets are protected only by `PRIVATE/` staying on the build server, unshared. They hold signet coins only, and only for the run.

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
4. The funds record: the paying wallet's balance covers the coins of the runs being started plus fees: for section 10's set, **1,300,000 sat** (F1 to F10; F1 and F2 run since P5, #181; F10 since the close, #214); note its **next unused change index**. Each run gets its own `--change-index`, assigned in order from that index, one per funding command (the runs' order in table 10.1), and each is logged in the funds record as it is used.
5. The mempool at 0.1 sat/vB (section 2).
6. Each run's `--out` is a new folder outside any clone, under the run area the coordinator names. The runs of one area share one tip reading (`.chain-tip.json` in the area): give them all the same area.
7. **Both servers answer this server**, the minute before the start: `curl -s https://mempool.space/signet/api/blocks/tip/height` and the same at `https://blockstream.info/signet/api`, each a height. If one does not (the 2026-12-10 stop: mempool.space stopped answering this server while the coins were being paid), wait and ask again; do not start the set into an outage. The driver survives one later (below), but the lobby, and every program start, waits for both.
8. **Lighter on the public servers** (the 2026-12-10 stop looked like a rate limit): `--poll-s 120` (the default: the driver and every program it starts read the servers every two minutes, and the drivers of one area read the tip once for all); pay the coins **one at a time**, with the wallet tool slowed and its scan small: `--pace 1500` (ms between its requests) and `--scan` just above the paying wallet's used indexes (FUNDS.md: its next unused receive and change indexes), not the default 20.
9. Optional, our own signet node as a third source (the coordinator's choice): `--node-rpc http://127.0.0.1:PORT --node-cookie PATH`, the node's RPC port and the path of its RPC cookie file, both given by the coordinator, or read from the host config's `node_datadir` (`signet-new-host.md` 3) (only the path is an argument; the driver reads the file at each call and never writes it out). The driver calls only read-only methods and `sendrawtransaction` (`getblockchaininfo`, `getindexinfo`, `getblockcount`, `getrawtransaction`, `getblockheader`, `scantxoutset`, `sendrawtransaction`); anything else is refused before it is sent, and a node on another chain stops the run at its start. Without a transaction index it answers the tip, the coin wait (`scantxoutset`), transactions in its mempool and broadcasts; with one, every transaction too. The programs still read only the two public servers.

The command for one run (signet; `{address}`, `{sat}` and `{change}` are filled by the driver; nothing in it is a secret, the phrase file is read by the tool). With a host config, `--out s1a` goes in its run area and `{phrase_file}` stands for WALLET_1_PHRASE_FILE (`signet-new-host.md` 3):

```
python3 -I tools/signet-milestones.py --chain signet --standing-approval \
  --program build-rel/program/gazpacho-test --chain-tool build-rel/ports/chain/gz-chain \
  --milestone s1 --kickoff package --out RUN_AREA/s1a \
  --fund-cmd 'build-rel/tools/gz-wallet-tx/gz-wallet-tx fund --network signet {servers} --in WALLET_1_PHRASE_FILE --to-address {address} --amount {sat} --change-index {change} --feerate 100' \
  --change-index N
```

`{servers}` passes the run's public servers to the paying tool, so it reads and broadcasts through the same servers as the run (`docs/runbooks/signet-new-host.md` 3.1). Run each under `nohup` (or `tmux`), one change index per run. Without `--fund-cmd`, the driver writes `FUND-REQUEST.txt` and waits until every source that answers shows the coin confirmed (the same outpoint on each).

## 5. Restarts and resume

- Run the **same command on the same `--out`** to resume. The driver reads `state.json` and carries on from the last finished step: the coin, the root kickoff, the wait for L − 1, the non-final check, the sweep, the burial and the ledger all resume.
- **The coin is paid once, ever, per run.** The request for the coin is written to `state.json` (`fund-requested`: the address, the amount, the time) **before** `--fund-cmd` runs, and its end after (`fund-sent`, with the txid it printed); then the coin itself (`paid`), all before any live party starts. No driver runs the funding command again on an `--out` that holds a request.
  - Stopped after `fund-sent` (a server silent past its patience, the reboot, a kill): the same command resumes and waits for the coin.
  - **In doubt** (the command exited non-zero, did not end within `--fund-timeout-s` (600 s; it is then stopped), could not be started, or the driver died while it ran): the driver stops with `STOP: check the paying wallet (FUNDS.md) before anything else`, the request's address, amount and time. A resume stops the same way. Check the paying wallet: if it paid **once**, resume with the same command and `--funding-checked` (the driver waits for that coin, still never paying); if it did not pay, start a new `--out`; if it paid more than once, recover the host wallet's coins (section 7).
  - More than one coin of the run's amount at the host's address stops the run before its lobby, the same way.
- The lobby, the round and the burial wait (`form`), and S5's live part, have live parties and do **not** resume (they start only after the coin is confirmed: `lobby-start` in `state.json`). The driver refuses to resume them and says so (see section 6, "a step with live parties was interrupted").
- A regtest run never resumes (its chain is gone); give it a new `--out`.

## 6. Checks, and what to do when one fails

**A server stops answering** (no connection, a dropped one, a timeout, a 429 or 5xx): nothing to do. The driver asks the other sources meanwhile (the other server, our own node if given) and the silent one again after a growing pause (15 s to 5 min), and logs it once when it goes and once when it is back (`WALKTHROUGH.md`; `net_outages` in `state.json`). Decisions use every source that answers: the lowest tip, one transaction, the fewest confirmations, the same coin. A broadcast goes to every source; one not reached is listed `unreachable`, not as a refusal. The ledger (the final proof) waits for both servers. A program refuses to start while none of its servers answers (`no chain source could be checked`) or while they contradict each other (`cannot read the chain tip: servers-disagree`); with one of several gone it starts waiting, and a host opens no lobby until a tip stands (`coins_unknown`). The driver starts each program (the lobby's, and every later start: the recovery, the close) only once both public servers answer; programs already running ride an outage out themselves. A server can still go between the driver's check and the program's own (mempool.space, 2026-12-13): the refused start is tried again, with a growing pause (15 s to 5 min), up to `--net-patience-s` (`start_refusals` in `state.json`); nothing of the refused program ran. The same for the host's tools (its address, the sweep, on a fresh copy each time). A lobby open answered `409 coins_unknown` (the host's wallet could not list its coin, or no tip stands yet) opens nothing, and is sent again once the wallet lists it (`open_refusals`); `funds_short` is final. The program checks every server it is given itself: it believes no tip until two operators agree on it.

**Our own server, and more than two** (`--own-esplora http://localhost:PORT`; `--server URL`, repeated, in order, for the public servers, default mempool.space and blockstream.info): our own mempool-electrs is put first, as the operator `this-machine` (the name the programs give every server on this machine), so it is asked first and takes packages first. Every operator is derived from its host as the programs derive it (`URL=NAME` only checks the name; a different one is refused), and a URL with a user or password is refused without being printed. Our server reads our own node, so it is **never** one of the independent operators: every program, gz-chain call and ledger needs two public operators. With two servers, both, as before. With more, each gets the servers that answer at that moment, if two public operators are among them: our server silent, the two public ones; mempool.space silent with only our server and blockstream.info left, the driver **waits** (one independent operator).

**The ledger** asks each request of every server with a limit on the whole answer (`--ledger-timeout-s`, default 30 s) and asks the same server again up to `--ledger-retries` times (the driver's default 4; `chain-ledger.py --retries` alone defaults to 0), a dropped connection mid-answer included; there is no limit on the whole ledger but the patience, and a ledger that cannot read a server after its retries is run again after a pause (D-signetrun-18: a server that hung ran into the old single 600 s limit and failed a run whose coins were all home). A lobby open answered `coins_unknown` is sent again after the host's next whole coin listing, at most the growing pause (15 s to 5 min).

**Starting the set gently** (`--start-gap-s SECONDS`, every driver of one run area the same): the drivers start their factories one at a time, from the host's start to the last member's join (a lock file beside the `--out` folders), and at least the gap apart. The coin waits and the funding are not gated. 300 s spreads ten starts over about an hour. If **no** source answers for `--net-patience-s` (6 hours on signet), the driver stops with `NetworkDown`: run the same command again (section 5).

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

- **By the run itself:** S1 brings the factory output back at L; S5 brings the coin back by the spend of the planned input; life and wide (F1, F2) bring back the untouched root outputs at L, then everything left in the tree through the host's own program (P5, #181), which the driver starts after the root sweeps and runs until nothing is left.
- **The host's change** (S1: the coin less the funding): it stays in the run's host wallet.
- **By hand, if a run stopped:** the host's tool on a copy of `PRIVATE/host`: `gazpacho-test --data-dir COPY --role host --name host --network signet --chain-url ... --test-sweep HEIGHT` prints the root kickoff (`sweep-tree node=0 ... tx=`) and, from L, the spends (`sweep-spend`); broadcast them with `gz-chain --network signet broadcast HEX`. An S5 coin: `--test-spend-coin TXID:VOUT:AMOUNT:SCRIPT --test-never-fund`. **Life and wide (F1, F2), what is left in the tree after the root spends:** first resume the run (the driver starts the host again at its `recover` step); if the driver cannot run, start the host's own program on `PRIVATE/host` itself (not a copy: it records its sweeps), with the arguments the driver gives the live host (`World.args` in the driver: `--data-dir PRIVATE/host --role host --name host`, the signet chain arguments, `--no-interface --test-engines 0 --test-commands`), and leave it running until every output of a confirmed tree transaction (anchors aside) is spent by its sweeps and they are buried (3 blocks); its log names each sweep (`exit-sweep-signed`) and each destination (`exit-destination-address index=N`).
- **Back to the paying wallet:** the host wallet's coins (the S1 spends and change, the S5 spend, and for F1 and F2 the P5 sweeps, paid to receive index 1 and up: every index an `exit-destination-address` line names) are swept to wallet 1 with the recovery tool the Slice 1 recoveries used, at 0.1 sat/vB. The anchors left on chain (240 sat each) are counted by name, not recovered.
- **`FUNDS.md`:** one section per run, in the form of the Slice 1 recoveries: the date, network, from, to, amount, txid, fee and vsize of every transaction (the coin in, the funding, the root kickoff and its child, the spends, the S5 spend, the sweep back), the block, and the totals check (paid in = back + fees + anchors left), by role and receive index, never a key or a phrase.
- **Then** delete each run's `PRIVATE/` by its exact path, only after its coins are back and logged; keep everything else of the run (it is the public proof, plan 6.3).

Spend, if all goes to plan (measured in the dry run): s1a 299 sat of fees (16 funding + 17 root kickoff + 240 the anchor-only child + 2 × 13 spends); s1b 59 sat of fees and the 240-sat anchor left on chain; s5a and s5b about 12 sat each; plus the four coins in and the sweeps back (about 15 sat each). About 900 sat in all. Capital in flight: 400,000 sat at most, back within about 30 hours.

## 8. The regtest dry run

`tests/program/signet_dryrun.py` (ctest `program_signet_dryrun`, label `slow`) runs the whole wide set of section 10 (the S12 probe and F1 to F10), started together (`GZ_DRYRUN_PARALLEL` at a time, default 3; `GZ_DRYRUN_ONLY=f1,f7` for some), through the same driver, each run on a pair of regtest nodes of its own: **alpha** at a 0.1 sat/vB relay floor and **beta** at 1 sat/vB, peered, each behind an Esplora look-alike with a package endpoint, named as two operators (what the programs see on signet). Same terms, amounts, timelocks and fee rate; blocks mined instead of waited for. It also checks the driver's refusals: signet without `--standing-approval`, the recovery's interruption switch on signet, a fee rate other than 0.1, `gz-chain-test` on signet, resuming a regtest run. F2's recovery is interrupted after the host's first sweep (`--test-interrupt-recover`, regtest only) and resumed from `state.json`: a recovery that is not complete is never recorded as done, so a resumed run starts the host again. About 20 minutes at three runs at a time.

**Network faults** (the 2026-12-10 stop), each in the whole-set run: **f3**: once its coin is asked for, both look-alikes drop every connection for 150 s (`--test-outage address:all:150`): the driver waits, sees the coin on both once they answer, and the run ends whole, every amount as without the fault. **f5**: the driver stops right after its coin is paid and recorded (`--test-restart-after fund-sent`) and starts again from `state.json`: the coin is asked for once and found. **The funding faults** (`tests/program/fund_stub.py` stands in for the paying wallet: it pays from the node's wallet, then): **f4** it fails (exit 1); **f6** it never ends (`--fund-timeout-s 20` stops it); **f8** it ends, and the driver dies before recording that (`--test-restart-after fund-cmd-returned`). Each run stops in doubt; the test, as the operator, resumes it with `--funding-checked`; the command ran once and the host's address holds one coin, read from the chain. **f10**: alpha's RPC is our own node (`--test-node-rpc`), the same 150 s outage hits its coin wait: the node alone shows the coin, the lobby waits for the servers, and alpha alone drops connections again for 60 s once the members have joined, while every party runs the round, the funding and the burial. Without a chain, the test also checks that `--node-rpc` is this machine only and that no wallet or control call can reach the node.

## 9. Not ready yet (each blocks a signet run of the milestone named)

- **S1's automated half:** the driver uses the host's test tool, which counts as the walkthrough half (plan 5.1); the automated half is P5's `recover/preview` and `recover`.
- **S1 steps 6 and 7** (`ended_how = host_timeout_recovered`, the members' classes): need P5's views.
- **S12 steps 2 and 3 on signet:** need a builder for a zero-fee version-3 parent from a host coin.

life and wide (F1, F2) left this list with P5 (#181, merged 2026-12-09): after the root sweeps, the driver starts the host's own program, whose exit engine sweeps everything left in the tree (section 10.3).

## 10. The wide set: every exit path at once (owner, 2026-12-09)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

The owner's request: run as many exit paths as possible on signet at once, with the members of one factory each taking a different path. This set **replaces** sections 1 and 3 (the old `s2d3` factory becomes F1). Every run starts together, from one preflight (section 4), each from its own `--out`. Sections 5 to 7 hold for each run as written. The regtest dry run of the whole set passes (section 8). **F1 and F2 run on signet since P5 (#181)**: after the host's root-output spends, the driver starts the host's own program, whose exit engine (P5) sweeps every output left in the tree to the host's wallet; the run ends with nothing in the tree. The other seven runs and the probe run as before.

### 10.1 The runs and their host folders

A fault switch applies to a whole process, so each switch has a host folder of its own. Here **every factory has a host folder of its own too**, including the factories without a switch (a deviation from "several factories per folder", reported in 10.8): a failure, a restart or a resume then touches one factory's coins only. A host folder is the `PRIVATE/host` of its `--out`.

| Run (`--out`) | Factory | `--milestone` | Plan | Parties | Depth | Host's switch (live process) | Coin | Factory output | Signet today |
|---|---|---|---|---|---|---|---|---|---|
| `s12` | | `s12` | S12 probe | none | | none | none | | yes |
| `f1` | F1 | `wide` | every member a different path (10.2) | host + 9 | 3 (two leaves at 3, seven at 2) | none | 350,000 | 331,510 | yes |
| `f2` | F2 | `life` | the full life: S2 at depth 2, S3, S4 | host + 4 | 2 | none | 150,000 | 82,811 | yes |
| `f3` | F3 | `s1 --kickoff package` | S1, the host disappears (and S12 step 4) | host + 3 | 1 and 2 | none | 100,000 | 82,811 | yes |
| `f4` | F4 | `s1 --kickoff alone` | S1 again | host + 3 | 1 and 2 | none | 100,000 | 82,811 | yes |
| `f5` | F5 | `s5` | S5, never funded | host + 3 | | `--test-never-fund` | 100,000 | none | yes |
| `f6` | F6 | `s5` | S5 again | host + 3 | | `--test-never-fund` | 100,000 | none | yes |
| `f7` | F7 | `s6` | S6 run B, the funding too late; the members refuse it | host + 4 | 2 | `--test-fund-after-blocks 45` | 100,000 | 82,811 | yes |
| `f8` | F8 | `s9` | S9, signing aborted after the partial signatures | host + 4 | | `--test-abort-after-partials` | 100,000 | none | yes |
| `f9` | F9 | `s10` | S10, an ack withheld | host + 4 | | none (m1: `--test-withhold-ack`) | 100,000 | none | yes |
| `f10` | F10 | `close` | S14: the factory ends by a cooperative close every signer signs; its txid and each member's amount in the report | host + 4 | 2 | none | 100,000 | 82,811 | yes, once #214 (the close) is merged |

The host's tool (`--test-sweep`, `--test-sweep-force`, `--test-owed N`, `--test-spend-coin`) is a separate process run on a copy of the folder; it is not the live host's switch.

### 10.2 F1: nine members, nine paths

The member at each tree position is known only once the tree exists: **the tree's member order is not the join order** (the dry run found process m4 at tree position 3). The driver therefore assigns roles after Live, from each member's own exit plan (the `exit-plan` lines it saved at Live, P4), checks that every plan is a different path of the host's held tree, and writes the assignment to `WALKTHROUGH.md` and `state.json` (`roles`). The owner's m1 to m9 are these roles, in this order:

| Owner's | Role | Which member | What it does | When (blocks from the begin) | Checks, to the satoshi |
|---|---|---|---|---|---|
| m1 | **S2** leaves alone early | the first member at depth 3 | P4's leave-alone: the preview (amount 0, one block a step), a confirm with another preview's id refused 410, then the confirm; its program sends root kickoff, the depth-1 kickoff, the depth-2 kickoff, the leaf kickoff and the leaf transaction, one level per block, each alone or as a package | from Live, about +5 to +15 (5 steps, about an hour) | its plan is the held tree's path; every step confirmed and sent by its own program; one level per block; `exit_ended`, no `unexplained_spend`; its leaf's channel and spare outputs (10,000 + 10,000 sat) on chain |
| m2 | **S3** the second exit on a shared path | the member sharing most of S2's path (its depth-3 sibling) | as S2, after S2's exit ended | about +15 to +25 | its program finds the 3 shared steps confirmed and sends none of them (U-2), only its own 2 |
| m3 | **S4** stays; swept at its height | a member under a root output S2's branch does not touch | online at the sweep (from L − 2) | L = E − 5 = +175 | its root output (82,811) spent by the host's spend at L: back + fee = 82,811 exactly; mined from L + 1; no `at_risk` or unexplained spend in its log |
| m4 | **OFF** offline; swept | a member under another untouched root output (a different one from S4 where there is one) | stopped at Live; started only after the host's spend is buried | started at about +182 | as S4, and it reads the chain after a day offline with no alarm |
| m5 | **CRASH** crashes and restarts mid-life | the next member | killed (SIGKILL) the moment S2's leave-alone is confirmed (202); started again a block later | during S2's exit | Active again from its own journal; nothing begun, judged or signed again; online at the sweep |
| m6 | **RESTORE** restores from its backup | the next member | its journal copied at Live (the backup); during the exits it is stopped and started from the backup (`--test-restore-from`), no replay fault | after S3's exit | a restore with a new epoch (never 0); signs nothing, starts no exit; **can still leave alone**: its leave-alone preview answers 200 with its whole path (asked, not confirmed); online at the sweep |
| m7 to m9 | **STAY** stay to the end | the rest | online in every phase: the exits, the sweep, the end | to about +182 | as S4 or, in S2's branch, as 10.3 |
| host | spare-liquidity sweep | | P5: S2's and S3's spare liquidity 144 blocks after each leaf transaction confirms (the project's delay, `lstock_delay`; see 10.8); the deeper outputs at E − 15, E − 25 and H_leaf | after the root sweeps are buried (about +182), until every leftover is swept and buried; the spare not before leaf + 144 (about +170 to +190) | the host's own program (P5, #181), started by the driver after the root sweeps: every output left in the tree swept to a receive address of its own, at 0.1 sat/vB, nothing left (10.3) |

"Online" on signet means the member's process runs through that phase. Members are owed nothing (X-7), so between phases they are stopped, and the server's daily restart costs nothing; a resumed run starts them again. A member in S2's branch that does not leave (CRASH in the dry run) ends with its output inside the tree until the host's program sweeps it (P5) at the end of the run.

### 10.3 Each factory: the txids the report lists, the checks, the recovery

All fees are at 0.1 sat/vB. The amounts are the dry run's (section 8); on signet the txids are new and the amounts must match.

- **F1** (host + 9, depth 3). Txids: the host's coin; the funding (16 sat); S2's five steps and S3's two own steps, each with its anchor-only child when sent as a package (240 sat each); the host's spends of the three untouched root outputs at L (13 sat each, 82,798 back each); the host's program's sweeps of what is left in the tree (P5). Checks: as 10.2, then `members.md`, one row per member: its root output, who spent it, the sweep's back + fee = the output, and for a member in S2's branch what its path left in the tree (its leaf's 10,000 + 10,000, or the output of the last confirmed step above it) and the host's sweep that took it. **The recovery (P5, #181):** once the root sweeps are buried, the driver starts the host's own program; its exit engine sweeps every output left in the tree (the leaves' channel outputs from H_leaf, their spare liquidity 144 blocks after the leaf, an untouched subtree's output from E − 15 or E − 25); the driver runs the chain on until each is spent and buried (step `recover`; it resumes by starting the host again). Each such sweep must spend only outputs left in the tree, pay one output to a receive address the host logged as its sweep destination (`exit-destination-address`), at 0.1 sat/vB; left = back + fees to the satoshi; then **nothing is left in the tree** (the driver fails otherwise), and the ledger's host group is the root spends plus these sweeps. The dry run checks that the outputs swept are exactly the members' remainders, each counted once. Ledger (the dry run of 2026-12-09; which member sits in S2's branch changes from run to run): **350,000 = 1,904 fees + 18,474 change + 329,622 back to the host** (248,394 by the three root spends at L, 81,228 by the host's program from the 81,277 left in the tree: S2's and S3's leaf outputs, 4 × 10,000, and the depth-1 kickoff's output above CRASH, 41,277; two sweeps, 13 + 36 sat), nothing left in the tree. Which members sit in S2's branch changes from run to run, so the dry run checks the total it computes from the members, not these numbers. Recovery: by the run; by hand only if it stops (section 7: start the host's program on `PRIVATE/host` again, or resume the run).
- **F2** (host + 4, the full life). The roles differ from F1's: S2 is the last member in tree order, S3 the member sharing most of its path, and the owed check (`--test-owed`) a member under the root's other output. Txids: the funding; S2's four steps and S3's two own steps, each with its anchor-only child when packaged; the host's spend of the untouched root output at L (41,264 back). Checks: S3 sends only its own 2 steps; at L − 1 the tool refuses everything and, with that member owed, refuses the output above it; then every member's root output is accounted for. Then the host's program sweeps S2's and S3's leaves (4 × 10,000), as F1. Ledger (dry run): **150,000 = 1,605 fees + 67,173 change + 81,222 back to the host** (41,264 by the root spend at L, 39,958 by the host's program from S2's and S3's leaves; two sweeps, 29 + 13 sat), nothing left in the tree. Recovery: as F1.
- **F3, F4** (S1): section 6, **s1a, s1b**. The members are started again after the host's spends are buried and read the chain with no alarm. Ledger: 100,000 = 16 + 17,173 change + 82,811; 82,811 = 17 + 240 + 26 + 82,528 back to the host.
- **F5, F6** (S5): section 6, **s5a, s5b**. Ledger: 100,000 = 12 + 99,988.
- **F7** (S6 run B: lifetime 72, wind-down 40, so E = the begin + 112; the funding held 45 blocks). Txids: the held funding (sent at ack + 45); the root kickoff (alone); the host's two spends at L = E − 5. Checks: every member shows the creation abandoned (kind 3) at ack + 36; the funding is on chain only from ack + 45; once it is buried the host reports it funded late (kind 4), and **every member refuses it**: funded, not live (kind 5, C11's late branch fails: `leave_by` = E − 66 = begin + 46 is below the burial + B + 1), never Live (kind 1 or 4), never dead. Then S1's checks. Recovery: the run itself, as S1. Ledger: as F4.
- **F8** (S9). The host is stopped the moment it cancels attempt 1 (after every member's partial signatures, before combining them), so attempt 2 never starts and no coin moves into a factory. Txids: the host's coin; its spend back to itself (12 sat). Checks: one plan and one attempt; nothing broadcast; each member ends attempt 1 Unfinished (sign outcome 2), then Abandoned after its unfinished deadline (an hour; on regtest the test build's `--test-unfinished-ms 20000`); attempt 1's funding is never on chain; the host's coin is unspent until the driver spends it back; each member's own chain view sees that spend buried, and its journal holds attempt 1 **Abandoned, then Dead**, with partial signatures released for that one round only, each tier once. Ledger: 100,000 = 12 + 99,988.
- **F9** (S10). Target = minimum = 4, so the host can neither fund without m1's ack (H1) nor start again without m1: no coin moves. Txids: as F8. Checks: m1 signs and drops its `round_ack`; the host broadcasts nothing; m2, m3 and m4 show the creation abandoned at ack + 36; nobody reports it Live; after the spend back each of them shows it dead (kind 2) and its journal holds the round Dead. Ledger: 100,000 = 12 + 99,988.
- **F10** (host + 4, S14, the owner, 2026-12-09; the close is `spec/close.md`, built in #214): the lobby, the round and the funding as F2, to Live; every party stopped (members are owed nothing), then the host and the four members started again (the host at the address its lobby named, its port from 20000 to 29999 (10.7): the members' journals reconnect there). Each member approves the close (`0x0704`, 200); the host closes at 0.1 sat/vB (`0x0705`, 202), and **every signer signs**. Checks, from the chain: one transaction spends the funding output, the rules' close: the funding its one input (nSequence 1), version 3, lock time 0, the host's output (P2TR) and the 240-sat anchor, its fee at 0.1 sat/vB of its size; the host's output pays the receive index its program took for this factory (its own wallet; the index is recorded for the sweep back, section 7); each member's amount in it is its balance, 0 sat in Slice 1.5 (owed nothing: no member output) and the host's is the rest; every party sends that same txid and records it buried at depth B with its own amount (`close-buried`); the root kickoff is refused by both servers, each answering `missingorspent` (its input is spent); no tree transaction ever on chain. Txids the report lists: the coin, the funding, the close. Ledger, every output named, no `--allow-unnamed`: 100,000 = funding fee 16 + change 17,173 + the close's fee 13 + the host 82,558 + the anchor 240 (dry run); the same expecting 1 sat more fails. Recovery: if the close is not signed, the factory is recovered as S1 (F3).
- **S12 probe**: section 6, **s12**. It broadcasts nothing on signet. The owner's "one small coin" belongs to S12 steps 2 and 3 (a zero-fee version-3 parent from a host coin); those still need a host-wallet builder (section 9), so the probe needs no coin.

### 10.4 Member and host behaviours: the switches

| Behaviour | How | Switch | Exists? |
|---|---|---|---|
| S2, S3: leave alone | P4's leave-alone commands (0x0701, 0x0702) | none | yes, P4 on `main` |
| S4, STAY: stay online | process runs | none | |
| OFF: offline | process stopped | none | |
| CRASH: crash and restart | SIGKILL from the driver | none (`--test-kill-at K` exists for storage writes; not needed) | |
| RESTORE: restore from a backup | the journal copied at Live, `--test-restore-from FILE` | `--test-restore-from` | yes |
| The host's spare and deeper sweeps | the host's own program, its exit engine (P5) | none (not a switch) | yes, #181 on `main` |
| S4's owed refusal | the host's tool, `--test-owed N` | `--test-owed` | yes |
| S5 | `--test-never-fund`, `--test-spend-coin` | | yes |
| S6 | `--test-fund-after-blocks 45` | | yes (P6b) |
| S9 | `--test-abort-after-partials`; the host stopped by the driver at the cancel | | yes (P6e); `--test-unfinished-ms` on regtest only |
| S10 | `--test-withhold-ack` on m1; target = minimum = 4 | | yes (P6f) |

No new switch is needed, and no safety check is changed to make a path happen.

### 10.5 Schedule (one start; heights count, clock times are estimates)

| When (ET) | Blocks from the begin | What | Runs |
|---|---|---|---|
| D 08:30 | | Preflight (section 4); the mempool at 0.1 sat/vB | all |
| D 09:00 | | The S12 probe; ten coins to ten new hosts, one funding command each, a minute apart, each with its own change index (section 4) | all |
| D 09:30 to 10:15 | 0 | Coins confirmed; lobbies, rounds, acks: **the begin**. F8's host is stopped at its cancel | all |
| D 10:15 to 12:30 | +1 to +15 | F1, F2, F3, F4: funding buried, Live, everyone stopped. F1: S2, CRASH, S3, RESTORE; F2: S2, S3. F3, F4: root kickoffs | f1 to f4 |
| D 10:30 to 11:30 | +4 to +10 | F10: Live, then the cooperative close signed by every signer, broadcast and buried; the members' amounts read | f10 |
| D 11:30 | about +8 | F8: the members' unfinished hour ends; the coin spent back; members show Dead | f8 |
| D 16:30 to 17:15 | +36 to +40 | F5, F6, F9: abandoned at ack + 36; the spends back; Dead | f5, f6, f9 |
| D 17:15 to 18:00 | +45 to +48 | F7: the funding sent at ack + 45 and buried; the members' verdicts; every party stopped | f7 |
| D 22:30 | | **Server restart.** Only chain-only steps wait; resume after 22:45 (section 5) | f1 to f4, f7 |
| D+1 04:00 | +106 to +111 | F7: L − 1 (non-final), L (the spends), buried | f7 |
| D+1 13:30 to 15:10 | +173 to +182 | F1, F2, F3, F4: from L − 2 the F1 watchers are started; L − 1, L, burial; F1's OFF started; ledgers | f1 to f4 |
| D+1 15:10 to 16:00 | +182 to about +190 | F1 and F2: the host's program sweeps what is left in the tree (P5); buried; ledgers | f1, f2 |

Every live step ends by about 18:00 ET, before 22:00. If the begin slips past 12:00 ET, F7's live part (about 8 hours) no longer fits: start F5, F6, F7 and F9 the next morning.

### 10.6 Totals

| | Amount |
|---|---|
| Coins paid in (capital in flight at the start) | 10 coins: 350,000 + 150,000 + 8 × 100,000 = **1,300,000 sat** |
| Committed to factories (locked until each L) | F1 331,510 + F2, F3, F4, F7, F10 5 × 82,811 = **745,565 sat** (F10's only until its close, an hour or two); the rest is change or never committed |
| Fees, the runs (dry run) | F1 1,904; F2 1,605 (each with its P5 sweeps); F3 299; F4 59; F5, F6, F8, F9 12 each; F7 59; F10 29 (the funding 16, the close 13, 124 vB): **4,003 sat** |
| Anchors left on chain (counted by name, not recovered) | F4 240, F7 240, and F1 and F2's anchors of steps sent alone (none in the dry run) |
| Fees, coins in and sweeps back | 9 payments of about 16 sat and 9 sweeps back of about 15 sat: about 280 sat |
| Fees, the host's P5 sweeps (F1, F2) | F1 49 and F2 42 in the dry run (two sweeps each, 0.1 sat/vB), inside the runs' fees above |
| Member processes | F1 9, F2 4, F3 3, F4 3, F5 3, F6 3, F7 4, F8 4, F9 4, F10 4: **41 members**, plus 10 hosts: **51 processes** at the begin |
| Server load | about 43 MB of memory a process (about 2.2 GB at the begin); mostly idle (each process reads both servers every `--poll-s`, 120 s since the 2026-12-10 stop, and the drivers of one area read the tip once for all: about 50 requests a minute to each operator at the begin, under 10 after noon; before, once a minute and about 100); the ten signing rounds at once are short bursts. Well under the 4 cores; it holds no heavy slot |
| Time | **about 31 hours** from the start (E = the begin + 180; the last spends are buried at about +182). F8 about 2 hours, F10 about 2, F5, F6, F9 about 7, F7 about 19. F1's and F2's sweeps of what is left (P5) end about an hour after the root sweeps are buried |

### 10.7 What the dry run found

- **The tree's member order is not the join order** (10.2); roles are taken from the members' own plans.
- **Plan 2.6 run B at host + 3 is not "every member Abandoned".** Its depth-1 member has `leave_by` = E − 50 = the begin + 62, so C11's late branch passes for it (live late, kind 4) while the depth-2 members refuse (kind 5). F7 therefore runs at host + 4, where every leaf is at depth 2.
- **A restored member leaves its Live factory's lobby seat out** (`lobby-left-out why=stale_epoch`, BD2), but keeps its exit plan: its leave-alone preview answers 200 with its whole path.
- **The leave-alone preview's `blocks` counts every step of the path**, including steps already on chain (S3's answer is 5 with 3 on chain). `local-api.md` 16.3 does not say which is meant.
- **A host started again listens on a new port unless told otherwise** (F10): a member reconnects to the address its JOIN named (its journal), not to `--connect`, so a restarted host on another port is never reached (`send-dropped why=not-connected`; the close cancelled, reason 4, a deadline). The driver now records the host's port at the lobby and starts it there again. On signet the host's listen address must likewise stay the same for a factory's life.
- **The host's lobby port is not taken from the ephemeral range.** A port the kernel hands out for outgoing connections (`/proc/sys/net/ipv4/ip_local_port_range`, 32768 to 60999 on the build server) can be held by one of the run's own HTTPS requests when the host starts again an hour later (F10) or a day later, across the 03:30 UTC reboot (F1's and F2's recovery, P5). The driver therefore picks each host's lobby port from the fixed range **20000 to 29999**, minus any part of it the kernel's ephemeral range covers (read at the lobby). It checks that the port is free, starts the scan at an offset taken from the run's folder so that runs started together differ, and records the port in `state.json`. Before each later start of the host, it checks again; if something holds the port, it waits a minute and then stops with `host port N busy … retry this step once the port is free`. Nothing is started, signed or sent: the step runs again later. No system setting is changed.
- **The host's tool is given a height and does not read the chain.** A non-final check made after the tip has passed L − 1 would send final spends early. The driver now checks the tip first, and fails the check rather than send.

- **One server that stops answering stopped every run** (the signet run of 2026-12-10, and the early run of 2026-12-09 four times). mempool.space stopped answering this server while the coins were being paid; the drivers' coin wait and tip reads let the error through, and the lobby had already been recorded, so the runs could not resume. Since then: every read and broadcast is retried and fails over (section 6), the lobby is recorded only after the coin is confirmed and the coin request is recorded so a resume never pays twice (section 5), and the load on the public servers is halved (section 4). The dry run drops both look-alikes' connections for 150 s in two runs and restarts a driver in a third (section 8).
- **After an outage, one passing disagreement can hold a program for 300 s** (F10, the full dry run). Alpha was down while the host broadcast the funding; beta refused it (its 1 sat/vB floor), and the host sent it again once alpha answered. On its first full pass after that, the host met `servers-disagree` once, most likely a transaction confirmed on one look-alike and not yet on the other, with both at one tip when the tips were compared (`ports/chain/multi.c`, `tips_show_lag`). The host's backoff had grown during the outage, and it is reset only by a pass with no failure, so the next try came at the cap of 300 s. The members, which met no such disagreement, were Live at the burial. On signet, with a block every 10 minutes, this costs at most five minutes. In the dry run, where the driver waited 120 s, it failed the run. The driver now waits up to 330 s without new blocks once some parties are Live and others are not.

### 10.8 Design decisions

- `[DEVIATION] Decisions use the sources that answer` — the driver before 2026-12-10: every configured server must answer ("a height is reached when all agree") — options: wait for every server / use those that answer, at least one — **those that answer**: the lowest tip, the one transaction, the fewest confirmations and the same coin among them; one server down no longer stops a run. Three places still need both public servers: every program's start (a program refuses to start without them), the ledger (the final proof), and the tip used before an early send is read fresh, never from the shared file — revisit if a server is seen answering wrongly rather than not at all (the programs compare servers themselves; a lying server is S13's case).
- `[OPTIONS] Our own signet node as a third source` — the coordinator (2026-12-10): fail over to our own node "if the runbook allows" — options: none / optional, read-only plus `sendrawtransaction`, through its RPC on this machine / required — **optional** (`--node-rpc`, `--node-cookie`, section 4 step 9): the coordinator gives the port and the cookie file's path; the driver checks the node's chain, calls only the listed methods, and never touches the node's folder or settings. The programs still read only the public servers — revisit if the coordinator wants it on by default, or the programs to read it too.
- `[OPTIONS] The read interval and one tip reading per area` — the programs' default: every 60 s; one driver one reader — options: a poller process shared by the drivers / a tip file shared by the drivers of one area, read once per half `--poll-s` / nothing shared — **the file**: simple, no new process; with the driver's and the programs' interval at 120 s it halves the load. Each driver still asks for its own transactions — revisit if the servers still limit this server at 120 s.
- `[OPTIONS] How long the driver waits with no source` — options: forever / a patience, then stop resumable — **6 hours on signet** (`--net-patience-s`), then `NetworkDown`; every recorded step resumes. Before the lobby nothing is committed; after it, the programs act on their own deadlines whatever the driver does — revisit if an outage of more than six hours is seen.
- `[DEVIATION] The funding command runs once per run, ever` — runbook 4: the driver runs `--fund-cmd` (review H1 of #230: it could run twice) — options: retry it / record the request first and stop on any doubt — **record first, stop on doubt**: the request is on disk before the command runs; a failure, a timeout or a death mid-command stops the run with the request's details; only the operator, after checking the paying wallet, resumes it (`--funding-checked`), and even then the driver only waits for the coin; a second coin at the host's address stops the run before the lobby — revisit if the wallet tool gains an idempotent "pay once" mode (`--expect-txid` is close).

- `[OPTIONS] F10 closes after a restart` — close.md 7.3 (a member that restarted is sent the same `close_check` again) / the slice15_close test (S14a restarts every party after Live) — options: close with the parties left up from the round / stop everyone at Live (X-7: a stopped member is the normal case) and start them again for the close — **start them again**: it is the signet day's shape (F10's close is in the 10:30 slot, after the morning's lobby), and it tests the restart path — revisit if the close is to be shown without a restart as well.
- `[UNCLEAR] The close table (GZ_NODE_CLOSES)` — 16 entries per program since #214's fix round (revcl2b M1; 4 before), an idle entry given to another factory — no choice: the set runs one factory per host process (below), so at most one close per process; F10 is the set's only close — revisit if one host is to close more factories at once than its table holds.
- `[UNCLEAR] When the host takes a leaf's spare liquidity` — the designer (1143/1): the host "can reap their output on the state transaction via the L & CLTV branch" once the timeout ends; "144 blocks after a leaf transaction confirms" is the project's (plan 1.5, `lstock_delay`; P5's design) — no choice here: the driver lets the host's program (P5, #181) take the spare when its engine does — revisit if P5's delay changes.

- `[DEVIATION] One factory per host folder` — owner: one folder per fault switch, several factories per folder where no switch is used — options: one host process with several lobbies (F1 to F4 and F9) / one each — **one each**: isolation (a failure or resume touches one factory's coins); the driver resumes per folder; nine host processes cost little — revisit if the owner wants the multi-lobby host itself tested on signet (then F3 and F4 first, same timeline).
- `[OPTIONS] F7 at host + 4, held 45 blocks` — plan 2.6: host + 3 held 45 — host + 3 held ≥ 60 (a live host until about 21:00 ET) / host + 4 held 45 — **host + 4**: every member refuses, the live part ends by 18:00 — revisit if a depth-1 member's late branch is to be shown (it passes: a separate run).
- `[OPTIONS] F8 and F9 move no coin into a factory` — plan 2.9 and 2.10: attempt 2 funds — F8: stop the host at the cancel; F9: minimum = target — **as chosen**: the owner's "no coin moves"; the Dead verdicts come from the host's spend of its coin — revisit when S9's attempt 2 (H11) or S10's restart without m1 is wanted on signet: one more factory each, about 30 h.
- `[UNCLEAR] The S12 probe's "one small coin"` — the probe broadcasts nothing; steps 2 and 3 need a builder — **no coin** — revisit when the builder exists.
- `[UNCLEAR] The restored member's lobby seat` — BD2 leaves a stale seat out; the exit plan stays — **recorded, checked that it can still leave** — revisit with the storage and K1 owners: should a Live factory's seat survive a restore?
