# Engineering checklist

What every piece of work must satisfy before it is handed to review. It is made from what the reviews of the first pull requests found, so that later work does not repeat those mistakes. Add to it whenever a review finds a new class of problem. Created 2026-11-11.

## Before writing code

1. **There is a written specification**, and it has been reviewed by someone who did not write it. Code is not started from an unreviewed specification.
2. **The specification says what is stored, in what order, and what happens on a crash at each point.**
3. **The tests are listed before the code is written**, including the cheating and crash cases.

## Safety claims

4. **No comment, header or document claims more than the code does.** A sentence such as "never misses" or "cannot happen" needs a test that would fail if it were false. Reviews found a false "never misses" in a header and a check whose name promised more than it proved.
5. **A check that guards a boundary is an allow-list, not a deny-list.** Both "this library does no input or output" checks were deny-lists at first, and both were fooled.
6. **Every protection has a negative test**: a deliberately wrong version that the test must catch. The wrong version lives in the tests, never in the library.
7. **Every safety rule has a "rule removed" run** that must fail, in addition to the test that it works.

## Tests

8. **Mutation testing is part of the work, not of the review.** The builder breaks the code on purpose, in many small ways, and reports which breakages no test notices. Reviews found 14 such survivors in the core frame and 15 in the wallet keys after the builders had declared them done.
9. **A randomised test compares against an independent model of the rule**, written from the specification and not from the code, and compares order and content, not only counts.
10. **Tests do not match loosely.** A test that searched output for the letters "prv" failed once in a few hundred runs when those letters appeared in a random address. Match the exact thing.
11. **Fault settings are shown to do something.** Two simulator profiles exercised nothing because every node died first. A test of a fault must fail if the fault never happened.
12. **Results are reported with counts, and with what was not tested.**
28. **Invariants check the property itself, not a proxy.** An invariant that checks something which usually goes with the property (a count, a flag, a state name) passes when the property fails.
29. **Mutation runners kill their children on timeout.** A mutant that hangs must be stopped with everything it started; hung mutants once loaded the build server for hours. (Added 2026-11-12)
30. **A new protection gets a cross-check against an independent implementation** wherever one can be written. The Python BOLT 8 peer, the independent signature-hash code and the independent parser each paid off. Numbers 27 onwards are added where they belong, not renumbered, so references to earlier items stay valid. (Added 2026-11-12)

## State and storage

13. **Save before send**, enforced by the runner, never by convention in each engine.
14. **Identifiers are never reused**, including across a restart and across a restore from backup.
15. **Anything that makes memory run ahead of storage is fatal for that node**: a refused step, a storage failure, storage answering out of order. The node stops and is rebuilt from what was saved.
16. **After a restart, everything saved and not known to be acknowledged is sent again.** So every message must be safe to receive twice, and out of order with newer messages.
17. **One-time signing secrets are never stored**, and a restored backup must not be able to make one repeat.
27. **A save made early in a start holds back every later send; start records last.** In a node's start step, a save comes before every send that follows it, so a save placed early delays all the resends behind it. Records written at start go last.

## Code

18. **The core calls nothing outside itself**: no files, network, clock, randomness source, environment, printing, or global state. No inline assembly. The isolation check must pass.
19. **Imported files are never edited.** A workaround goes in new code and is reported upstream.
20. **Everything from another party or a server is hostile input**: bounded, strictly parsed, fuzzed.
21. **Secrets are wiped on every path**, never appear in an error message, and are compared in constant time where compared at all.
22. **Arguments that could be confused have distinct types.** A yes/no "is mainnet" flag sat where a network value would be natural, and zero meant mainnet.
23. **No warnings**, in a normal build and under the memory-error checkers. Uninitialised bytes are checked with a tool that can see them.

## Hand-over

24. **Small pull requests.** One piece of work, reviewable in one sitting. The first core pull request was over four thousand lines and needed three rounds.
25. **The report says what was decided where the specification was silent**, so those decisions can be confirmed or overruled.
26. **Nothing is published by the builder.** The branch is fetched, opened as a pull request, reviewed by an agent that did not write it, and merged only when the review and the automated checks pass.

## Added after the third M1a review

31. **A multi-step start that reads storage must work from a fixed view, or
    record only what it has actually done.** A start that re-reads storage
    between steps can record an action (a message as "sent") against a record
    that appeared after the step began but was never acted on. Storage may
    grow during a start (late writes from a dead program, the node's own
    saves); a start must still never claim to have done what it has not.

32. **A fault the code describes must be one the test harness can produce.**
    The runner's contract allowed storage to fail from inside the executor,
    but the simulator had no way to make it happen, so a mutation that ignored
    that path looked equivalent to correct. Every path a contract names needs
    a fault that exercises it.

## Added after the 2026-12-10 signet stop

On 2026-12-10 the Slice 1.5 signet run stopped on day 1, before any factory formed (every coin was recovered). One public chain server stopped answering the build server mid-run, apparently a rate limit, and a single failed request ended every driver. The earlier run on 2026-12-09 had stopped at the same step for the same reason.

33. **Never depend on one public chain server.** Every chain read and every broadcast has at least two servers of different operators configured, and a fallback order. A server that stops answering is a normal event, not a fatal one. Tools that poll keep their load low: a long poll interval, small scans, one run funded at a time.

34. **Every network call retries, resumes and fails over.** A timeout, a refused connection, an unreachable network or a server error (`URLError`, `OSError` and the like) means "ask again, later or elsewhere", with a bounded backoff. It never ends the run. A step that is interrupted can be resumed, and a record such as "started" is written only after the thing it records has happened. Each such path has a test with a server that drops connections for a while (a regtest look-alike), and the test asserts that the run finishes with the right amounts.

## Added with replacement cycling (2026-12-10)

Owner decision C542: "record it all wherever it helps". The threat is `docs/THREAT-MODEL.md` 2.9, and the rules are `spec/exit.md` 5.4.

35. **A stuck transaction is never rebroadcast as identical bytes.** A node that already knows a txid does not announce it again, so after a cycle the miner never sees it. Each block, and after each seen eviction, send a fresh txid to several operators.

36. **Fee climbs belong to the payment, not to one step.** The climb, the budget and the stake follow the whole dated path a payment's date depends on, from its first missing tree step to its claim. The climb starts at max(estimate, 0.11 sat/vB), doubles per block lost, and reads the estimate afresh every block; the budget is one per path with a rolling share (T − paid) / k per step, and a dated step never spends past its share, because one shared budget can be drained. Every output the code claims or times out is scanned in mempools, on servers outside the host's operator, for a revealed payment secret.

37. **Fee and deadline code is tested against the attack.** Any change to bumping, deadlines or claim caps runs the regtest cycling attacker (`spec/exit.md` 11.4, CYC-1 to CYC-6b) in an empty mempool at the 0.1 sat/vB floor, where the attack is cheapest, and asserts amounts: who paid what, and whether the stake was taken.

## Added with the hostile-first rule (owner, 2026-12-21)

The hostile-host suite is `docs/design-2026-12/THREAT-MODEL-2.md` section 5 (`tests/hostile/`); the rule is recorded in full in `docs/TESTING.md`, "The hostile-first rule". The owner's points are the cases in the feature's own pull request with its normal reviewers, a cheap check per pull request, heavy work nightly and one gap-hunt review per milestone; what is marked *(derived)* is this suite's reading of them.

38. **Adversarial tests are built as we go, in the feature's own pull request**, and reviewed by that pull request's normal reviewers; there is no separate review lane for the suite. *(Derived:)* a feature that closes a threat merges only with its HH case flipped from red to green in the same pull request: the case's steps written, its line removed from `tests/hostile/expected-red.txt`, its `EXPECTED-RED` pass expression removed, and its row of THREAT-MODEL-2 5.5 set to green. *(Derived:)* a new attack found in review gets a case (red if its defence is not built) before the fix.

39. **Cheap checks run on every pull request, expensive ones nightly.** The threat-coverage check (`tools/check-hostile-cases.py`, ctest `hostile_cases_listed`) and the expected-red cases run per pull request (every targeted pattern, `tools/ci-changes.py`); the short hostile cases that need a node are selected there but skip without one, and run in the deep checks; the random adversary, long seeds, long fee stretches (`tests/hostile/feemarket.py`) and assumption checks run nightly. *(Derived:)* the nightly ones never block a pull request.

40. **One gap-hunt review per milestone** (*(derived)* balances, the signet run, mainnet, and the end of 1.0): an independent reviewer reads the threat model, the suite and the code, looking only for attacks with no case. Its findings become cases, red until their defence lands.

41. *(Derived, 2026-12-21:)* **A pull request that builds a piece of a design's build list cites its id** (for example CLAIM-SAFETY 9.7's CE-3, SG-1 or T-2) in the code that implements it, and the piece's acceptance test id (CS-n) where that test is registered. An expected-red hostile case finds its features by these ids, whatever the code is called (THREAT-MODEL-2 5.1 rule 7): the pull request that lands the last of them turns the case into a failure, and must build its switch and write its steps; a piece that cites neither leaves its case red for ever. Every hostile ctest's effective registration (command and every property, as `ctest --show-only=json-v1` gives it) is pinned by `tests/hostile/ctest-manifest.json`; the coverage check refuses any difference, any inverted, disabled or output-skipped hostile ctest, and any ignore list, and CI runs it outside ctest too. A pull request that changes a hostile ctest's registration updates the manifest in the same pull request, within the manifest's own rules.
