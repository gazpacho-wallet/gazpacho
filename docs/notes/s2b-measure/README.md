# Slice 2b measurements

The programs behind the [M] and [I] figures of
`docs/design-2026-12/SIGNING-64.md`. They are design evidence, not part of
the build; nothing here is compiled by CMake or run by CI.

| File | What it gives | Section |
|---|---|---|
| `sizes.c` | `sizeof` of the signing engine's structures and its message and record bounds | 2.2, 7.3 |
| `bench.md` | MuSig2 operation times at n signers (a warm-up pass, then timed repetitions) | 6 |
| `budget.c` | The node's step budgets: `LIST_ACTIONS_NEEDED` and `LIST_BYTES_NEEDED` (copied from `core/node/composite.c`), the exit and channel parts' terms, `chp_t` and `xs_hmem` | 2.1, 7.7 |
| `final-variant.patch` | The header edits behind section 7.7's final row (65 participants, 512 items, exit bounds keyed to 191 tree transactions, 64 channels, 8,192 actions) | 7.7 |
| `model.py` | Items, signer slots and message sizes of a design-2 creation round for one shape | 3 |
| `shapes.py` | `model.py` over every shape `spec/terms.md` 4.1 allows | 3 |
| `attempts.py` | The attempts Monte Carlo: four steps, colluding seats, a common overrun | 5 |

## How to run

Build Gazpacho once (any build directory), so that secp256k1-zkp is fetched
at the commit `CMakeLists.txt` pins. Below, `B` is that build directory and
`S` is the source tree.

- Sizes: `gcc-13 -std=c11 -I$S/core/signing/include -I$S/core/lobby/include -I$S/core/gazpacho/include -I$S/core/tree/include -I$B/_deps/secp256k1-zkp-src/include sizes.c -o sizes && ./sizes`.
  For the raised constants, copy `signing.h` and `round_msg.h` into a scratch
  include directory placed first on the path, and edit the constants there.
- Benchmark: save the code block of `bench.md` as `bench.c` outside the tree, link it against `libsecp256k1.a` from `B` with `-O2`;
  `./bench <n> <repetitions>` for n = 2, 3, 5, 9, 65, 129, 50 repetitions.
  Run it alone (on the build server, under its heavy-run gate).
- Budgets: compile `budget.c` with `core/node` and the include directories of
  every `core/*` part on the path. Its first line turns the static assertions
  off, because a raised constant fails them before the program can print by
  how much. For a variant, copy the headers the patch names into a scratch
  directory placed first on the include path and apply
  `final-variant.patch` there (never to the tree). Build once without and
  once with `-DGZ_TEST_KINDS`, as test builds add the test engines' terms.
- Models: `python3 -I model.py`, `python3 -I shapes.py`, `python3 -I attempts.py`
  (20,000 trials, seed 7).

Test keys only. No program here touches a wallet, a node or a network.
