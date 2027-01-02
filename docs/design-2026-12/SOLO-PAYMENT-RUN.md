# The stage 1 run: what its script checks, what it cannot see, what is still to do

2026-12-31, job payrun (piece P9, first half); 2027-01-01, job fix461: the cures of its first review (M1 to M6, the lows); job fix461b: those of its second (M-1, M-2, L-1 to L-6); job fix461c: those of its third (L-1, N-1 to N-3). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. FAST lane: tests and test tools only. 2027-01-02, job ledg2: the cures of its fourth (M-1, N-1) and of two faults of the trial over a real factory (F-7, F-8). 2027-01-02, job joinpay: joined with #472 (the switch) and #466 (a member's own wallet); the run is open, and both endings run whole.

| File in `tests/program/` | What it is | Has it run |
|---|---|---|
| `solo_payments_regtest.py` | The run: a host and three members over a real solo factory. Two endings, each a test of its own: `program_solo_payments_stays_regtest`, `program_solo_payments_gone_regtest` | **Whole, both endings, on regtest** (section 8) |
| `solo_payments_dry.py` | The two endings' own code, from the last payment to the last check, over a made-up factory: once right, then with one thing wrong at a time | Yes. It shows that the run can pass and can fail; it says nothing about the programs |
| `run_dates.py` | The dates of run 1 as arithmetic, held to the constants in the sources, to the source text of the formulas that use them (`FORMULAS`), and to the table of `spec/exit.md` 4.4a, copied there by hand. A formula written anew fails it until somebody has read both | Yes |
| `pay_steps.py` | The payments, kills and refusals, one step at a time | On the real factory, by the run; over the stand-in factory, by `solo_payments_rehearsal.py` |
| `pay_ledger.py` | The expected ledger, whose keys each commitment holds, and what a program may have sent | In the run; against made-up programs and a made-up chain with planted errors, by `pay_ledger_test.py` |
| `own_commit.py` | A member's own commitment, read from its journal and built again by `tools/channel_ref.py`; a channel's id and name worked out from its output | In the run, on the solo tree's channels; in the rehearsal, on those of the stand-in's leaf pair. The solo form's name against fixed values worked out from the text of `channel.md` CN-1d |
| `pay_wallet.py` | What the words this test gave each party say (`Words`): its channel keys, per-commitment points, node keys and payout scripts, worked out by the reference code. The questions to each party's own wallet: its API, and Bitcoin Core with its words | Both in the run; the keys on real journals by the rehearsal too, the wallet on a node by `pay_wallet_regtest.py` |

**The switch and the payments are open, in test builds.** Both endings run `gazpacho-test-solo`, the one program that forms a solo factory, with no option but the ending. The two options under which the script passed at a shut lock are gone, and `exit_solo_unreachable` refuses their names in any build file or script. Before the first payment every channel must have its terms and its `channel_ready` at both ends (`ready()`); if one has not, the run ends there, by name.

**The members' wallets stay open for the whole run.** A wallet nobody uses for 15 minutes locks itself (`spec/local-api.md` 4.10), and a locked member cannot be paid, pays nobody and signs nothing until its owner unlocks it: the host fails a payment to it back. Nobody uses these wallets during the run, so each member is told once, at its first start, through its own API, never to lock itself. Only test networks take that setting. It is saved, and asked again after the restart of all four. The host needs none: a factory it hosts holds its lock. A member that is locked all the same ends the step by name, `m2's wallet is locked (idle)`, and nothing of its channel is compared. For the signet run see section 4.

The run asks each member's own wallet through its API, in three checks named `MEMBER-WALLET-API`, one a member. #466 answers them; until it was in, the run failed there.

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

Most important first. A factory is there for them since 2027-01-02; the unit tests' kill matrices have most of them without a chain.

1. The host after the payee's fulfil has reached it and before it passes it to the payer: it has paid and not collected.
2. The host in its recovery: after the notice, after the root, between the root and a commitment, after a commitment is sent and before it is mined; and between the two saves of its plan.
3. A member around E: down at E and started after it; killed after it has sent the distribution.
4. The host after its add to the payee and before its signature; the payer after its signature; the payee after its revoke and before its fulfil.
5. The host in the middle of its own first payment (`program_hostpay` has it over the stand-in); any party while a payment is failed back.
6. Between a save and its send: the tool has no such point. All four killed with a payment under way: today they are idle.

## 4. What is joined, and what is still to do

Joined here: #460 and #458 (the member's end-date walk), #462 (payments on, in test builds), #464 and #467, #466 (a member's own wallet), #472 (the switch). Line numbers are those of this branch.

| Still to do | Line |
|---|---|
| Say by name what each member may send in run 1. Today: the tree's steps and their children, and it may be nothing | `solo_payments_regtest.py:280` |
| Assert by name how each member's walk ended, in both runs (`walks_ended()` in `solo_factory_regtest.py` does it at balance 0) | after `solo_payments_regtest.py:259` and `solo_payments_regtest.py:321` |
| Kill a member before, at and after E (section 3, item 3) | `solo_payments_regtest.py:300` |
| A channel whose output is spent is stopped: ask for `not_live` once the root is in a block | `solo_payments_regtest.py:265` |
| A start that refuses a channel that held a payment (`chan-bind-refused`, `chan-terms-refused`, `chan-index-refused`, `chan-parked`): look for it by name. Today the run fails later, when that channel does not come back | `pay_steps.py:82` |
| A member prints its own signed commitment too (`chan-own-raw`, request 5): hold the one built from its journal to it | `pay_steps.py:135` |
| A ninth signing round: nine rounds, a start, then a payment (the review of #462, L2). It needs a lobby that fails eight times | `solo_payments_regtest.py:339` |
| `records_full` (PM-4a): one member makes 16 payments, the next is refused and nothing moves, until a paid invoice has expired and its expiry block has passed. Today's payments stay under 16 for every party | after `pay_steps.py:353` |
| `forged()` invoices pass in the decoded form only. Give at least one payment as its string | `pay_steps.py:370` |

**A member's wallet, as the run asks it:** `state` is `complete`, the coin alone, its amount free, and `GET /status` the same (`pay_wallet.py:244`); the host's answer must say `complete` too. `POST /wallet/address` is a member's 501, `not_in_this_release`; request 6 waits for the specification.

**`force_notice` reaches the member.** The run was the first to send it between two programs, and the transport dropped it: kind 257 was not in its table (`ports/net/envelope.c`), so it passed for an unknown odd kind, without a line. It is in the table in test builds, host to member, its three records required; a release ignores it as before (`net_test_kind`, `net_envelope`). No member relies on the notice: no money rule changes.

**The later signet run** is another script over the same steps.

**What the idle lock means for it.** The run lasts days, and nobody uses the members' wallets meanwhile. With the setting as it comes, each would lock itself after 15 minutes, and the next payment to it would fail. So each member's wallet must be told once, before the round, never to lock itself (`no_idle_lock()` in `pay_wallet.py`), and **stays open for the whole length of the run, its keys in the memory of a running program.** Whoever can use that machine can use those wallets. That is acceptable for test coins alone, with words made for this run and used nowhere else. The setting outlives the run: set it back to 900 afterwards, or delete the wallets. After a restart a program is locked as always, and somebody must unlock it. It is no answer for real money: no other network takes the setting, and there a member nobody touches for 15 minutes cannot be paid until it is unlocked.

| Change | Line |
|---|---|
| No mining and no moved clock: `block()`, `to()`, `bury()` and `RunClock` need a form that waits for real blocks. 288 blocks are two days: the script must go on after its own restart | `solo_payments_regtest.py:113`, `solo_payments_regtest.py:347` |
| Two servers, without `--one-server`; reorganisations | `solo_factory_regtest.py:333` |
| Real fees: fees for each transaction, not fixed totals; strangers take anchors, which `chain_end()` refuses today | `pay_ledger.py:301`, `solo_factory_regtest.py:85` |
| The coin is not 10,000,000 sat: amount and change from the wallet | `solo_factory_regtest.py:89` |
| Invoices expire in real time | `solo_payments_regtest.py:189` |
| The words here are BIP 39's public test phrases: anybody can take a coin paid to them. New ones, kept private, as are the logs, which hold signed commitments | `pay_wallet.py:36` |
| All four programs are run by the tester | - |

## 5. Time

One ending mines about 320 blocks and makes some 40 comparisons. Here, beside other work: 2,075 s with the host there, 1,272 s with the host gone, under a limit of an hour. Together with the two tests of `solo_factory_regtest.py` they take a large part of the 110 minutes `deep-checks.yml` has for the node tests, which it runs two at a time: to be measured there.

`program_pay_ledger` and `program_solo_payments_dry` need no node, but their cases are many: on a machine with 1.8 processors, shared, they passed their limit of 120 s. Each is three tests now, with `_keys` and `_chain`, `_stays` and `_gone`; run with no `--part`, a script does all of it. No case and no limit changed.

Waits lengthened for a loaded runner: 30 s for the decoded invoice (5), 10 s for a refusal's name (1), 90 s for the comparison (40). A wait that is too short fails a run; it never passes one.

## 6. Requests

**To P6**

1. `core/node/chanpart.c:4707` (`log_test_invoice`, called at `:4768` for `--test-pay-live` alone): print `pay-test-invoice decoded=` in every test build. Only `--test-pay-live` prints it, so no test can hand m2's invoice to m1 on a real factory. **Answered by #462.**
2. `core/node/chanpart.c:3233`: `fee_base_msat` and `fee_ppm` are never set, so the host's fee is 0 whatever the terms say. `spec/payment.md` PM-2 wants the frozen terms' values (types 66 and 68; here 1,000 msat and 1,000 ppm). The run expects them. **Answered by #462.**
3. S-B and S-C, as `SOLO-SWITCHES.md` rows 27 and 28 say. **Answered by #462, in test builds.**
5. `core/node/chanpart.c`, `chan-own-raw`: print it at a member too, in a test build. The run reads the member's commitment from its journal, with a copy of the saved structure that must be kept in step by hand. It would not replace the words: a program that pays a stranger would print that too. **Answered by #462; the comparison is still to be written (section 4).**

**To P5b**

4. `program/main.c:1455`: a member's `GET /wallet`, and the coins of `GET /status`, answer 0 and no coin whatever it owns (shown by `program_pay_wallet_regtest`), also after #464 opens its payout wallet at a start. Wanted: **`GET /wallet` alone** (with the same figures in the status), for a member whose payout wallet is open. Not `api.wport` itself: that pointer also opens `POST /wallet/address` and the rescan, which `spec/local-api.md` 18 refuses a member. **Answered by #466, joined here.**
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
- `D-fix461b-2 [OPTIONS] How exit_solo_unreachable knows the run — options: (a) any script may name the option; (b) a table of the three commands, each whole, and of the two scripts; (c) the run does without the option — choice: (b): (a) loosens the pin, (c) leaves the run without a place where it must stop. Revisited 2027-01-02, the switch open: the table stays, of four commands with no option, and no script may name either word.`
- `D-fix461b-3 [OPTIONS] A channel's id and name — options: (a) as the programs print them; (b) worked out from the channel's output, and the printed name held to it — choice: (b): a solo channel's lines name it by an alias and its calls take the whole id, so (a) finds no record on a real factory, and the two channels of one transaction differ in the last bytes alone.`
- `D-fix461b-4 [OPTIONS] What the run expects of a member's wallet before #466 is merged — options: (a) today's empty answer until then; (b) #466's answer now, failing by name — choice: (b), as D-fix461-2: nobody has to remember to change it. The host's answer may lack the new field state until then. Closed 2027-01-02: #466 is joined, and both answers must have it.`
- `D-fix461b-5 [UNCLEAR] A member's POST /wallet/address — the plan wants an address asked before the round, spec/local-api.md 18 refuses it to a member — options: (a) leave it unasked; (b) assert the 501 the specification has; (c) expect an address — choice: (b): an address handed out unreviewed could be one kept for a payout — revisit with the owner's answer to request 6.`
- `D-fix461b-6 [OPTIONS] How the dates' formulas are held — options: (a) the constants alone, and say so; (b) the source text of each formula as well — choice: (b): a formula that drops a constant was seen by the live run alone. A harmless rewrite fails too, and costs one line here.`
- `D-fix461c-1 [OPTIONS] Where each party's end date is read, in both runs — options: (a) the proposal each saved; (b) the terms each running program prints for its channels; (c) both — choice: (c): the saved one is what a restart goes by, the printed one what the program counts by, and a member may be wrong in either alone. It costs no block and no wait — revisit if the line chan-terms changes.`
- `D-fix461c-2 [OPTIONS] The word of the second lock's option outside the two payment commands — options: (a) say in the document that only program/CMakeLists.txt is looked at; (b) count it everywhere, as the first's — choice: (b): it tightens the pin and costs two lines. Since 2027-01-02 both options are gone, and both words are refused everywhere.`
- `D-ledg1-1 [OPTIONS] A payment the host's own restart cuts (narrows D-payrun-3 for one kill) — the host killed with the payer's payment taken and the payee's not yet offered may come back before the payee does; payment.md PM-10 step 3 then has it return the payment, temporary_channel_failure; seen in 1 of 3 runs — options: (a) ask for done, a race; (b) take that one failure, with that code alone, after that kill alone, hold both ends to the ledger, and ask for the same amount anew, which must be done; (c) the host waits for a payee that was connected before the restart: a change of PM-10 step 3 — choice: (b): it is what the specification says, and every other kill still asks for done. (c) is the owner's — revisit if PM-10 step 3 changes.`
- `D-ledg2-1 [OPTIONS] How the run knows that the payment the host's restart cut was not yet offered (closes D-ledg1-1's gap) — options: (a) the numbers of the payee's channel in the host's journal, before the payment is sent and when it has come back, must be equal; (b) no line chan-signed-other for that channel in the host's log since its restart; (c) also that the payee was not connected — choice: (a): every offer is a commitment signed for the payee and saved before it goes, so an offer moves the number, and the journal also has what the host signed before it was killed. (c) is left out: the log says when a connection is made, not when the channel over it is taken up again, which is what PM-10 step 3 asks — revisit if the host logs why it gives a payment back.`
- `D-ledg2-2 [OPTIONS] A member at the cap before the last payments — options: (a) it asks for its invoice after its own last payment; (b) it pays another member once before the dates; (c) a smaller filling, so that nobody is at the cap — choice: (b): (c) gives up the cap's own check, and (a) fails when m2 is alone on the root, where m1 is paid before it pays.`
- `D-ledg2-3 [OPTIONS] The members' idle lock in a run nobody touches — options: (a) never, set through each member's own API; (b) a test option that divides or stops the lock; (c) the run uses each wallet every few minutes, as a person would; (d) it unlocks a member that locked itself — choice: (a): the specification allows it on test networks, it is the product's own way, and a later start keeps it. (c) and (d) hide from the reader that somebody has to be there — revisit if a locked member can be paid one day.`
- `D-ledg2-4 [OPTIONS] Two tests without a node that pass their 120 s on a slow machine — options: (a) a longer limit; (b) three tests each, by --part, every case kept; (c) fewer cases — choice: (b), with less repeated work (each key's doublings kept, the made-up chain written only when it is read): (a) hides a test that grows, (c) loses checks — revisit if a part passes 60 % of its limit again.`
- `D-joinpay-1 [OPTIONS] The host's notice never reached a member — options: (a) kind 257 in the transport's table, in test builds only; (b) in every build; (c) the run does without the notice — choice: (a): messages.md 15.1 has it sent and taken by test builds and by a release for an unknown kind until the solo switch; (b) changes a release, (c) gives up the check that the host's first start is the one it named — revisit when the solo tree goes into a release.`
- `D-joinpay-2 [OPTIONS] The idle lock in the factory test of #472, whose programs have an interface since this branch — options: (a) programs without an interface there, as before; (b) each member told never to lock itself, as in this run, and asked again after the restart and at the end — choice: (b): the host's wallet must be made from known words for the change to be held to them, which the same class does; one way for both runs — revisit with D-ledg2-3.`
- `D-joinpay-3 [OPTIONS] A channel that is not ready before the first payment — options: (a) a failed check, and the payments tried all the same; (b) the run ends there — choice: (b): what follows would fail for that reason alone.`

## 8. The runs

2027-01-02, regtest, Bitcoin Core 29.2, one after the other, each once, on the join of #461, #462, #466 and #472; no check failed. In satoshi:

| | The host stays | The host is gone |
|---|---|---|
| Checks | 434 | 281 |
| The payments' ledger: m1, m2, m3 | 9,596 + 2,907 + 2,754 = 15,257 | 10,000 + 2,309 + 2,656 = 14,965 |
| The host gave, and earned in fees | 15,300 and 43 | 15,000 and 35 |
| The chain: m1, m2, m3 | 9,596, 2,907, 2,754: the ledger's | 1,000,338, 1,000,337, 1,000,337: a third each, more than it was owed |
| The chain: the host | 990,400 + 997,089 + 997,242 = 2,984,731 | 0 |
| The chain: anchors left | 1,200 | 0 |
| The chain: fees after the funding | 85 | 261 |
| Sum, the funding's output | 3,001,273 | 3,001,273 |

Beside the funding's output, in both: 6,998,711 of change and 16 of its own fee, with 3,001,273 the host's coin of 10,000,000. In both endings each member's own wallet, started again, showed its coin, and its words alone spent it.
