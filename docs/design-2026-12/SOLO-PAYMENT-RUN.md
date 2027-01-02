# The stage 1 run: what its script checks, what it cannot see, what it waits for

2026-12-31, job payrun (piece P9, first half); 2027-01-01, job fix461: the cures of its first review (M1 to M6, the lows); job fix461b: those of its second (M-1, M-2, L-1 to L-6); job fix461c: those of its third (L-1, N-1 to N-3). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. FAST lane: tests and test tools only. 2027-01-02, job ledg2: the cures of its fourth (M-1, N-1) and of two faults of the trial over a real factory (F-7, F-8), not yet reviewed.

| File in `tests/program/` | What it is | Has it run |
|---|---|---|
| `solo_payments_regtest.py` | The run: a host and three members over a real solo factory. Two endings, each a test of its own: `program_solo_payments_stays_regtest`, `program_solo_payments_gone_regtest` | **Only to the host's refusal to fund the factory.** Everything after that has never run on a factory |
| `solo_payments_dry.py` | The two endings' own code, from the last payment to the last check, over a made-up factory: once right, then with one thing wrong at a time | Yes. It shows that the run can pass and can fail; it says nothing about the programs |
| `run_dates.py` | The dates of run 1 as arithmetic, held to the constants in the sources, to the source text of the formulas that use them (`FORMULAS`), and to the table of `spec/exit.md` 4.4a, copied there by hand. A formula written anew fails it until somebody has read both | Yes |
| `pay_steps.py` | The payments, kills and refusals, one step at a time | Over the stand-in factory, by `solo_payments_rehearsal.py`; never on a real one |
| `pay_ledger.py` | The expected ledger, whose keys each commitment holds, and what a program may have sent | Against made-up programs and a made-up chain with planted errors, by `pay_ledger_test.py` |
| `own_commit.py` | A member's own commitment, read from its journal and built again by `tools/channel_ref.py`; a channel's id and name worked out from its output | In the rehearsal, on real journals of the stand-in's leaf-pair channels; the solo form in `pay_ledger_test.py` only, its name against fixed values worked out from the text of `channel.md` CN-1d |
| `pay_wallet.py` | What the words this test gave each party say (`Words`): its channel keys, per-commitment points, node keys and payout scripts, worked out by the reference code. The questions to each party's own wallet: its API, and Bitcoin Core with its words | The keys on real journals, by the rehearsal; the wallet on a node with real programs, by `pay_wallet_regtest.py` |

The script takes one of two options while a lock is shut. `--until-the-switch` (today): it passes only at `exit-plan-refused-tree` at the host. `--until-payments` (for P5b to put in its place): it passes only when the factory lives at zero, every channel has its terms and its `channel_ready` at both ends, and the first invoice is refused, `not_live`. P6 takes the option out.

**The members' wallets stay open for the whole run.** A wallet nobody uses for 15 minutes locks itself (`spec/local-api.md` 4.10), and a locked member cannot be paid, pays nobody and signs nothing until its owner unlocks it: the host fails a payment to it back. Nobody uses these wallets during the run, so each member is told once, at its first start, through its own API, never to lock itself. Only test networks take that setting. It is saved, and asked again after the restart of all four. The host needs none: a factory it hosts holds its lock. A member that is locked all the same ends the step by name, `m2's wallet is locked (idle)`, and nothing of its channel is compared. For the signet run see section 4.

**Without an option the run cannot pass yet even on a good factory: it ends with three failed checks named `MEMBER-WALLET-API`, one a member** (request 4). That is meant. They are not to be taken out to make the run pass.

## 1. The dates of run 1

Heights before the end date E, for the run's tree (m1 at depth 1, m2 and m3 at depth 2). `run_dates.py` works them out; its test holds them for every start of the host's recovery a legal plan has.

| Height | What |
|---|---|
| E - 77, then E - 76 | m2 pays m3, the host pays m2 and m3: paid at the first, `too_close_to_end` at the second |
| E - 71, then E - 70 | m1 pays m2, m3 pays m1: the same |
| E - 65, then E - 64 | The host pays m1: the same |
| One before the notice's first start | All six are refused once more, still by name. Nothing has spent the funding |
| E - 63 to E - 28 | The host may start (`spec/exit.md` 4.4a). E counts from the tip at the proposal and holds 36 blocks for the funding to be mined, so a funding in the next block leaves a start at E - 63; the last is m2's and m3's own, E - 28 |
| E - 2 | Every commitment is in a block |

A payment stops long before the stop dates (E - 28 to E - 40), because its expiry, 40 or 46 blocks and 3 more ahead, may not pass the payer's last start. The first form of this script tried everything once at E - 28, where the host may already have started, and then asked that it had not: no factory could have passed it.

**One block of room.** The host's own last payment is refused at E - 64, so a plan that starts there ends the run red, by name. E - 63 is the earliest legal start and passes. Whoever writes the host's plan must know it.

## 2. What a faulty wallet could do that the script would not notice

| Step | Closed by a check | Still open |
|---|---|---|
| Every step | A program that ended, with status 0 too. Two ends that agree on a wrong number: the ledger is the test's own. Two ends that show one balance and hold different transactions. A right balance over a wrong commitment, **the member's own too**: both are compared output by output; no payment is pending on either; version, lock time and sequence. **Whose the keys are**: every key in either commitment, the member's per-commitment point and the signature on it are held to the words this test gave the programs, from the first comparison on, in both ends' views; then they may not change. The terms, the amount and the delays in both are the test's own | The journals and the running programs are two readings by the same program's code. The member's own commitment is read from its journal, not from what it would send (request 5). Its HTLC transactions are not read: nothing is pending when it is compared. The channel's **outpoint** is taken from the host's first logged commitment: it is held to the chain at the end of run 1, in run 2 never (the tree stays unsent). The **number** of the commitment is the journal's: an old one with the same amounts passes for the latest. The host's **per-commitment secrets** are random, not from its words: the journal must hold the one of its point, no more |
| Start | A coin in a wrong place: funding to the satoshi, three outputs, two of one transaction. **The change**: a script the host's own words give, and the one coin in its wallet. **The funding's fee**: 0.1 sat/vB rounded up, to the satoshi. **The host's key** in the terms, and the address its coin is paid to: by its words. **E**: within what the terms give at the height of the proposal; in both runs the same in the proposal each of the four saved, and in the terms by which each member, and the host for each member, counts its channel | The members' depth, and which member has which seat, are read from the channels' outputs, not from the terms: a round that swaps m1 and m2 passes. The key of the funding output itself is not worked out. E may be wrong by up to 48 blocks inside those bounds. The bounds come from the same specification as the programs |
| First balances | A host that pays twice, or an invoice paid already. Dust: a balance of 200 sat is an output of 330 on both commitments | That the record was saved before the send: `program_hostpay` has that. Dust at the end: nobody ends the run below 330 |
| Payments | A fee other than the terms'. A payment nobody ordered. An invoice whose payee is no node key of the payee's words, or that goes by another host | A payment offered twice and taken back once before the comparison. That the payee kept the preimage, and the payer the proof. The payment hash is the program's. Time: a step may take a minute and a half |
| Kills | A payment lost, paid twice, or credited at one end only, at three moments, each after a send. **A payment that comes back after the host's own kill**, unless the host's journal shows that it signed nothing on the payee's channel since before the payment was sent: one that was offered and then refused or lost comes back with the same code, and fails the run | Every other moment: section 3. That the payee was still away when the host gave the payment back: no line of the host says so. A host that wrongly gives it back for another reason of the same code (a limit of the channel), before any offer, passes once; asked anew it must pay |
| Refusals | A refusal that saves a record or moves a satoshi. The cap exactly: m1 is filled to 10,000, paid and forwarded, and one satoshi more is refused at the host that pays and at the host that forwards | Something saved elsewhere than in the payment records. The forward's refusal is the general code `0x1007`: that the cap was the reason follows from the payment before it alone. An invoice above what the payee can take, given as its string |
| The last payments | The refusals leave m1 exactly at the cap, where it may ask for no invoice: it pays another member 300 once before the dates (`make_room()`). A stop that comes a block early or a block late, for six pairs of payer and payee. The dates the programs print against those worked out here. The `c` of each invoice | In every pair the payer refuses first, so the host's refusal to forward and the payee's refusal to take are never reached: the unit tests have them. New invoices are still issued after the last payment: nothing in the run judges that. The three pairs of members the other way round |
| Run 1, the end | An older state published, or sent and never mined, **alone or in a package**; a log that says nothing. A start before the date in the notice (that first date is the host's word; the last one is worked out here). A commitment too late to be buried by E. Another coin that pays a child's fee, the host's or a member's; each transaction's own fee. A child may burn the anchor of its own parent and nothing else | How many steps were a block late: each moves 240 sat from an anchor to fees, and the run takes either (D-fix461-3). That the host can sweep its outputs, which are to keys of its words: 144 blocks later, after the run |
| Run 2, the end | A wallet that does nothing while another's transaction pays it: each of the three, the locked one too, must have sent the distribution, and nothing else but its anchor's child. A host that had sent an older commitment, or anything but the funding, before it went | What a wallet says it sent is its own log; the chain server does not name its callers |
| A member's own wallet, both runs | An output to a script its words do not give; a coin its words cannot spend; a wallet that, started again, does not open, does not find the coin in its scan, or does not show the amount and that coin alone. An address handed to a member by `POST /wallet/address`, which is a host's alone: it must be 501, `not_in_this_release` | That the **program** can spend it: no build has a send call (`spec/local-api.md` 18, 1.0.0), so Bitcoin Core does it from the words. How the member's walk says it ended (section 4, #460) |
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

**#460, the member's end-date walk: merged into this branch, with #458. Not done:**

| Change | Line |
|---|---|
| Say by name what each member may send in run 1. Today: the tree's steps and their children, and it may be nothing | `solo_payments_regtest.py:296` |
| Assert by name how each member's walk ended, in both runs | after `solo_payments_regtest.py:275` and `solo_payments_regtest.py:337` |
| Kill a member before, at and after E (section 3, item 3) | `solo_payments_regtest.py:316` |

**#462, payments on**

| Change | Line |
|---|---|
| Take `--until-payments` out | `program/CMakeLists.txt`, the two commands `program_solo_payments_stays_regtest` and `program_solo_payments_gone_regtest` |
| Nothing for requests 1, 2 and 3: it answers them (read at 0d726e24), the `decoded=` line in every test build, the terms' fee, and S-B and S-C opened together in test builds (`pay_opens`). If the fee is not charged the run fails at m1's first payment | `pay_steps.py:202` |
| A ninth signing round: nine rounds, a start, then a payment (the review of #462, L2). Not written: it needs a lobby that fails eight times | `solo_payments_regtest.py:365` |
| A channel whose output is spent is stopped: expect `not_live` from then on, and ask for it once the root is in a block | `solo_payments_regtest.py:281` |
| The watch the host puts off holds a member's payments: if that shows as a refusal here, `linked()` must wait for it | `pay_steps.py:118` |

**#463, a member pays once**

| Change | Line |
|---|---|
| One member makes 16 payments; the next is refused, `records_full` (read at dcc0e957), and nothing moves. It stays so until a paid invoice has expired **and** its expiry block has passed: move the clock and mine past both. Then the next is paid, and the first invoice given again is refused by name, and nothing moves | after `pay_steps.py:353` |
| `forged()` invoices pass in the decoded form only. Give at least one payment as its string | `pay_steps.py:370` |
| Invoices of 7 days sit just under its bound of 7 days and one hour: no change | `solo_payments_regtest.py:204` |
| If it renumbers the channel records or grows the saved state, `own_commit.py` refuses to read it, by name | `own_commit.py:68` |

**#464, the preparation: merged into this branch**

| Item | State |
|---|---|
| `exit_solo_unreachable` (`tests/exit/check_solo_unreachable.py`) knew one command and one script with `--until-the-switch`, and this run's turned it red | Done: it holds a table of the three commands, each word for word, and of the two scripts. Any other command, script, word or place still fails it, and so does a command that lost the option while a lock is shut. `--until-payments` passes in the two payment commands only, and only with the switch open; in any other build file, command or script it fails too. What the two scripts do themselves it does not read, nor whether a property switches a test off |
| `test-broadcast-package` is read, parent and child | Done, `pay_ledger.py:50` |
| Its figures for run 2: no anchor left, 261 of fees | Done, `solo_factory_regtest.py:317` |
| Its section 10 for each member, after a restart | Done but for the address asked from the API before the round (501 today) and the API's amount (request 4), `solo_payments_regtest.py:234` |

**Branch member-wallet-shown (#466; read at 46286680 and 1943998d, not merged)** answers request 4, and the run's expectation is set to it.

| What it does | What the run asks |
|---|---|
| A member's `GET /wallet` shows its own payout wallet by a pointer of its own, which can only show; figures not known are null, and `state` says how far the scan is | `state` is `complete`, the coin alone, its amount free, and `GET /status` the same: `pay_wallet.py:244` |
| `POST /wallet/address` stays a member's 501 | 501, `not_in_this_release`. Request 6 waits for the specification |
| The host's answer gets `state` too | `complete`, or no such field until that branch is in |

**The change that opens the switch** puts `--until-payments` for `--until-the-switch` in the two payment commands of `program/CMakeLists.txt`, and takes it out of `program_solo_factory_regtest`'s; the pin passes exactly that. `program_solo_factory_regtest` mines the same blocks twice in one test of 1,800 s; at the pace measured here, 2.3 s a block, that is about 25 minutes: split it in the same way or give it more.

**The later signet run** is `tools/signet-milestones.py --milestone pay` (`tools/signet_pay.py`; runbook: `docs/runbooks/signet-payment-run.md`). It takes the payments, the ledger, the dates and the comparison from here, and has its own form of what follows:

| Here | On signet |
|---|---|
| Blocks mined, the clock moved | Blocks waited for by height; the run goes on after its own restart, from a saved step |
| One server, no reorganisation | Two operators; a transaction that leaves its block is waited for again, never sent again |
| A stranger that takes an anchor fails the run (`chain_end()`) | Counted as taken, by name |
| The words are BIP 39's public test phrases | Wallets made beforehand, their words unknown to the driver. Each key is held to the one first seen, which is weaker: a stranger's key that was there from the start passes |
| Programs killed inside payments | It kills nobody; a program that ends is started again |
| Every last height tried | One payment, one block too late |
| A member's coin shown by `GET /wallet`, and spent from its words | Its program's own scan alone (`wallet-coins`): the driver signs in nowhere |
| Each member's wallet told never to lock itself (`no_idle_lock()`) | The driver's programs run without their interface, and the idle lock starts only with it: nothing to tell. |

**What the idle lock means for it.** The run lasts days, and nobody uses the members' wallets meanwhile. With the setting as it comes, each would lock itself after 15 minutes, and the next payment to it would fail. The driver above runs its programs without their interface, where the lock never starts. A run with the interface must tell each member's wallet once, before the round, never to lock itself (`no_idle_lock()` in `pay_wallet.py`). Either way each **stays open for the whole length of the run, its keys in the memory of a running program.** Whoever can use that machine can use those wallets. That is acceptable for test coins alone, with words made for this run and used nowhere else. The setting outlives the run: set it back to 900 afterwards, or delete the wallets. After a restart a program is locked as always, and somebody must unlock it. It is no answer for real money: no other network takes the setting, and there a member nobody touches for 15 minutes cannot be paid until it is unlocked.

## 5. Time

One ending mines about 320 blocks at 2.3 s (measured with the four programs at a load of 6) and makes some 40 comparisons: about a quarter of an hour, under a limit of an hour. The two tests and `program_solo_factory_regtest` take a large part of the 110 minutes `deep-checks.yml` has for the node tests.

`program_pay_ledger` and `program_solo_payments_dry` need no node, but their cases are many: on a machine with 1.8 processors, shared, they passed their limit of 120 s. Each is three tests now, with `_keys` and `_chain`, `_stays` and `_gone`; run with no `--part`, a script does all of it. No case and no limit changed.

Waits lengthened for a loaded runner: 30 s for the decoded invoice (5), 10 s for a refusal's name (1), 90 s for the comparison (40). A wait that is too short fails a run; it never passes one.

## 6. Requests

**To P6**

1. `core/node/chanpart.c:4707` (`log_test_invoice`, called at `:4768` for `--test-pay-live` alone): print `pay-test-invoice decoded=` in every test build. Only `--test-pay-live` prints it, so no test can hand m2's invoice to m1 on a real factory. **Answered by #462.**
2. `core/node/chanpart.c:3233`: `fee_base_msat` and `fee_ppm` are never set, so the host's fee is 0 whatever the terms say. `spec/payment.md` PM-2 wants the frozen terms' values (types 66 and 68; here 1,000 msat and 1,000 ppm). The run expects them. **Answered by #462.**
3. S-B and S-C, as `SOLO-SWITCHES.md` rows 27 and 28 say. The option goes with them. **Answered by #462, in test builds.**
5. `core/node/chanpart.c`, `chan-own-raw`: print it at a member too, in a test build. The run reads the member's commitment from its journal, with a copy of the saved structure that must be kept in step by hand. It would not replace the words: a program that pays a stranger would print that too.

**To P5b**

4. `program/main.c:1455`: a member's `GET /wallet`, and the coins of `GET /status`, answer 0 and no coin whatever it owns (shown by `program_pay_wallet_regtest`), also after #464 opens its payout wallet at a start. Wanted: **`GET /wallet` alone** (with the same figures in the status), for a member whose payout wallet is open. Not `api.wport` itself: that pointer also opens `POST /wallet/address` and the rescan, which `spec/local-api.md` 18 refuses a member. **Answered by #466 (member-wallet-shown, 46286680). The run fails until it is merged.**
6. A member's `POST /wallet/address`, for the address asked before the round. Not before `spec/local-api.md` 18 says so, and says that it never hands out an index kept for a payout: the owner's question. Until then the run asserts the 501.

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
- `D-fix461b-1 [OPTIONS] Where the run takes whose a key is from — options: (a) the programs' first answer, then no change (as it was: a stranger's key from the start passes); (b) a list the programs under test print; (c) the words the test made, by the script's own reference code; (d) let the member's commitment reach the chain once and spend its output — choice: (c): it holds at every comparison and needs no build change; (d) says it once, in a run of its own — revisit if docs/notes/keys.md 12.1 changes: the rehearsal then fails first.`
- `D-fix461b-2 [OPTIONS] How exit_solo_unreachable knows the run — options: (a) any script may name the option; (b) a table of the three commands, each whole, and of the two scripts; (c) the run does without the option — choice: (b): (a) loosens the pin, (c) leaves the run without a place where it must stop — revisit when the switch opens.`
- `D-fix461b-3 [OPTIONS] A channel's id and name — options: (a) as the programs print them; (b) worked out from the channel's output, and the printed name held to it — choice: (b): a solo channel's lines name it by an alias and its calls take the whole id, so (a) finds no record on a real factory, and the two channels of one transaction differ in the last bytes alone.`
- `D-fix461b-4 [OPTIONS] What the run expects of a member's wallet before #466 is merged — options: (a) today's empty answer until then; (b) #466's answer now, failing by name — choice: (b), as D-fix461-2: nobody has to remember to change it. The host's answer may lack the new field state until then.`
- `D-fix461b-5 [UNCLEAR] A member's POST /wallet/address — the plan wants an address asked before the round, spec/local-api.md 18 refuses it to a member — options: (a) leave it unasked; (b) assert the 501 the specification has; (c) expect an address — choice: (b): an address handed out unreviewed could be one kept for a payout — revisit with the owner's answer to request 6.`
- `D-fix461b-6 [OPTIONS] How the dates' formulas are held — options: (a) the constants alone, and say so; (b) the source text of each formula as well — choice: (b): a formula that drops a constant was seen by the live run alone. A harmless rewrite fails too, and costs one line here.`
- `D-fix461c-1 [OPTIONS] Where each party's end date is read, in both runs — options: (a) the proposal each saved; (b) the terms each running program prints for its channels; (c) both — choice: (c): the saved one is what a restart goes by, the printed one what the program counts by, and a member may be wrong in either alone. It costs no block and no wait — revisit if the line chan-terms changes.`
- `D-fix461c-2 [OPTIONS] The word --until-payments outside the two payment commands — options: (a) say in the document that only program/CMakeLists.txt is looked at; (b) count it everywhere, as --until-the-switch — choice: (b): it tightens the pin and costs two lines.`
- `D-ledg1-1 [OPTIONS] A payment the host's own restart cuts (narrows D-payrun-3 for one kill) — the host killed with the payer's payment taken and the payee's not yet offered may come back before the payee does; payment.md PM-10 step 3 then has it return the payment, temporary_channel_failure; seen in 1 of 3 runs — options: (a) ask for done, a race; (b) take that one failure, with that code alone, after that kill alone, hold both ends to the ledger, and ask for the same amount anew, which must be done; (c) the host waits for a payee that was connected before the restart: a change of PM-10 step 3 — choice: (b): it is what the specification says, and every other kill still asks for done. (c) is the owner's — revisit if PM-10 step 3 changes.`
- `D-ledg2-1 [OPTIONS] How the run knows that the payment the host's restart cut was not yet offered (closes D-ledg1-1's gap) — options: (a) the numbers of the payee's channel in the host's journal, before the payment is sent and when it has come back, must be equal; (b) no line chan-signed-other for that channel in the host's log since its restart; (c) also that the payee was not connected — choice: (a): every offer is a commitment signed for the payee and saved before it goes, so an offer moves the number, and the journal also has what the host signed before it was killed. (c) is left out: the log says when a connection is made, not when the channel over it is taken up again, which is what PM-10 step 3 asks — revisit if the host logs why it gives a payment back.`
- `D-ledg2-2 [OPTIONS] A member at the cap before the last payments — options: (a) it asks for its invoice after its own last payment; (b) it pays another member once before the dates; (c) a smaller filling, so that nobody is at the cap — choice: (b): (c) gives up the cap's own check, and (a) fails when m2 is alone on the root, where m1 is paid before it pays.`
- `D-ledg2-3 [OPTIONS] The members' idle lock in a run nobody touches — options: (a) never, set through each member's own API; (b) a test option that divides or stops the lock; (c) the run uses each wallet every few minutes, as a person would; (d) it unlocks a member that locked itself — choice: (a): the specification allows it on test networks, it is the product's own way, and a later start keeps it. (c) and (d) hide from the reader that somebody has to be there — revisit if a locked member can be paid one day.`
- `D-ledg2-4 [OPTIONS] Two tests without a node that pass their 120 s on a slow machine — options: (a) a longer limit; (b) three tests each, by --part, every case kept; (c) fewer cases — choice: (b), with less repeated work (each key's doublings kept, the made-up chain written only when it is read): (a) hides a test that grows, (c) loses checks — revisit if a part passes 60 % of its limit again.`
