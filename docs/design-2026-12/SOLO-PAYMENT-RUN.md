# The stage 1 run: what its script checks, what it cannot see, what it waits for

2026-12-31, job payrun (piece P9, first half). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. FAST lane: tests and test tools only. Not itself reviewed.

| File in `tests/program/` | What it is | Has it run |
|---|---|---|
| `solo_payments_regtest.py` | The run: a host and three members over a real solo factory, two endings | **Only to the host's refusal to fund the factory.** Everything after that has never run |
| `pay_steps.py` | Its payments, kills and refusals, one step at a time | Over the stand-in factory, by `solo_payments_rehearsal.py`; never on a real one |
| `pay_ledger.py` | The expected ledger | Against made-up programs and a made-up chain with planted errors, by `pay_ledger_test.py` |

The script takes one of two options while a lock is shut. `--until-the-switch` (today): it passes only at `exit-plan-refused-tree` at the host. `--until-payments` (for P5b to put in its place): it passes only when the factory lives at zero and the first invoice is refused, `not_live`. P6 takes the option out.

## 1. What a faulty wallet could do that the script would not notice

| Step | Closed by a check | Still open |
|---|---|---|
| Every step | A program that ended, with status 0 too: asserted before and after each comparison. Two ends that agree on a wrong number: the ledger is the test's own. Two ends that show one balance and hold different transactions: both commitments compared by txid across the two programs. A right balance over a wrong commitment: the host's signed commitment is parsed, input, amounts, scripts | The member's own commitment is compared by txid only; what it pays is not read. The signatures are not checked: a bad one shows at the end, on the chain, for the host's side alone |
| Start | A coin in a wrong place: funding to the satoshi, three outputs, two of one transaction | The members' depth is read from the channels' outputs, not from the terms |
| First balances | A host that pays twice, or an invoice paid already: ledger, journal, `already_paid` | That the record was saved before the send: `program_hostpay` has that |
| Payments | A fee other than the terms': the payer confirms the exact total, and the ledger takes the fee from the terms the test wrote. A payment nobody ordered: every payer's journal must hold the ordered payments and no other | A payment offered twice and taken back once before the comparison. That the payee kept the preimage, and the payer the proof. Time: a step may take up to a minute |
| Kills | A payment lost, paid twice, or credited at one end only | One kill point for each role of many; the kill matrices are the unit tests'. A kill inside a write |
| Refusals | A refusal that saves a record or moves a satoshi | Something saved elsewhere than in the payment records. The limits below the cap |
| After the stop date | The dates the programs print against the ones worked out here from E | A program that stops too early: the last height at which a payment still passes is not tried |
| Run 1, the end | An older state published, or sent and not mined: the host's own list of what it sent may hold the funding, the tree and the latest commitments only. A start before the date in the notice. A commitment too late to be buried by E | That the host's outputs are the host's: their script is read from its own commitment, not derived from its seed. That the member's wallet lists the coin (request 4). How the member's walk says it ended |
| Run 2, the end | A wallet that does nothing while another's transaction pays it: each of the three, the locked one too, must send the distribution by itself before it can be in a block | What a wallet says it sent is its own log; the chain server does not name its callers |
| The two ledgers | An output in no named group, a wrong total, a fee or anchor too many | Coins outside the funding: a host that spends its other coins is not followed |

The clock: a program that sees no block stops the run (`regtest_kit.RunClock`), but one that ended with status 0 is passed over there; the script's own assertion covers it, the helper is unchanged.

## 2. Requests

Line numbers are those of this branch.

**To P6**

1. `core/node/chanpart.c:4698`: print `pay-test-invoice decoded=` in every test build. Only `--test-pay-live` prints it, so no test can hand m2's invoice to m1 on a real factory.
2. `core/node/chanpart.c:3222`: `fee_base_msat` and `fee_ppm` are never set, so the host's fee is 0 whatever the terms say. `spec/payment.md` PM-2 wants the frozen terms' values (types 66 and 68; here 1,000 msat and 1,000 ppm). The run expects them: without this it fails at the first payment between members.
3. `:3223` and `:625` (S-B, S-C): as `SOLO-SWITCHES.md` rows 27 and 28 say. The option goes with them.

**To P5b**

4. `program/main.c:213`: a member's payout wallet opens only when it takes a payout index, so after a restart nothing prints the coin the end paid it. The run then cannot assert plan row 18 ("the member's wallet sees that output"). Wanted: the wallet opened at a start with a payout index on record.
5. `program/executor.c:910`: a package leaves no `test-broadcast-raw` line, a single transaction does. Run 2 reads that line to say which wallet sent the distribution; if the node sends it with its child, the line is needed there too.
6. `tests/program/solo_factory_regtest.py`, `ledger`: **changed here.** It gave the funding's amount as the money taken in, but `chain-ledger.py --follow` counts the funding transaction whole, the host's coin in and its change out, so both endings would have been refused the first time they ran. It starts at the coin now, with the change and the funding's fee named (`funded`). Shown on a made-up chain by `pay_ledger_test.py`.

## 3. Decisions

- `D-payrun-1 [UNCLEAR] The host's fee in the run — the program charges 0; payment.md PM-2 takes the frozen terms' — options: (a) expect the terms' fee; (b) write terms with fee 0; (c) expect what the invoice says — choice: (a): plan 2.2 asks for "the host's fees", (b) would never test one and (c) would believe the program — revisit if P6 leaves fees out: then (b), in one place (the terms).`
- `D-payrun-2 [OPTIONS] The payment steps before a real factory exists — options: (a) written and never run; (b) run over the stand-in as a test of its own — choice: (b): the run itself never has --test-pay-live, and the rehearsal says it proves nothing about a real factory. It goes with MT-54.`
- `D-payrun-3 [OPTIONS] A killed payment's end — the plan allows "paid once or failed cleanly" — options: (a) both; (b) paid — choice: (b): nothing in these three kills gives a reason to fail, and (a) would pass a wallet that drops every payment it is killed in. A clean failure still has its money checked — revisit if a run shows a rightful one.`
- `D-payrun-4 [OPTIONS] Run 2, who must send the distribution — options: (a) anyone; (b) each member's own program — choice: (b): under (a) a locked wallet that does nothing passes.`
- `D-payrun-5 [OPTIONS] The runs up to a shut lock — both are the same until then — options: (a) both; (b) the first only — choice: (b), for the load; solo_factory_regtest.py runs both.`
