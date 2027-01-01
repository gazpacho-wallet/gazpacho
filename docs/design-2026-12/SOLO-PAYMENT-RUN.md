# The stage 1 run: what its script checks, what it cannot see, what it waits for

2026-12-31, job payrun (piece P9, first half); 2027-01-01, job fix461: the cures of its first review (M1 to M6, the lows). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. FAST lane: tests and test tools only. The cures are not yet reviewed.

| File in `tests/program/` | What it is | Has it run |
|---|---|---|
| `solo_payments_regtest.py` | The run: a host and three members over a real solo factory. Two endings, each a test of its own: `program_solo_payments_stays_regtest`, `program_solo_payments_gone_regtest` | **Only to the host's refusal to fund the factory.** Everything after that has never run on a factory |
| `solo_payments_dry.py` | The two endings' own code, from the last payment to the last check, over a made-up factory: once right, then with one thing wrong at a time | Yes. It shows that the run can pass and can fail; it says nothing about the programs |
| `run_dates.py` | The dates of run 1 as arithmetic, held to the constants in the sources and to the table of `spec/exit.md` 4.4a, copied there by hand | Yes |
| `pay_steps.py` | The payments, kills and refusals, one step at a time | Over the stand-in factory, by `solo_payments_rehearsal.py`; never on a real one |
| `pay_ledger.py` | The expected ledger, and what a program may have sent | Against made-up programs and a made-up chain with planted errors, by `pay_ledger_test.py` |
| `own_commit.py` | A member's own commitment, read from its journal and built again by `tools/channel_ref.py` | In the rehearsal, on real journals of the stand-in's leaf-pair channels; the solo form in `pay_ledger_test.py` only |
| `pay_wallet.py` | The questions to each party's own wallet: its words, its API, and Bitcoin Core with its words | On a node with real programs, by `pay_wallet_regtest.py` |

The script takes one of two options while a lock is shut. `--until-the-switch` (today): it passes only at `exit-plan-refused-tree` at the host. `--until-payments` (for P5b to put in its place): it passes only when the factory lives at zero, every channel has its terms and its `channel_ready` at both ends, and the first invoice is refused, `not_live`. P6 takes the option out.

**Without an option the run cannot pass yet even on a good factory: it ends with three failed checks named `MEMBER-WALLET-API`, one a member** (request 4). That is meant. They are not to be taken out to make the run pass.

## 1. The dates of run 1

Heights before the end date E, for the run's tree (m1 at depth 1, m2 and m3 at depth 2). `run_dates.py` works them out; its test holds them for every start of the host's recovery a legal plan has.

| Height | What |
|---|---|
| E - 77, then E - 76 | m2 pays m3, the host pays m2 and m3: paid at the first, `too_close_to_end` at the second |
| E - 71, then E - 70 | m1 pays m2, m3 pays m1: the same |
| E - 65, then E - 64 | The host pays m1: the same |
| One before the notice's first start | All six are refused once more, still by name. Nothing has spent the funding |
| E - 36 to E - 28 | The host may start (its wind-down; no later than m2's and m3's last start, E - 28) |
| E - 2 | Every commitment is in a block |

A payment stops long before the stop dates (E - 28 to E - 40), because its expiry, 40 or 46 blocks and 3 more ahead, may not pass the payer's last start. The first form of this script tried everything once at E - 28, where the host may already have started, and then asked that it had not: no factory could have passed it.

## 2. What a faulty wallet could do that the script would not notice

| Step | Closed by a check | Still open |
|---|---|---|
| Every step | A program that ended, with status 0 too. Two ends that agree on a wrong number: the ledger is the test's own. Two ends that show one balance and hold different transactions. A right balance over a wrong commitment, **the member's own too**: both are compared output by output; the keys are the same at both ends and never change; no payment is pending on either; version, lock time and sequence | The journals and the running programs are two readings by the same program's code. The member's own commitment is read from its journal, not from what it would send (request 5). Its HTLC transactions are not read: nothing is pending when it is compared. Its signature is checked at the end of run 1 only, when the output it spends is on the chain |
| Start | A coin in a wrong place: funding to the satoshi, three outputs, two of one transaction. **The change**: a script the host's own words give, and the one coin in its wallet. **The funding's fee**: 0.1 sat/vB rounded up, to the satoshi. **E**: within what the terms give at the height of the proposal | The members' depth is read from the channels' outputs, not from the terms. E may be wrong by up to 48 blocks inside those bounds. The bounds come from the same specification as the programs |
| First balances | A host that pays twice, or an invoice paid already. Dust: a balance of 200 sat is an output of 330 on both commitments | That the record was saved before the send: `program_hostpay` has that. Dust at the end: nobody ends the run below 330 |
| Payments | A fee other than the terms'. A payment nobody ordered | A payment offered twice and taken back once before the comparison. That the payee kept the preimage, and the payer the proof. Time: a step may take a minute and a half |
| Kills | A payment lost, paid twice, or credited at one end only, at three moments, each after a send | Every other moment: section 3 |
| Refusals | A refusal that saves a record or moves a satoshi. The cap exactly: m1 is filled to 10,000, paid and forwarded, and one satoshi more is refused at the host that pays and at the host that forwards | Something saved elsewhere than in the payment records. The forward's refusal is the general code `0x1007`: that the cap was the reason follows from the payment before it alone. An invoice above what the payee can take, given as its string |
| The last payments | A stop that comes a block early or a block late, for six pairs of payer and payee. The dates the programs print against those worked out here. The `c` of each invoice | In every pair the payer refuses first, so the host's refusal to forward and the payee's refusal to take are never reached: the unit tests have them. New invoices are still issued after the last payment: nothing in the run judges that. The three pairs of members the other way round |
| Run 1, the end | An older state published, or sent and never mined, **alone or in a package**; a log that says nothing. A start before the date in the notice. A commitment too late to be buried by E. Another coin that pays a child's fee, the host's or a member's; each transaction's own fee. A child may burn the anchor of its own parent and nothing else | How many steps were a block late: each moves 240 sat from an anchor to fees, and the run takes either (D-fix461-3). That the host's outputs are the host's: they are to keys of its channel, equal in both journals, not derived from its seed. That the host can sweep them: 144 blocks later, after the run |
| Run 2, the end | A wallet that does nothing while another's transaction pays it: each of the three, the locked one too, must have sent the distribution, and nothing else but its anchor's child | What a wallet says it sent is its own log; the chain server does not name its callers |
| A member's own wallet, both runs | An output to a script its words do not give; a coin its words cannot spend; a wallet that, started again, does not open, does not find the coin in its scan, or does not show the amount and that coin alone | That the **program** can spend it: no build has a send call (`spec/local-api.md` 18, 1.0.0), so Bitcoin Core does it from the words. That the address was the wallet's own before the round: a member's `POST /wallet/address` answers 501. How the member's walk says it ended (section 4, #460) |
| The two ledgers | An output in no named group, a wrong total, a fee or anchor too many, a transaction nobody named | Coins outside the funding: a host that spends its change after the run has looked at it is not followed |
| Who runs it | No program was given `--test-pay-live` | **A dishonest, closed member.** The tester runs all four programs; nothing here says what a member with changed code could do. The signer's own refusals (#465) are never met. The owner's answers and the version saved at Live are not asked for |

The clock: a program that sees no block stops the run (`regtest_kit.RunClock`), but one that ended with status 0 is passed over there; the script's own assertion covers it, the helper is unchanged.

Ordinary CI counts a skip (no `bitcoind`, exit 77) as a pass; `deep-checks.yml` refuses one.

## 3. Kills the run does not make

Most important first. All of them wait for a factory; the unit tests' kill matrices have most of them without a chain.

1. The host after the payee's fulfil has reached it and before it passes it to the payer: it has paid and not collected.
2. The host in its recovery: after the notice, after the root, between the root and a commitment, after a commitment is sent and before it is mined; and between the two saves of its plan.
3. A member around E: down at E and started after it; killed after it has sent the distribution.
4. The host after its add to the payee and before its signature; the payer after its signature; the payee after its revoke and before its fulfil.
5. The host in the middle of its own first payment (`program_hostpay` has it over the stand-in); any party while a payment is failed back.
6. Between a save and its send: the tool has no such point. All four killed with a payment under way: today they are idle.

## 4. What changes here when each pull request lands

Line numbers are those of this branch.

**#460, the member's end-date walk**

| Change | Line |
|---|---|
| Say by name what each member may send in run 1. Today: the tree's steps and their children, and it may be nothing | `solo_payments_regtest.py:251` |
| Assert by name how each member's walk ended, in both runs | after `solo_payments_regtest.py:233` and `solo_payments_regtest.py:292` |
| Kill a member before, at and after E (section 3, item 3) | `solo_payments_regtest.py:284` |

**#462, payments on**

| Change | Line |
|---|---|
| Take `--until-payments` out | `program/CMakeLists.txt`, the `foreach(ending` |
| Nothing for requests 1 and 2: it answers both, the `decoded=` line in every test build and the terms' fee. If the fee is not charged the run fails at m1's first payment | `pay_steps.py:163` |
| A ninth signing round: nine rounds, a start, then a payment (the review of #462, L2). Not written: it needs a lobby that fails eight times | `solo_payments_regtest.py:309` |
| A channel whose output is spent is stopped: expect `not_live` from then on, and ask for it once the root is in a block | `solo_payments_regtest.py:231` |
| The watch the host puts off holds a member's payments: if that shows as a refusal here, `linked()` must wait for it | `pay_steps.py:87` |

**#463, a member pays once**

| Change | Line |
|---|---|
| One member makes more than 16 payments, then its first invoice is given again: `already_paid` or `maybe_paid`, and nothing moves | after `pay_steps.py:288` |
| `forged()` invoices pass in the decoded form only. Give at least one payment as its string | `pay_steps.py:305` |
| Invoices of 7 days sit just under its bound of 7 days and one hour: no change | `solo_payments_regtest.py:165` |
| If it renumbers the channel records or grows the saved state, `own_commit.py` refuses to read it, by name | `own_commit.py:23` |

**#464, the preparation: merged into this branch**

| Item | State |
|---|---|
| `test-broadcast-package` is read, parent and child | Done, `pay_ledger.py:48` |
| Its figures for run 2: no anchor left, 261 of fees | Done, `solo_factory_regtest.py:312` |
| Its section 10 for each member, after a restart | Done but for the address asked from the API before the round (501 today) and the API's amount (request 4), `solo_payments_regtest.py:195` |

**The change that opens the switch** puts `--until-payments` for `--until-the-switch` in the `foreach(ending` of `program/CMakeLists.txt`. `program_solo_factory_regtest` mines the same blocks twice in one test of 1,800 s; at the pace measured here, 2.3 s a block, that is about 25 minutes: split it in the same way or give it more.

**The later signet run** is another script over the same steps.

| Change | Line |
|---|---|
| No mining and no moved clock: `block()`, `to()`, `bury()` and `RunClock` need a form that waits for real blocks. 288 blocks are two days: the script must go on after its own restart | `solo_payments_regtest.py:108`, `solo_payments_regtest.py:318` |
| Two servers, without `--one-server`; reorganisations | `solo_factory_regtest.py:276` |
| Real fees: fees for each transaction, not fixed totals; strangers take anchors, which `chain_end()` refuses today | `pay_ledger.py:276`, `solo_factory_regtest.py:70` |
| The coin is not 10,000,000 sat: amount and change from the wallet | `solo_factory_regtest.py:74` |
| Invoices expire in real time | `solo_payments_regtest.py:165` |
| The words here are BIP 39's public test phrases: anybody can take a coin paid to them. New ones, kept private, as are the logs, which hold signed commitments | `pay_wallet.py:36` |
| All four programs are run by the tester | - |

## 5. Time

One ending mines about 320 blocks at 2.3 s (measured with the four programs at a load of 6) and makes some 40 comparisons: about a quarter of an hour, under a limit of an hour. The two tests and `program_solo_factory_regtest` take a large part of the 110 minutes `deep-checks.yml` has for the node tests.

Waits lengthened for a loaded runner: 30 s for the decoded invoice (5), 10 s for a refusal's name (1), 90 s for the comparison (40). A wait that is too short fails a run; it never passes one.

## 6. Requests

**To P6**

1. `core/node/chanpart.c:4732`: print `pay-test-invoice decoded=` in every test build. Only `--test-pay-live` prints it, so no test can hand m2's invoice to m1 on a real factory. **Answered by #462.**
2. `core/node/chanpart.c:3222`: `fee_base_msat` and `fee_ppm` are never set, so the host's fee is 0 whatever the terms say. `spec/payment.md` PM-2 wants the frozen terms' values (types 66 and 68; here 1,000 msat and 1,000 ppm). The run expects them. **Answered by #462.**
3. S-B and S-C, as `SOLO-SWITCHES.md` rows 27 and 28 say. The option goes with them.
5. `core/node/chanpart.c`, `chan-own-raw`: print it at a member too, in a test build. The run reads the member's commitment from its journal, with a copy of the saved structure that must be kept in step by hand.

**To P5b**

4. `program/main.c:1455`: `api.wport` is set for a host alone. A member's `GET /wallet` therefore answers 0 and no coin whatever it owns (shown by `program_pay_wallet_regtest`), also after #464 opens its payout wallet at a start. Wanted: the same pointer for a member once that wallet is open. **The run fails until then.**
6. A member's `POST /wallet/address` (501 today), for the address asked before the round.

## 7. Decisions

- `D-payrun-1 [UNCLEAR] The host's fee in the run — the program charges 0; payment.md PM-2 takes the frozen terms' — options: (a) expect the terms' fee; (b) write terms with fee 0; (c) expect what the invoice says — choice: (a): plan 2.2 asks for "the host's fees", (b) would never test one and (c) would believe the program — revisit if P6 leaves fees out: then (b), in one place (the terms).`
- `D-payrun-2 [OPTIONS] The payment steps before a real factory exists — options: (a) written and never run; (b) run over the stand-in as a test of its own — choice: (b): the run itself never has --test-pay-live, and the rehearsal says it proves nothing about a real factory. It goes with MT-54.`
- `D-payrun-3 [OPTIONS] A killed payment's end — the plan allows "paid once or failed cleanly" — options: (a) both; (b) paid — choice: (b): nothing in these three kills gives a reason to fail, and (a) would pass a wallet that drops every payment it is killed in. A clean failure still has its money checked — revisit if a run shows a rightful one.`
- `D-payrun-4 [OPTIONS] Run 2, who must send the distribution — options: (a) anyone; (b) each member's own program — choice: (b): under (a) a locked wallet that does nothing passes.`
- `D-payrun-5 [OPTIONS] The runs up to a shut lock — both are the same until then — options: (a) both; (b) the first only — choice: (b), for the load; solo_factory_regtest.py runs both. Superseded 2027-01-01 (fix461): each ending is a test of its own, and each stops at the lock.`
- `D-fix461-1 [OPTIONS] When run 1 tries its last payments — options: (a) once at the stop dates; (b) at the last height each pair's dates allow and at the next — choice: (b): (a) stands where the host may already have begun and sees neither a stop that is early nor one that is late — revisit if A, B, M_host or PAY_PAD change: run_dates.py then fails first.`
- `D-fix461-2 [CRITICAL] A member's wallet API shows nothing, so the run cannot pass — options: (a) ask the log and the chain only; (b) ask the API and fail by name until it answers; (c) cure program/main.c here — choice: (b): (a) would call a member paid that sees 0, (c) is not a test tool and belongs to P5b — revisit with request 4.`
- `D-fix461-3 [OPTIONS] The anchors and fees of run 1 — a step a block late goes with a child that burns its anchor — options: (a) fixed figures, and wait for each step to reach the node before the next block; (b) count the burned anchors from the chain, each by its own parent's child alone, then hold the totals to the satoshi — choice: (b): (a) hides a host that is often late behind the test's own waiting — revisit if the number of late steps should be bounded.`
- `D-fix461-4 [DEVIATION] Who spends the member's coin — the task says the member's wallet shows that it can be spent — options: (a) leave it out; (b) Bitcoin Core from the member's words — choice: (b): no build has a send call; the words are all a member needs to have its money — revisit when POST /wallet/send exists.`
- `D-fix461-5 [OPTIONS] How a member's own commitment is read — options: (a) wait for a line of the program; (b) read the saved state in its journal with a copy of the structure, build the transaction with the reference, and hold its txid to the one the program names — choice: (b): it needs nothing under core/, and a copy that no longer fits can only fail — revisit with request 5.`
- `D-fix461-6 [UNCLEAR] The end date — the terms give a range, by how soon the funding is mined — options: (a) believe the host; (b) hold it between the host's placement and the member's own upper bound — choice: (b).`
