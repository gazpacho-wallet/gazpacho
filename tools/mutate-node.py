#!/usr/bin/env python3
"""Mutation run for the composite node (core/node): the router and the
hand-off brackets (engineering checklist item 8).

Each line of tests/node/mutants.txt is a deliberate small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
In OLD and NEW, \\n is a newline and \\\\ a backslash.

The repository's tracked files are copied to WORK/src once and configured in
WORK/build (Release). For each mutant the one file is changed, the node's
unit tests are rebuilt incrementally and run, and the file is restored. A
mutant the unit tests let through whose name has a prefix of PROGRAM (the
glue no unit test reaches) is then run against that program test too: the
program is rebuilt with the mutated file and the test's script run. A
mutant that no test notices is a survivor; one that does not compile is
reported apart. The source tree is never written. A survivor the list names
in a line "# equivalent NAME: why" (the fault changes nothing a caller can
see) or "# untested NAME: why" (a real fault these tests do not reach, with
where it is covered or why not) has been triaged; the run exits 1 if any
survivor is not triaged, or any mutant does not apply or compile.

usage: tools/mutate-node.py SOURCE-DIR WORK-DIR [-j N] [--shard I/N] [--manifest FILE] [NAME...]
       tools/mutate-node.py --check-manifests SOURCE-DIR FILE...
       tools/mutate-node.py --plan [N]

--shard I/N (I from 0) runs only the Ith of N shards of the selected mutants,
split by measured time (tools/time_shards.py): tools/node-mutant-weights.json
gives each mutant's seconds in CI (a mutant it does not list counts as its
default_s, "p95": the 95th percentile of the measured weights, so a new
mutant needs no edit of the file), and the mutants are dealt longest first, each to the shard with
the least time so far. Within a shard they run in list order (neighbours in
the list mostly change the same file, which rebuilds less). Every shard
computes the same split and checks, before running, that the N shards hold
each selected mutant exactly once. --manifest FILE writes the selection, the
shard, its mutants and the mutants it ran (each with a result line) to FILE.
--check-manifests passes only if one run's N manifests have one selection,
which is every mutant of SOURCE-DIR's list, are shards 0 to N-1 once each, and
between them ran each mutant exactly once, and N is CI's shard count: CI's
required job "node mutants" runs it. tools/node-mutant-weights.py refreshes
the weights from a CI run.

CI's shard count is written in one place: the matrix of the job
node-mutants-shard in .github/workflows/ci.yml ("shard: [0, ..., N-1]"); the
job's name and --shard take N from strategy.job-total, "node mutants" and
agent-run.yml read it from the matrix. --plan [N] (nothing is built) prints
the split of the current list at N shards (default: CI's) with each shard's
worst case (WORST below) and the smallest shard count that keeps the worst
shard within TARGET of the job's timeout-minutes; the test node_mutant_shards
fails once the worst shard passes ALARM of it.
"""
import os
import re
import shutil
import subprocess
import sys
import time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402
import time_shards  # noqa: E402

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "node-mutant-weights.json")
CI = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), ".github", "workflows", "ci.yml")
CI_JOB = "node-mutants-shard"
# A shard's worst case in minutes: its weights times SLOW, plus SETUP. Measured 2026-12-23 over 21 merge-queue
# and nightly runs (docs/notes/ci.md, "node mutants"): a shard's mutants took up to 1.42 times their weights on
# the slowest runner, and a job's checkout, install and first build took up to 4.5 minutes.
SLOW = 1.42
SETUP = 4.5
ALARM = 0.70    # of the job's timeout-minutes: the test node_mutant_shards fails above it
TARGET = 0.50   # of it: the shard count --plan proposes, so that added mutants do not reach ALARM at once

# A name with a folder is built there (the channel engine's zero-balance gate test, C513: the gate's mutants; the
# payee's, CN-18's kept release in the payment engine).
TESTS = ["node_leave",   # Slice 3, piece S3-4: the member's close request and watch duty wired (core/node/leave.c).
         # First: it is pure logic (well under a second), and the tests run in order to the first that fails,
         # so its own mutants (about 60) end here instead of after every other test.
         "node", "node_route", "node_conns", "node_timers", "node_handoff", "node_sizing", "node_hostile", "node_release", "node_exit", "node_exit_host", "action",
         "node_lobby",
         "node_solo",   # the solo tree's channel (tests/node/chan_solo.h): test_node_lobby.c over the test library
         # with the solo rebuild switched on, its modes "solo", "solo-walk" (the end
         # date, tests/node/solo_walk.h) and "solo-gate" (the zero-balance gate) alone (seconds; the rebuild of that library
         # is the greater cost). After node_lobby: a mutant killed there does not pay for this run
         "node_close", "core/channel/channel_interim",
         "core/payment/payment_payee",
         "core/payment/payment_slots",   # job invslots: the invoice slots (pay_payee.c inv_slot, payment.md PM-3a)
         "core/channel/channel_engine",   # SL2-B9 B9-5: the opening's order and S5 (chan_engine.c)
         "core/channel/channel_reconnect",   # rev285b: the channel_reestablish nonce kept for a resent commitment
         "core/channel/channel_refusals",   # rule 38: a refusal lost or repeated (chan_engine.c, channel.md 7.4, 12.1)
         "feecap",   # B0-10: the fee cap's rules (gazpacho/feecap.h)
         "core/payment/payment_ext",   # Slice 5 piece 1: the wider network's signed quote (gazpacho/payment_ext.h)
         "core/payment/payment_hnode",   # Slice 5 piece 2: the host's node port and its rules (gazpacho/host_node.h)
         "core/channel/channel_ladder", "core/channel/channel_penalty", "core/channel/channel_pfile",   # SL2-B6c: the ladders
         "core/payment/payment_payer",   # SL2-B6c: the payer's cap of 4 pending (too_many_pending)
         "core/payment/payment_extpay",   # Slice 5 piece 3: the engine's wider-network payments (pay_extpay.c)
         "core/payment/payment_onion",   # Slice 5 piece 3: the port's one-hop packet (pay_onion.c build1)
         "core/payment/payment_forward",   # claim safety (job claim1): the host's incoming delta plus D
         "core/payment/payment_route",   # claim safety I-1: fwd_delta plus D, the routing check
         "sparse",   # journal step 1: the sparse snapshot codec (core/gazpacho/sparse.c, T1.1, T1.6)
         "core/channel/channel_limits",   # claim safety I-2: L8a, the floor (chan_engine.c expiry_ok)
         "core/payment/payment_states",   # claim safety I-2, fix round 1: the view of a payment with no own route
         "core/payment/payment_deadline",   # claim safety I-2, fix round 1: no payer-chosen expiry forces the host
         "core/payment/payment_back",   # job heldpay: the records of a channel not bound again (pay_back.c, payment.md PM-13)
         "core/payment/payment_hostpay",   # job hostpay: the host pays a member's invoice (pay_hostpay.c, payment.md 15a)
         "node_j1", "core/channel/channel_j1",   # J-1: the release journaled (record codec; the engine's release)
         "core/channel/channel_ce2",   # CE-2: the rung message, its check, a covered release (chan_cover.c, chan_engine.c)
         "core/channel/channel_hostpub",   # HOST-RECOVERY.md: the host's own commitment read back (chan_hostpub.c)
         "node_hostrec",   # HOST-RECOVERY.md part 2: the recovery run by the composite (recslot.c)
         "node_planfirst_release", "node_planfirst",   # SOLO-SWITCHES.md rows 13 and 14: no funding signed without the recovery's saved plan
         "node_j1_ax_drop2",   # safety-rule.md 3b: the release_ladder's replay with the register compiled without AX-2
         # rules 39 and 40: the host's floor on the commitments still to come (channel.md 7.1). Last: with its random
         # histories the slowest of the engine's tests, and no other test's mutant should wait for it
         "core/channel/channel_feechange"]
TARGETS = ["test_" + os.path.basename(t) for t in TESTS]
# A test program run more than once, with these arguments each time (default: once, with none). test_node_leave
# holds the hostile cases of the member's close request as a mode of its own (the ctest hostile_leave), and
# some of leave.c's mutants are killed only there.
# test_channel_feechange holds its random histories as a mode of its own (the ctests channel_feechange_histories_*).
MODES = {"node_leave": [[], ["hostile"]], "node_solo": [["solo"], ["solo-walk"], ["solo-gate"], ["plan-and-walk"]],
         "core/channel/channel_feechange": [[], ["histories", "40", "0"]],
         # test_payment_hostpay part by part, the quick ones first (its random histories and the member's kill
         # matrix kill no listed mutant the other parts do not)
         "core/payment/payment_hostpay": [["zero"], ["cap"], ["twice"], ["expired"], ["other"], ["two"], ["beside"],
                                          ["locks"], ["hostile"], ["readd"], ["full"], ["kill-host"]]}

# Runs of a mode after every other test: payments on (tests/node/chan_pay_on.h) takes longer than all before it that
# these mutants would wait for; its own mutants reach it first (FIRST).
LATE = [("node_solo", ["pay-on"])]


# Mutants whose own tests come late in TESTS: these runs go first for them, and only the order changes: one they let
# through still meets every run of TESTS.
FIRST = {"rec-own-seat": [("node_solo", ["solo"])], "rec-own-stop": [("node_solo", ["solo"])],   # row 16, the node's own channels
         "rec-notice-tree": [("node_solo", ["solo"])],
         "planfirst-released": [("node_planfirst_release", [])],
         "planfirst-asked": [("node_exit_host", [])],
         "planfirst-": [("node_planfirst", [])],
         "both-": [("node_solo", ["plan-and-walk"])],
         "rec-": [("node_release", []), ("node_lobby", ["terms"]), ("node_hostrec", [])],   # HOST-RECOVERY.md part 2
         "payon-release-": [("node_release", [])],   # the release build's half of the gate
         "ch-cap-": [("core/channel/channel_limits", [])],   # the cap's own number, at the engine alone
         "hostpay-over-": [("core/payment/payment_hostpay", ["full"]), ("node_solo", ["pay-on"])],
         "pay-unbound-": [("core/payment/payment_hostpay", ["readd"])],
         "pay-over-": [("core/payment/payment_hostpay", ["readd"]), ("node_solo", ["pay-on"])],
         "pay-held-dates": [("node_solo", ["pay-on"])],
         # a start without one channel at every action, a part each: these mutants' alone, no other waits for them
         "pay-held-": [("core/payment/payment_back", []), ("core/payment/payment_back", ["held", "0", "0"]),
                       ("core/payment/payment_back", ["held", "1", "0"]), ("core/payment/payment_back", ["held", "3", "0"]),
                       ("core/payment/payment_extpay", []), ("node_solo", ["pay-on"])],
         "pay-ended-": [("core/payment/payment_back", []), ("node_solo", ["pay-on"])],
         "open-slot-": [("node_solo", ["pay-on"])],
         "pay-pick-": [("node_solo", ["pay-on"])],
         "lv-since-": [("node_solo", ["pay-on"])],
         "payon-": [("node_solo", ["pay-on"])]}   # payments on (tests/node/mutants.d/pay-on.txt)


def test_runs(build, name=""):
    """Every run of the unit tests, in order, for mutant `name`: (the run's name for the result line, the command)."""
    for prefix, runs in FIRST.items():
        if name.startswith(prefix):
            for t, extra in runs:
                yield " ".join([t] + extra), [test_exe(build, t)] + extra
    for t in TESTS:
        for extra in MODES.get(t, [[]]):
            yield " ".join([t] + extra), [test_exe(build, t)] + extra
    for t, extra in LATE:
        yield " ".join([t] + extra), [test_exe(build, t)] + extra

# Mutants no node unit test can reach are run against a program test as well, once the unit tests have let them
# through: {name prefix: (the ctest's name, the build target, the script)}. The script is run as
# `SCRIPT <the target's program> <a work folder>` and fails with a non-zero exit; for a mutant it is told to stop
# at its first failed check (GZP_STOP_AT_FIRST_FAIL=1, tests/program/gzp_harness.py Checks). The program is built, and the
# script run once on the unmutated tree (it must pass), only in a run that holds such a mutant, just before the
# first of them: that time is counted to that mutant (tools/node-mutant-weights.py times a mutant from the
# result line before it).
#   lv-glue-: Slice 3, piece S3-4: the channel part's glue for the member's close request and watch duty
#   (core/node/chanpart.c, closeslot.c), whose rules are reached through the programs only.
PROGRAM = {"lv-glue-": ("program_close_request", "gazpacho-test", "tests/program/close_request.py"),
           # hostpay-glue-: the host's local command for its own payment (core/node/chanpart.c cmd_hostpay)
           "hostpay-glue-": ("program_hostpay", "gazpacho-test", "tests/program/hostpay.py")}
PROGRAM_TIMEOUT = 900   # seconds, one run of a program test (about 2.5 minutes when it passes)


def program_of(name):
    for prefix, entry in PROGRAM.items():
        if name.startswith(prefix):
            return entry
    return None


def program_exe(build, target):
    return os.path.join(build, "program", target)


def test_exe(build, t):
    return os.path.join(build, os.path.dirname(t), "test_" + os.path.basename(t))


def unescape(text):
    out, i = [], 0
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            out.append("\n" if text[i + 1] == "n" else text[i + 1])
            i += 2
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def load(path):
    mutants, triaged = [], {}
    for where, line in mutant_lists.lines(path):
        line = line.rstrip("\n")
        if line.startswith("# equivalent ") and ":" in line:
            name, why = line[len("# equivalent "):].split(":", 1)
            triaged[name.strip()] = why.strip()
            continue
        if line.startswith("# untested ") and ":" in line:
            # A real fault no test of this list reaches: named, with where it is tested or why not.
            name, why = line[len("# untested "):].split(":", 1)
            triaged[name.strip()] = "untested: " + why.strip()
            continue
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) not in (4, 5):
            sys.exit("%s: expected 4 or 5 tab-separated fields" % where)
        nth = int(parts[4]) if len(parts) == 5 else 0
        mutants.append((parts[0], parts[1], unescape(parts[2]), unescape(parts[3]), nth))
    return mutants, triaged


def replaced(text, old, new, nth):
    count = text.count(old)
    if nth == 0:
        if count != 1:
            return None, "occurs %d times" % count
        return text.replace(old, new, 1), None
    if count < nth:
        return None, "occurs %d times, wanted occurrence %d" % (count, nth)
    at = -1
    for _ in range(nth):
        at = text.index(old, at + 1)
    return text[:at] + new + text[at + len(old):], None


def pick(mutants, k, n, weights, default):
    """Shard K of N by measured time, in list order, and each shard's seconds. split() raises unless the N
    shards hold each mutant exactly once."""
    shards, load_s = time_shards.split([m[0] for m in mutants], n, weights, default)
    mine = set(shards[k])
    return [m for m in mutants if m[0] in mine], load_s


def worst_minutes(load_s):
    """The fullest shard's worst case in minutes (on the slowest runner seen, with setup)."""
    return max(load_s) / 60 * SLOW + SETUP


def ci_shards(ci=CI):
    """CI's node mutant shard count (the matrix of node-mutants-shard) and the job's timeout-minutes."""
    with open(ci) as f:
        text = f.read()
    n = time_shards.ci_matrix_count(text, CI_JOB)
    block = text[text.index("\n  %s:\n" % CI_JOB):]
    block = block[:block.index("\n\n")]
    return n, int(re.search(r"\n    timeout-minutes: (\d+)\n", block).group(1))


def plan(mutants, n, limit, weights, default):
    """The text of --plan, the smallest shard count within TARGET of limit, and the worst case at n."""
    names = [m[0] for m in mutants]
    _, load_s = time_shards.split(names, n, weights, default)
    worst = worst_minutes(load_s)
    need = 1
    while worst_minutes(time_shards.split(names, need, weights, default)[1]) > TARGET * limit:
        need += 1
    unweighed = [x for x in names if x not in weights]
    out = ["%d node mutants, %.0f minutes by the weights (%d not in %s, counted as %ss each)" % (
               len(names), sum(load_s) / 60, len(unweighed), os.path.basename(WEIGHTS), default),
           "%d shards, minutes of mutant time: %s" % (n, " ".join("%.1f" % (t / 60) for t in load_s)),
           "the fullest shard's worst case (x%.2f + %.1f): %.1f minutes, %.0f %% of the %d-minute limit "
           "(alarm at %.0f %%)" % (SLOW, SETUP, worst, 100 * worst / limit, limit, 100 * ALARM),
           "the smallest shard count within %.0f %% of the limit: %d" % (100 * TARGET, need)]
    return "\n".join(out), need, worst


def run(cmd, cwd=None, timeout=600):
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
        return r.returncode, r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        return 124, "timeout"


def main():
    args = sys.argv[1:]
    if args[:1] == ["--check-manifests"]:
        if len(args) < 3:
            sys.exit(__doc__)
        root = os.path.abspath(args[1])
        mutants, _ = load(os.path.join(root, "tests/node/mutants.txt"))
        n, _ = ci_shards(os.path.join(root, ".github", "workflows", "ci.yml"))
        return time_shards.check_manifests(args[2:], "the node mutant shards", "mutant",
                                           expect=[m[0] for m in mutants], shards=n)
    if args[:1] == ["--plan"]:
        ci_n, limit = ci_shards()
        try:
            n = int(args[1]) if len(args) > 1 else ci_n
        except ValueError:
            sys.exit("--plan wants a shard count")
        if n < 1:
            sys.exit("--plan wants a shard count of at least 1")
        weights, default = time_shards.load_weights(WEIGHTS)
        mutants, _ = load(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                       "tests/node/mutants.txt"))
        text, need, _ = plan(mutants, n, limit, weights, default)
        print(text)
        print("CI runs %d (the matrix of %s in .github/workflows/ci.yml, the one place the count is written)" % (
            ci_n, CI_JOB))
        return 0
    jobs = "4"
    if "-j" in args:
        i = args.index("-j")
        jobs = args[i + 1]
        del args[i:i + 2]
    shard = None
    if "--shard" in args:
        i = args.index("--shard")
        try:
            k, n = (int(x) for x in args[i + 1].split("/"))
        except (ValueError, IndexError):
            sys.exit("--shard wants I/N, as 0/4")
        if not (n > 0 and 0 <= k < n):
            sys.exit("--shard wants 0 <= I < N")
        shard = (k, n)
        del args[i:i + 2]
    manifest = None
    if "--manifest" in args:
        i = args.index("--manifest")
        if i + 1 >= len(args):
            sys.exit("--manifest wants a file")
        manifest = os.path.abspath(args[i + 1])
        del args[i:i + 2]
    if len(args) < 2:
        sys.exit(__doc__)
    source, work, only = os.path.abspath(args[0]), os.path.abspath(args[1]), set(args[2:])
    src, build = os.path.join(work, "src"), os.path.join(work, "build")
    mutants, triaged = load(os.path.join(source, "tests/node/mutants.txt"))
    # A triage line whose mutant is not in the list is stale (review of #89,
    # L2): in a full run (no names given; a shard is still the full list) it
    # fails the run.
    names = set(m[0] for m in mutants)
    orphans = sorted(n for n in triaged if n not in names)
    for n in orphans:
        print("ORPHAN   %s (a triage line with no such mutant)" % n, flush=True)
    if only:
        mutants = [m for m in mutants if m[0] in only]
    selection = [m[0] for m in mutants]
    k, n = shard or (0, 1)
    weights, default = time_shards.load_weights(WEIGHTS)
    mutants, load_s = pick(mutants, k, n, weights, default)
    mine = set(m[0] for m in mutants)
    if shard:
        unweighed = [x for x in selection if x not in weights]
        print("shards by measured time (%s), minutes of mutant time: %s" % (
            os.path.basename(WEIGHTS), " ".join("%d:%.1f" % (j, t / 60) for j, t in enumerate(load_s))), flush=True)
        if unweighed:
            print("not in the weights file, counted as %ss each: %s" % (default, " ".join(unweighed)), flush=True)
        print("shard %d of %d: %d mutants" % (k, n, len(mutants)), flush=True)
    shutil.rmtree(src, ignore_errors=True)
    os.makedirs(src)
    code, files = run(["git", "ls-files", "-co", "--exclude-standard"], cwd=source)
    for rel in files.splitlines():
        if os.path.isfile(os.path.join(source, rel)):
            os.makedirs(os.path.dirname(os.path.join(src, rel)) or src, exist_ok=True)
            shutil.copy2(os.path.join(source, rel), os.path.join(src, rel))
    if not os.path.exists(os.path.join(build, "CMakeCache.txt")):
        code, out = run(["cmake", "-S", src, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DGZ_VALGRIND_TESTS=OFF",
                         "-DGZ_MUTATION_BUILD=ON"])
        if code:
            sys.exit("configure failed:\n" + out[-3000:])
    make = ["cmake", "--build", build, "-j", jobs, "--target"] + TARGETS
    code, out = run(make, timeout=3600)
    if code:
        sys.exit("the unmutated tree does not build:\n" + out[-3000:])
    for t, cmd in test_runs(build):
        code, out = run(cmd)
        if code:
            sys.exit("the unmutated tree fails test %s:\n%s" % (t, out[-2000:]))
    # The line before the first mutant's: tools/node-mutant-weights.py times each mutant from the line before it.
    print("unmutated tree built and its tests pass", flush=True)
    killed, survivors, broken = [], [], []
    start = time.time()
    ready = set()   # the program tests built and seen passing on the unmutated tree

    def program_run(entry, stop_early=False):
        """Build the program and run its test; (0, text) when it passes. stop_early: the test stops at its
        first failed check (a mutant's run: only whether it fails is wanted)."""
        code, out = run(["cmake", "--build", build, "-j", jobs, "--target", entry[1]], timeout=3600)
        if code:
            return -1, out
        scratch = os.path.join(work, "program-" + entry[0])
        shutil.rmtree(scratch, ignore_errors=True)
        env = dict(os.environ)
        env.pop("GZP_STOP_AT_FIRST_FAIL", None)
        if stop_early:
            env["GZP_STOP_AT_FIRST_FAIL"] = "1"
        try:
            r = subprocess.run([sys.executable, os.path.join(src, entry[2]), program_exe(build, entry[1]), scratch],
                               capture_output=True, text=True, timeout=PROGRAM_TIMEOUT, env=env)
            return r.returncode, r.stdout + r.stderr
        except subprocess.TimeoutExpired:
            return 124, "timeout"

    for name, rel, old, new, nth in mutants:
        path = os.path.join(src, rel)
        prog = program_of(name)
        if prog and prog[0] not in ready:
            code, out = program_run(prog)
            if code:
                sys.exit("the unmutated tree %s %s:\n%s" % ("does not build" if code == -1 else "fails test",
                                                            prog[1] if code == -1 else prog[0], out[-3000:]))
            ready.add(prog[0])
        with open(path, encoding="utf-8") as f:
            original = f.read()
        text, why = replaced(original, old, new, nth)
        if text is None:
            broken.append((name, "does not apply: " + why))
            print("BROKEN   %s (%s)" % (name, why), flush=True)
            continue
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        try:
            code, out = run(make, timeout=1800)
            if code:
                broken.append((name, "does not compile"))
                errors = [line for line in out.splitlines() if "error" in line][:3]
                print("NOBUILD  %s" % name, flush=True)
                for line in errors:
                    print("         " + line, flush=True)
                continue
            by = None
            for t, cmd in test_runs(build, name):
                code, out = run(cmd, timeout=300)
                if code:
                    by = t
                    break
            if not by and prog:
                code, out = program_run(prog, stop_early=True)
                if code == -1:
                    broken.append((name, "does not compile"))
                    errors = [line for line in out.splitlines() if "error" in line][:3]
                    print("NOBUILD  %s" % name, flush=True)
                    for line in errors:
                        print("         " + line, flush=True)
                    continue
                if code:
                    by = prog[0]
            if by:
                killed.append((name, by))
                print("killed   %s (by %s)" % (name, by), flush=True)
                if name in triaged:   # review of #89, L2: its triage line is now wrong
                    print("NOTE     %s is killed but still triaged: drop its triage line" % name, flush=True)
            else:
                survivors.append(name)
                print("SURVIVED %s%s" % (name, " (triaged: %s)" % triaged[name] if name in triaged else ""), flush=True)
        finally:
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(original)
    run(make, timeout=1800)
    if manifest:
        ran = [b[0] for b in broken] + [x[0] for x in killed] + survivors
        time_shards.write_manifest(manifest, k, n, selection, mine, ran)
    untriaged = [s for s in survivors if s not in triaged]
    print("mutants %d: killed %d, survived %d (triaged %d), not applied or not compiled %d, %.0f s"
          % (len(mutants), len(killed), len(survivors), len(survivors) - len(untriaged), len(broken),
             time.time() - start))
    if orphans and not only:
        print("%d orphaned triage lines" % len(orphans))
    return 1 if untriaged or broken or (orphans and not only) else 0


if __name__ == "__main__":
    sys.exit(main())
