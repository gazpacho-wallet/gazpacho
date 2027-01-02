#!/usr/bin/env python3
"""CI's valgrind run: tools/valgrind-tests.py with the arguments CI gives it.

    python3 -I tools/ci-valgrind.py BUILD_DIR [--shard I/N] [--manifest FILE] [--include REGEX] [--exclude REGEX] [--known-only]

The one list of the shorter cases that every test runs with under memcheck,
used by ci.yml's valgrind shards and by agent-run.yml, so an agent's run is
CI's. --shard and --manifest go to valgrind-tests.py (the shards are split by
the measured times in tools/valgrind-weights.json). The 1,000-seed simulator
run takes over eight minutes under valgrind; 200 seeds of the same length
here, all 1,000 in every other build. The payee's 1,000 receipts on one channel
took 47 minutes by itself: 200 receipts here, all 1,000 in the gcc build's shard
"serial" and in the deep checks. storage_vector_e2r (Argon2id at 256 MiB)
is E2's code at more memory and is always left out. The signing sections run
their "tiny" sets (every path, fewer seeds) and the engine fuzzer a short run:
the full sets take hours here. That holds for every test that runs one of
those sections (TINY_SECTIONS) of test_signing, test_signing_port or
test_signing_route, whatever its name: one that ARGS does not name (such as a
section run again with explanations on, signing_golden_explained) is given its
section's tiny set too, and the run says so. Its time is not in the weights
until measured, and in full it would hold its shard to the job's limit (#211's
group, 2026-12-24).

Without --include or --exclude every --args below is passed, and
valgrind-tests.py fails if one of them names no test, as in CI. With them
(agent runs), only the --args of tests they select are passed. With
--known-only (agent-run.yml's fallback, for a branch that has no copy of this
file and so may lack tests that main has added since), only the --args of
tests that BUILD_DIR registers are passed; every registered test still runs
under memcheck, and CI never passes it.

A test and its twin (the same test over the test builds' copy of a library,
solocopy_NAME or NAME_solocopy) must have the same case here, or the run stops
before any test: a twin left out would run whole, unseen, in a shard planned
for its original's short case (rev472f L2). Standard library only.
"""
import argparse
import json
import os
import re
import subprocess
import sys


def registered(build):
    """The test names BUILD_DIR's ctest lists."""
    out = subprocess.run(["ctest", "--test-dir", build, "-N"], stdout=subprocess.PIPE, check=True).stdout.decode()
    return {m.group(1) for m in re.finditer(r"Test +#\d+: (\S+)", out)}


def commands(build):
    """Each registered test's command (a list), from ctest --show-only=json-v1."""
    info = json.loads(subprocess.run(["ctest", "--test-dir", build, "--show-only=json-v1"],
                                     stdout=subprocess.PIPE, check=True).stdout.decode())
    return {t["name"]: t.get("command") or [] for t in info.get("tests", [])}


# The signing sections with a "tiny" set, and the programs that run them (tests/signing/test_signing.c).
TINY_SECTIONS = ("blocks", "decoders", "golden", "model", "model-1", "model-2", "faults", "honest", "t1", "crashes",
                 "restores", "errors", "errors-1", "errors-2")
SIGNING_PROGRAMS = ("test_signing", "test_signing_port", "test_signing_route")


def tiny_specs(cmds, named):
    """--args for each test that runs a section of TINY_SECTIONS in full and that `named` (ARGS) does not name."""
    out = []
    for name, cmd in sorted(cmds.items()):
        if (name not in named and len(cmd) == 2 and os.path.basename(cmd[0]) in SIGNING_PROGRAMS and
                cmd[1] in TINY_SECTIONS):
            out.append("%s=%s tiny" % (name, cmd[1]))
    return out


ALWAYS_EXCLUDED = r"^storage_vector_e2r$"

ARGS = [
    "sim_seeds=200 400 1 0", "journal_fuzz=3000 7",
    "tree_crosscheck=short", "journal_fuzz_model=200 1", "journal_fuzz_open=3000 1",
    "lobby_sim_profile_0=3 0", "lobby_sim_profile_1=3 1",
    "lobby_sim_profile_2=3 2", "lobby_sim_profile_3=3 3",
    "lobby_fuzz=3000 2", "lobby_fuzz_seq=300 2",
    "api_http_fuzz=3000", "api_json_fuzz=20000",
    "node_fuzz=300", "node_hostile=6 400", "sim_profile_6=25 300 1 6",
    "node_lobby=1500 1", "lobby_hostile=3000 2",
    "node_exit_choice=exit-choice 60",   # the whole table and 60 runs of the model (400 without)
    "chain_fuzz_parse=20000", "chain_fuzz_watch=1500", "chain_guard=threads",
    "journal_fuzz_sealed=300", "storage_fuzz_sc_counter=2000",
    "signing_blocks=blocks tiny", "signing_decoders=decoders tiny",
    "signing_golden=golden tiny", "signing_model_1=model-1 tiny", "signing_model_2=model-2 tiny",
    "signing_faults=faults tiny", "signing_honest=honest tiny",
    "signing_t1=t1 tiny", "signing_crashes=crashes tiny",
    "signing_restores=restores tiny", "signing_errors_1=errors-1 tiny", "signing_errors_2=errors-2 tiny",
    "signing_fuzz=1000 2",
    "signing_fuzz_replay=1000",
] + [
    # The same sections and fuzzer on the engine's signer port and with routing by purpose (test_signing_port,
    # test_signing_route, fuzz_signing_port): the same shorter cases as the key hook's runs above.
    "signing_%s_%s=%s tiny" % (build, s.replace("-", "_"), s) for build in ("port", "route")
    for s in ("blocks", "decoders", "golden", "model-1", "model-2", "faults", "honest", "t1", "crashes", "restores",
              "errors-1", "errors-2")
] + [
    "signing_fuzz_port=1000 2",
] + [
    "fuzz_tree_agree=40",
    "test_payment_slots_1000=long 200",
    # the member's balance in the signer (signer-process.md P-5): a kill at every tenth action, four histories at the cap,
    # and in the whole test what hostile_signer_balance and the kills do not run
    "signer_balance_kill_host=kill host 10", "signer_balance_kill_member=kill member 10",
    "signer_balance_race=race 0 4", "test_signer_balance=rest",
    # the host's recovery in the node (HOST-RECOVERY.md part 2): the rules and two random worlds of each kind
    "node_hostrec=worlds 2", "hostile_hh40_host_recovery_program=hostile 1",
]


def twins_without(cmds, args):
    """The twins among the registered tests CMDS ({name: command}) whose case under memcheck is not their original's in
    ARGS: [(twin, the case its original has or None, the case it has or None)]. A twin is the same test over the test
    builds' copy of a library (signer/CMakeLists.txt and core/tree), named solocopy_NAME or NAME_solocopy beside a
    registered NAME. Read from what ctest registered, so one registered in a loop is seen like any other."""
    given = dict(a.split("=", 1) for a in args)
    out = []
    for twin in sorted(cmds):
        name = (twin[len("solocopy_"):] if twin.startswith("solocopy_") else
                twin[:-len("_solocopy")] if twin.endswith("_solocopy") else None)
        if name in cmds and given.get(twin) != given.get(name):
            out.append((twin, given.get(name), given.get(twin)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--shard", default=None)
    ap.add_argument("--manifest", default=None)
    ap.add_argument("--include", default=None)
    ap.add_argument("--exclude", default=None)
    ap.add_argument("--known-only", action="store_true")
    a = ap.parse_args()
    known = registered(a.build) if a.known_only else None
    exclude = ALWAYS_EXCLUDED + ("|" + a.exclude if a.exclude else "")
    cmd = [sys.executable, "-I", os.path.join(os.path.dirname(os.path.abspath(__file__)), "valgrind-tests.py"),
           a.build, "--exclude", exclude]
    if a.include:
        cmd += ["--include", a.include]
    if a.shard:
        cmd += ["--shard", a.shard]
    if a.manifest:
        cmd += ["--manifest", a.manifest]
    named = {spec.partition("=")[0] for spec in ARGS}
    cmds = commands(a.build)
    derived = tiny_specs(cmds, named)
    for spec in derived:
        print("ci-valgrind: %s runs a signing section in full: given its tiny set (%s)" % tuple(spec.split("=", 1)), flush=True)
    for spec in ARGS + derived:
        name = spec.partition("=")[0]
        if a.include and not re.search(a.include, name):
            continue
        if a.exclude and re.search(a.exclude, name):
            continue
        if known is not None and name not in known:
            print("ci-valgrind: --known-only: %s is not registered in this build, its --args left out" % name)
            continue
        cmd += ["--args", spec]
    wrong = twins_without(cmds, ARGS + derived)
    for twin, want, got in wrong:
        print("%s: %s has %s under memcheck and its original has %s: give both the same in ARGS (tools/ci-valgrind.py)" % (
            "note" if a.known_only else "::error::ci-valgrind", twin, got or "its whole case", want or "its whole case"), flush=True)
    if wrong and not a.known_only:   # the fallback for a branch without this file: that branch may have twins ARGS does not know
        return 1
    return subprocess.run(cmd).returncode


if __name__ == "__main__":
    sys.exit(main())
