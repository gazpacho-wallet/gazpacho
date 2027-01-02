# Runbook: the signet payment run (`--milestone pay`)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**2027-01-01. It has never run on signet, and cannot yet:** every build refuses a solo factory's funding by name, `exit-plan-refused-tree`. `--list --chain signet` says so, and the driver refuses `pay` there. The change that opens the switch in the test build sets the milestone ready (`MILESTONES` in `tools/signet-milestones.py`).

The run is that of `docs/design-2026-12/SOLO-PAYMENT-RUN.md`, on a chain whose blocks nobody here makes: a host and three members fund a solo factory, pay each other, reach the end date, and everyone is paid. The driver is `tools/signet-milestones.py --milestone pay`; its steps are in `tools/signet_pay.py`. What `slice-1.5-signet.md` says of servers, outages, the paying wallet and the run area holds here too.

## 1. Before the run

1. Four wallets, made over the program's own interface by a person: folders `host`, `m1`, `m2` and `m3` in one place, all with one passphrase, each empty of coins. Each one's 24 words written down, and **checked in the program** (its backup check). The driver reads only whether that check was done.
   Start `gazpacho-test` for it **with `--test-engines 0`**, as the driver does: a member's folder made without it does not start again with it (`start-storage-corrupt`).
2. The passphrase in a file closed to others. Give the driver its path, never the passphrase.
3. The paying wallet's command for the host's coin (`slice-1.5-signet.md` 5).

```
python3 -I tools/signet-milestones.py --chain signet --standing-approval --milestone pay \
    --program BUILD/program/gazpacho-test --chain-tool BUILD/program/gz-chain --out NAME \
    --wallets DIR --passphrase-file FILE --fund-cmd "..." [--ending gone]
```

**The same command resumes the run**, after any stop of the driver, of a program or of the machine.

## 2. What it refuses before the first coin moves

| Name | When |
|---|---|
| `WRONG-CHAIN` | a server's block 0, or a wallet's network, is another chain's |
| `NOT-THE-CAPPED-TEST-BUILD` | the program is not `gazpacho-test`, has no test options, or the sources beside the driver have another cap |
| `CAP-ABOVE-10000` | `--cap-sat` above 10,000; and, before the first balance, a member's program that would take 10,001 |
| `TOO-FEW-COINS` | `--fund-sat` under 8,003,157, what the lobby's opening asks at these terms |
| `FEE-RATE` | another rate than 0.1 sat/vB without `--fee-rate-asked`; any outside 0.1 to 10 |
| `END-DATE-TOO-NEAR`, `END-DATE-TOO-FAR` | lifetime and wind-down together under 144 blocks, or over 1,008; the date itself is held to the terms again once the round is signed |
| `BACKUP-NOT-CONFIRMED` | a wallet whose words were never checked |
| `NO-WALLETS` | a folder missing, of the wrong role, or not opened by the passphrase |

## 3. The steps, and how the coins come back from each

Each step is saved in `state.json` as it ends. What could be done twice is saved before it is done: the request for the coin, the lobby's terms, each payment's invoice. At every stop the driver prints the sentence for its step; `RECOVERY.txt` holds it too, should the machine stop.

| Step | What | If the run is given up there |
|---|---|---|
| `preflight` | the refusals | nothing was moved |
| `coin` | the host's coin, asked for once, 3 deep | the host's first receive address: its 24 words, in any BIP 86 wallet |
| `opening` | the lobby, the round, the funding | as `coin` until the funding is sent; then as `live` |
| `live` | the funding 3 deep, every party Live | see below |
| `terms` | every party's end date, the cap asked of every member's program, the channels | see below |
| `pay-01` to `pay-12` | the payments, one a step | see below |
| `shut` | a payment one block past the last height is refused | see below |
| `end` | the host publishes every latest state, or (`--ending gone`) is stopped for good and the members' programs send the distribution | leave the programs running until every commitment is 3 deep |
| `received` | each member's own program, started again, shows its coin | a member's coin: its own words. The host's outputs: see below |
| `sum` | every satoshi, by two counts | as `received` |

**From `live` to `shut`:** start the four programs on their folders (the same command does) and leave them running past the end date. The host publishes each member's latest state by itself. If the host never comes back, each member's program sends the distribution at the end date and each member gets a third. With no program running nobody is paid until one runs again.

**The host's own outputs** are to keys only its own program can spend, 144 blocks after the commitment. No build sweeps them yet. Keep the host's folder and words.

**An ended run** (`CHANNEL-NOT-TAKEN-UP`, section 4): the coins are in the factory. No driver starts a program of it again. A person decides: with a build that holds the records of a channel a start did not bind, start the four programs on their folders and leave them running past the end date. At most the cap, 10,000 sat a channel, of a payment that was under way can be lost.

## 4. While it runs

- **A start that does not bind a channel ends the run.** If a program says `chan-bind-refused`, `chan-terms-refused`, `chan-index-refused` or `chan-parked` of a channel that has held a payment, or may have, the driver stops as `CHANNEL-NOT-TAKEN-UP`, and the same command refuses by that name from then on (run condition 8).
- **No program is stopped while a payment is under way** in any journal, or for 30 seconds while one may have been ordered and no journal shows it: not for a restart, not at `Ctrl-C` or `SIGTERM`, not at a refusal, not when a new driver finds the programs of a killed one. The driver says what it waits for; the wait ends with the payment, or after the 64 blocks one can last. Do not stop a program, or the machine, by hand meanwhile. `kill -9` of the driver leaves the programs running, and the same command takes over from there.
- It waits by height, with no clock limit. Every half hour it says what it waits for, the height it needs, the tip, and how long ago the last block came. Only the chain servers' silence for `--net-patience-s` (6 hours) can end it, and only before the programs run; after that it waits on.
- **The wallets stay open for the whole run.** The driver runs the programs without their interface, so the idle lock (15 minutes) never starts, and their keys are in memory for days. Whoever can use that machine can use those wallets: test coins alone, and words made for this run.
- A program that ends is started again on its folder, five times in a step; then it stops as `PROGRAM-KEEPS-ENDING`.
- A reorganisation is logged. What was buried is waited for again. Nothing is funded or paid again, and the driver itself never broadcasts: a program sends its own transaction again.
- `--gone NAME` goes on without a party whose program or folder never comes back. Its payments are left out. Its channel is held to the ledger at the host's end, and its coin is counted on the chain.
- `TOO-LATE-TO-PAY`: the end date came too close. `--skip-payments` lets the factory end; that run is not called good.
- `FundDoubt`: the driver stopped while the paying wallet was asked. Look at that wallet, then go on with `--funding-checked`.

## 5. What it leaves

| File | What |
|---|---|
| `WALKTHROUGH.md` | every step, wait, check and coin, with the time and the tip |
| `COINS.tsv` | one line for each output funded, received or spent, each fee, each anchor a stranger took, each spend a reorganisation took out of its block (`unburied`) or off every server (`undone`); last the sum |
| `ledger-pay.txt` | the second count, by `tools/chain-ledger.py` |
| `RECOVERY.txt` | where the run is, and how the coins come back from there |
| `PRIVATE/` | the programs' logs, the invoices, the programs' process ids. **Not to be shown:** the logs hold signed commitments |

The run is good only if the coin equals the outputs left, the fees and the anchors taken, to the satoshi, by both counts, each output belongs to somebody named, and each holds what the payments say. Anything else is `SUM-DOES-NOT-COME-OUT`, and the run is not called good.

## 6. What its tests show, and what they do not

| Test | Programs | Shows |
|---|---|---|
| `program_signet_pay_life`, `_stops`, `_gone`, `_chain`, `_refusals`, `_condition8`, `hostile_signet_pay_missing` | **played** (`tests/program/played_party.py`) | the driver's whole life, on real transactions on a regtest chain it does not mine |
| `program_signet_pay_opening` | real | four wallets made and checked, the driver stopped twice in the opening, the host's refusal of today by name |
| `program_signet_pay_payments` | real, over the stand-in factory | the driver's payment steps, programs killed inside them, its state taken up again; a payment under way seen in the real journals, and no program stopped meanwhile |

**No test has made the real program refuse a channel at its start:** the four lines are the source's (`core/node/`), said there by a played program.

**No test has run `live`, `terms`, `shut`, `end`, `received` or `sum` over the real program.** A played program says what this driver expects to read; the real one may say it differently. When the switch opens, `signet_pay_test.py life` over the real program comes before any signet run.

Two things the real run needs that this base does not have: a test build that prints `pay-test-invoice decoded=` without `--test-pay-live`, and one that charges the terms' fees (`SOLO-PAYMENT-RUN.md` section 6, requests 1 and 2).
