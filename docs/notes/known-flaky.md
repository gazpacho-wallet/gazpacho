Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

# Known flaky tests

Tests that are known to fail now and then without a product fault, with the measured rates, and why each is left strict. A test listed here is not loosened, skipped or retried to make it pass. Each entry names its follow-up. Remove the entry when the follow-up lands.

## program_chain_stub: "a slow chain server does not hold the loop" and its SIGTERM check

`tests/program/chain_stub.py`, the "slow" phase (unchanged from main; written 2026-12-21 with PR #362).

**What it checks.** The stub answers every tip read after 3 s. The program runs with a 50 ms test timer. After 8 s of wall time the test requires at least 60 timer fires (the loop was not held by the network), then SIGTERMs the program and requires it to be gone within 2 s (the stop does not wait for the chain request in progress).

**Why it flakes.** Both checks use the test's wall clock. On a loaded or CPU-throttled machine, and more under a sanitizer build, the loop is scheduled less often than every 50 ms, so fewer than 60 fires land in the window. The stop's wall time also includes the process's exit work, which under ASan includes LeakSanitizer's scan (about 0.5 to 0.7 s measured after the program's own `stopped` line).

**Measured rates.**

| Build, load | Fire count | SIGTERM bound | Source |
|---|---|---|---|
| ASan+UBSan, a `-j3` build alongside (load 4 to 10) | 42 to 52 fires instead of 60 in failing runs | 17 of 50 runs over 2 s (this rate was taken with PR #362's first version of the test, whose SIGTERM bound is main's) | PR #362, first round |
| ASan+UBSan, three CPU-bound processes alongside, 2-CPU quota | passed | 15 of 50 over 2 s (2.0 to 4.1 s); main's measurement of the same binary: 1 of 6 | review of PR #362, re-check 1 |
| Release, the same load | 50 of 50 passed | 50 of 50 passed | review of PR #362, re-check 1 |
| Main's test as it is, ASan+UBSan, 2-CPU quota, seven other test loops alongside (load 2.1 to 8.7) | 2 of 50 runs failed (57 and 48 fires) | 50 of 50 passed (0.7 to 1.1 s in the failing runs) | PR #362, final round |
| Main's test as it is, Release, the same load | 50 of 50 passed | 50 of 50 passed | PR #362, final round |

CI runs targeted tests with `ctest -j 4` on 4 vCPUs and a sanitizer build, which is the condition where it fails.

**Why it stays as it is.** PR #362 tried three replacements; each one was either looser than main or flaky in a new way:
1. Counting 60 fires while the stub held a read, with no time limit: a loop that waited for the network passed once the program's own request timed out (46 s). Looser than main.
2. The same count, tied to reads the program still had open: a loop held up to about 2 s on every turn still passed (no rate). Looser than main.
3. A rate on the program's own clock (each fire's `late_ms`, at most 20 missed 50 ms periods in all): it killed every mutant, but failed 2 of 50 Release runs under CPU quota throttling. In those runs nearly every turn came about one period late and no single turn was held. A new flake.

The owner's rule for this case: if a check cannot be made both stable and at least as strict, main's check stays unchanged. So it stays.

**Follow-up (open).** Replace the check only with one that is at least as strict as main's and stable under load:
- Pace: over the fires while the program holds a read open, the **median** `late_ms` under 100 ms (a hold on every turn) and the **max** `late_ms` under 1000 ms (one long hold), on the program's monotonic clock. Order statistics, not a sum, so many short scheduling delays do not add up. Show that the mutants `cs-loop-waits-worker`, `cs-loop-waits-worker-1s` and `cs-loop-held-once-3s` (all in PR #362's history) fail it. Then run 50 times in Release and in ASan under CPU quota load.
- Stop: the same 2 s bound measured from the signal handler to the program's `stopped` line (`since_signal_ms`, test build only), plus a looser bound (for example 10 s) on the exit after that line, so a hang in teardown is still caught.
- Until then, a failure of either check on a loaded sanitizer runner is this known issue. A failure in Release at normal load is not; look into it as a real one.
