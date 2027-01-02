#!/usr/bin/env python3
"""Mutation run for signer/ and the two S1 checks (docs/notes/signer.md 8).

Each line of signer/tests/mutants.txt is a deliberate small fault, one per
check:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
In OLD and NEW, \\n is a newline, \\t a tab and \\\\ a backslash.

The repository's tracked files are copied to WORK/src once. A mutant of a
file under signer/ rebuilds test_signer, test_signer_vectors, test_signer_sweep and test_signer_sweep_raw (host_sweep),
test_signer_chan_sign, test_signer_chan_sign_off35 and test_signer_channel (the channel signer), test_signer_balance (the member's balance), test_signer_hold and test_signer_round (the
tree hold, the round operations and the creation checks), test_signer_hold_solo (the solo tree's hold; solo-3),
test_signer_tower and test_signer_tower_session (the tower keys), test_signer_ax_drop1 and
test_signer_ax_drop2, test_signer_ax_drop17 and test_signer_round_ax_drop9
(the register of automatic families without AX-1, AX-2, AX-17, then AX-9; a mutant of
core/gazpacho/autospend.c, the register, runs the same tests)
incrementally in WORK/build (configured once, Release, GZ_MUTATION_BUILD) and runs them; a mutant of a file under tools/ runs
that tool's own test (tests/tools/test_check_*.py) on the copy. A mutant of
core/channel/ (solo-3: CN-1b) runs the signer's tests and test_channel and
test_channel_engine. The file is
restored after each. Every signer test has a twin built against the test
builds' own copy of the signer (<target>_solocopy; signer/CMakeLists.txt): a
mutant is killed only when the release copy's tests kill it and the copy's
tests kill it too, each alone. A mutant that no test notices, in either copy, is a survivor; one that
does not compile is reported apart. A survivor the list names in a line
"# equivalent NAME: why" has been triaged; the run exits 1 if any survivor is
not triaged, or any mutant does not apply or compile.

usage: tools/mutate-signer.py SOURCE-DIR WORK-DIR [-j N] [--shard I/N] [--manifest FILE] [NAME...]
       tools/mutate-signer.py --check-manifests SOURCE-DIR FILE...
       tools/mutate-signer.py --plan [N]

--shard I/N (I from 0) runs only the Ith of N shards of the selected mutants,
split by measured time exactly as tools/mutate-node.py does
(tools/time_shards.py): tools/signer-mutant-weights.json gives each mutant's
seconds in CI (a mutant it does not list counts as its default_s, "p95": the
95th percentile of the measured weights; a few new mutants need no edit of the
file, but the test signer_mutant_shards fails once more than UNMEASURED of the
list has no measured weight), and the
mutants are dealt longest first, each to the shard with the least time so
far; within a shard they run in list order. Every shard computes the same
split and checks, before running, that the N shards hold each selected mutant
exactly once. --manifest FILE writes the selection, the shard, its mutants
and the mutants it ran (each with a result line) to FILE. --check-manifests
passes only if one run's N manifests have one selection, which is every
mutant of SOURCE-DIR's list, are shards 0 to N-1 once each, and between them
ran each mutant exactly once, and N is CI's shard count: CI's required job
"signer mutants" runs it.
Output is line-buffered, so CI's time stamps time each mutant:
tools/node-mutant-weights.py --signer refreshes the weights from a CI run.

CI's shard count is written in one place: the matrix of the job
signer-mutants-shard in .github/workflows/ci.yml ("shard: [0, ..., N-1]"); the
job's name and --shard take N from strategy.job-total, "signer mutants" and
agent-run.yml read it from the matrix. --plan [N] (nothing is built) prints
the split of the current list at N shards (default: CI's) with each shard's
worst case (WORST below) and the smallest shard count that keeps the worst
shard within TARGET of the job's timeout-minutes; the test
signer_mutant_shards fails once the worst shard passes ALARM of it.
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

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "signer-mutant-weights.json")
CI = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), ".github", "workflows", "ci.yml")
CI_JOB = "signer-mutants-shard"
# A shard's worst case in minutes: its weights times SLOW, plus SETUP. Measured 2026-12-29 over the 18 shard jobs
# of three merge-queue runs (docs/notes/ci.md, "signer mutants"): the weights are each mutant's slowest time, but
# most mutants never ran on the slowest runner; had the whole list run there, it would take 1.25 times its
# weights. A job's checkout, install and first build took up to 2.2 minutes (one package install that stalled for
# 25 minutes is not counted: no shard count helps against it).
SLOW = 1.25
SETUP = 2.3
# Both copies (SOLO-SWITCHES.md 7 step 7): each mutant of the signer's sources is now built into the release signer
# and into the test builds' copy, and both copies' tests run. The weights were measured with the release copy
# alone. Until they are measured again from a run of this runner (tools/node-mutant-weights.py --signer), a mutant
# counts BOTH times its weight, and the first build BOTH times SETUP: an upper bound, not a measurement (a copy's
# tests now stop at the first that kills, which the bound does not count). A mutant of core/channel runs the
# channel's own tests once, whatever the copy, so only the signer's share of its time is counted again: its weight
# or a usual mutant's whole time (the default), whichever is less. A mutant of a tool runs the tool's test once.
# Set BOTH to 1.0 in the change that refreshes the weights.
BOTH = 2.0
# The share of the list that may have no measured weight, and the least default_s such a mutant may be given (the
# 95th percentile of the times measured 2026-12-29 is 22.7 s). In December 87 of 567 were unmeasured at 14.4 s and
# took up to 23 s, so the plan said 19.6 minutes a shard and the jobs took 24 to 45.
UNMEASURED = 0.05
DEFAULT_FLOOR = 22.0
ALARM = 0.60    # of the job's timeout-minutes: the test signer_mutant_shards fails above it
TARGET = 0.50   # of it: the shard count --plan proposes, so that added mutants do not reach ALARM at once

# The files whose mutants rebuild and run the signer's tests: signer/ and the register of automatic families the
# signer admits from (core/gazpacho/autospend.c, spec/safety-rule.md 3b), and the check of purpose 0x0612 (which is
# off), wallet/sweep/, that test_signer_msweep links.
SIGNER_TREES = ("signer/", "core/gazpacho/autospend.c", "wallet/sweep/")

TOOL_TESTS = {
    "tools/check-tags.py": "tests/tools/test_check_tags.py",
    "tools/check-signer-boundary.sh": "tests/tools/test_check_signer_boundary.py",
}


def unescape(text):
    out, i = [], 0
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            out.append({"n": "\n", "t": "\t"}.get(text[i + 1], text[i + 1]))
            i += 2
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def load(path):
    mutants, triaged = [], {}
    for where, line in mutant_lists.lines(path):
        line = line.rstrip("\n")
        if line.startswith("# equivalent "):
            name, _, why = line[len("# equivalent "):].partition(":")
            triaged[name.strip()] = why.strip()
            continue
        if not line.strip() or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) not in (4, 5):
            sys.exit("%s: want NAME, FILE, OLD, NEW [, N]" % where)
        mutants.append((parts[0], parts[1], unescape(parts[2]), unescape(parts[3]),
                        int(parts[4]) if len(parts) == 5 else 0))
    return mutants, triaged


def apply(text, old, new, n):
    count = text.count(old)
    if n == 0:
        if count != 1:
            return None
        return text.replace(old, new, 1)
    if n > count:
        return None
    at = -1
    for _ in range(n):
        at = text.find(old, at + 1)
    return text[:at] + new + text[at + len(old):]


def release_view(src, text):
    """`text` as the release libraries compile it, without what the test builds' copies alone compile: read by
    tests/exit/check_solo_unreachable.py's own reader, the check that holds that view to the text before the
    switch. Loaded from its file, and no bytecode written beside it (that check reads its folder)."""
    import importlib.util
    path = os.path.join(src, "tests", "exit", "check_solo_unreachable.py")
    spec = importlib.util.spec_from_file_location("check_solo_unreachable", path)
    mod = importlib.util.module_from_spec(spec)
    was, sys.dont_write_bytecode = sys.dont_write_bytecode, True
    try:
        spec.loader.exec_module(mod)
    finally:
        sys.dont_write_bytecode = was
    # its lines that hold something: the reader keeps a blank line for each line it leaves out, so a mutant that takes
    # a whole line from the copies' code would shift that count and look like a change of the release
    return [line for line in mod.release(text)[0].split("\n") if line.strip()]


def both_weights(mutants, weights, default):
    """Each mutant's seconds with both copies (BOTH above), from the weights measured with one: every name, so
    that no default is left to apply."""
    out = {}
    for m in mutants:
        w = weights.get(m[0], default)
        if m[1] in TOOL_TESTS:
            out[m[0]] = w
        elif m[1].startswith("core/channel/"):
            out[m[0]] = w + (BOTH - 1) * min(w, default)
        else:
            out[m[0]] = BOTH * w
    return out


def pick(mutants, k, n, weights, default):
    """Shard K of N by measured time, in list order, and each shard's seconds. split() raises unless the N
    shards hold each mutant exactly once."""
    shards, load_s = time_shards.split([m[0] for m in mutants], n, both_weights(mutants, weights, default), default)
    mine = set(shards[k])
    return [m for m in mutants if m[0] in mine], load_s


def worst_minutes(load_s):
    """The fullest shard's worst case in minutes (on the slowest runner seen, with setup)."""
    return max(load_s) / 60 * SLOW + SETUP * BOTH


def stale_weights(names, weights, default):
    """Why the weights cannot be trusted for this list (empty if they can): too many mutants with no measured
    weight, or a default too low for them."""
    out = []
    missing = [x for x in names if x not in weights]
    if len(missing) > UNMEASURED * len(names):
        out.append("%d of %d mutants have no measured weight (at most %.0f %%): measure them from a run of the shards, "
                   "python3 -I tools/node-mutant-weights.py --signer --run RUN_ID: %s" % (
                       len(missing), len(names), 100 * UNMEASURED, " ".join(missing)))
    if default < DEFAULT_FLOOR:
        out.append("the default of an unmeasured mutant is %ss, under the %ss measured: refresh the weights" % (
            default, DEFAULT_FLOOR))
    return out


def ci_shards(ci=CI):
    """CI's signer mutant shard count (the matrix of signer-mutants-shard) and the job's timeout-minutes."""
    with open(ci) as f:
        text = f.read()
    n = time_shards.ci_matrix_count(text, CI_JOB)
    block = text[text.index("\n  %s:\n" % CI_JOB):]
    block = block[:block.index("\n\n")]
    return n, int(re.search(r"\n    timeout-minutes: (\d+)\n", block).group(1))


def plan(mutants, n, limit, weights, default):
    """The text of --plan, the smallest shard count within TARGET of limit, and the worst case at n."""
    names = [m[0] for m in mutants]
    both = both_weights(mutants, weights, default)
    _, load_s = time_shards.split(names, n, both, default)
    worst = worst_minutes(load_s)
    # One mutant alone can pass the target (a mutant its test notices only by its 600 s timeout): no shard
    # count helps then, and the search stops at one mutant a shard.
    need = 1
    while need < len(names) and worst_minutes(time_shards.split(names, need, both, default)[1]) > TARGET * limit:
        need += 1
    unweighed = [x for x in names if x not in weights]
    out = ["%d signer mutants, %.0f minutes by the weights for both copies (%d not in %s, counted as %ss a copy)" % (
               len(names), sum(load_s) / 60, len(unweighed), os.path.basename(WEIGHTS), default),
           "%d shards, minutes of mutant time: %s" % (n, " ".join("%.1f" % (t / 60) for t in load_s)),
           "the fullest shard's worst case (x%.2f + %.1f): %.1f minutes, %.0f %% of the %d-minute "
           "limit (alarm at %.0f %%)" % (SLOW, SETUP * BOTH, worst, 100 * worst / limit, limit, 100 * ALARM),
           "the smallest shard count within %.0f %% of the limit: %d" % (100 * TARGET, need)]
    return "\n".join(out), need, worst


def main(argv):
    # One line at a time: CI stamps each line with its time when it arrives, and the weights are read from those
    # stamps (a block-buffered pipe gave two stamps for a whole run).
    sys.stdout.reconfigure(line_buffering=True)
    if argv[:1] == ["--check-manifests"]:
        if len(argv) < 3:
            sys.exit(__doc__)
        root = os.path.abspath(argv[1])
        mutants, _ = load(os.path.join(root, "signer", "tests", "mutants.txt"))
        n, _ = ci_shards(os.path.join(root, ".github", "workflows", "ci.yml"))
        return time_shards.check_manifests(argv[2:], "the signer mutant shards", "mutant",
                                           expect=[m[0] for m in mutants], shards=n)
    if argv[:1] == ["--plan"]:
        ci_n, limit = ci_shards()
        try:
            n = int(argv[1]) if len(argv) > 1 else ci_n
        except ValueError:
            sys.exit("--plan wants a shard count")
        if n < 1:
            sys.exit("--plan wants a shard count of at least 1")
        weights, default = time_shards.load_weights(WEIGHTS)
        mutants, _ = load(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                                       "signer", "tests", "mutants.txt"))
        text, need, _ = plan(mutants, n, limit, weights, default)
        print(text)
        print("CI runs %d (the matrix of %s in .github/workflows/ci.yml, the one place the count is written)" % (
            ci_n, CI_JOB))
        return 0
    jobs = "4"
    if "-j" in argv:
        k = argv.index("-j")
        jobs = argv[k + 1]
        del argv[k:k + 2]
    shard = None
    if "--shard" in argv:
        k = argv.index("--shard")
        try:
            i, n = (int(x) for x in argv[k + 1].split("/"))
        except (ValueError, IndexError):
            sys.exit("--shard wants I/N, as 0/3")
        if not (n > 0 and 0 <= i < n):
            sys.exit("--shard wants 0 <= I < N")
        shard = (i, n)
        del argv[k:k + 2]
    manifest = None
    if "--manifest" in argv:
        k = argv.index("--manifest")
        if k + 1 >= len(argv):
            sys.exit("--manifest wants a file")
        manifest = os.path.abspath(argv[k + 1])
        del argv[k:k + 2]
    if len(argv) < 2:
        sys.exit(__doc__)
    source, work = os.path.abspath(argv[0]), os.path.abspath(argv[1])
    only = set(argv[2:])
    src, build = os.path.join(work, "src"), os.path.join(work, "build")
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(src)
    files = subprocess.run(["git", "-C", source, "ls-files", "-z"], capture_output=True, check=True).stdout
    for rel in files.decode().split("\0"):
        if not rel or os.path.islink(os.path.join(source, rel)):
            continue
        dest = os.path.join(src, rel)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        shutil.copy2(os.path.join(source, rel), dest)
    # From SOURCE, not the copy (tracked files only), so an untracked new file of
    # signer/tests/mutants.d/ is read too.
    mutants, triaged = load(os.path.join(source, "signer", "tests", "mutants.txt"))
    # Guarded triage (tools/mutant_lists.py, GUARDED): an equivalence note is honoured only with a written reason
    # and a row of the guarded allow list naming the mutant's present text; any other prints REFUSED.
    triaged = mutant_lists.honoured("signer", source, triaged,
                                    {m[0]: mutant_lists.identity(m[1], m[2], m[3], m[4]) for m in mutants})
    if only:
        mutants = [m for m in mutants if m[0] in only]
    selection = [m[0] for m in mutants]
    shard_k, shard_n = shard or (0, 1)
    weights, default = time_shards.load_weights(WEIGHTS)
    mutants, load_s = pick(mutants, shard_k, shard_n, weights, default)
    mine = set(m[0] for m in mutants)
    if shard:
        unweighed = [x for x in selection if x not in weights]
        print("shards by measured time (%s), minutes of mutant time: %s" % (
            os.path.basename(WEIGHTS), " ".join("%d:%.1f" % (j, t / 60) for j, t in enumerate(load_s))))
        if unweighed:
            print("not in the weights file, counted as %ss each: %s" % (default, " ".join(unweighed)))
        print("shard %d of %d: %d mutants" % (shard_k, shard_n, len(mutants)))
    need_build = any(m[1].startswith(SIGNER_TREES) or m[1].startswith("core/channel/") for m in mutants)
    # The production library's test and the vectors build's: a mutant is
    # killed if either fails.
    vectors = os.path.join(src, "signer", "tests", "vectors.txt")
    signer_tests = [[os.path.join(build, "signer", t), vectors]
                    for t in ("test_signer", "test_signer_vectors", "test_signer_sweep", "test_signer_sweep_raw")]
    # The channel signer (chan_sign.c, channel.c): its keys, its bind with the
    # held-tree check, the commitments' signatures; the channel vectors.
    signer_tests += [[os.path.join(build, "signer", "test_signer_chan_sign")],
                     # rule 35 (CE-1) off with the channel's sources compiled in: RULE-SG:CLAIM_DELAY_TX alone
                     [os.path.join(build, "signer", "test_signer_chan_sign_off35")],
                     [os.path.join(build, "signer", "test_signer_hold")],
                     # solo-3: the solo tree's hold (GZ_SG_SOLO_HOLD), RS-6
                     [os.path.join(build, "signer", "test_signer_hold_solo")],
                     # the round operations and the creation checks (signer-process.md 5.10, 5.11; S1-A A1a)
                     [os.path.join(build, "signer", "test_signer_round")],
                     [os.path.join(build, "signer", "test_signer_channel"),
                      os.path.join(src, "tests", "channel", "vectors.txt")],
                     # a member's tower session keys and the backup root (signer-process.md 5.9, B0-6)
                     [os.path.join(build, "signer", "test_signer_tower_session")],
                     [os.path.join(build, "signer", "test_signer_tower")],
                     # spec/safety-rule.md 3b: the register compiled without AX-1, then AX-2 (ax_drop_signer_1, _2)
                     [os.path.join(build, "signer", "test_signer_ax_drop1")],
                     [os.path.join(build, "signer", "test_signer_ax_drop2")],
                     # fix round 1 of #382: without AX-17 (the host's HTLC second stages) and AX-9 (the distribution)
                     [os.path.join(build, "signer", "test_signer_ax_drop17")],
                     [os.path.join(build, "signer", "test_signer_round_ax_drop9")],
                     # the member's balance (signer-process.md P-5, S1-A A5): SP-14, the cap, the bind, the two engines;
                     # last, so that only a mutant no other test kills waits for it
                     [os.path.join(build, "signer", "test_signer_balance")],
                     # purpose 0x0612, which is off (signer-process.md 5.8): the shipped entry's refusal, and the
                     # operation behind it, which only this test's build and test_signer_hold_solo's compile
                     [os.path.join(build, "signer", "test_signer_msweep_off")],
                     [os.path.join(build, "signer", "test_signer_msweep")]]
    targets = ["--target", "test_signer", "--target", "test_signer_vectors", "--target", "test_signer_sweep",
               "--target", "test_signer_sweep_raw", "--target", "test_signer_chan_sign", "--target",
               "test_signer_chan_sign_off35", "--target",
               "test_signer_channel", "--target", "test_signer_balance", "--target", "test_signer_hold", "--target",
               "test_signer_hold_solo",
               "--target", "test_signer_round", "--target", "test_signer_tower_session", "--target", "test_signer_tower",
               "--target", "test_signer_ax_drop1", "--target", "test_signer_ax_drop2",
               "--target", "test_signer_ax_drop17", "--target", "test_signer_round_ax_drop9",
               "--target", "test_signer_msweep_off", "--target", "test_signer_msweep"]
    # solo-3: a mutant of core/channel (CN-1b, the member commitment's nSequence) also runs the channel's own
    # commitment and engine tests, besides the signer's, which compile against it
    channel_tests = [[os.path.join(build, "core", "channel", "test_channel"),
                      os.path.join(src, "tests", "channel", "vectors.txt")],
                     [os.path.join(build, "core", "channel", "test_channel_engine")],
                     # claim safety (job claim1): CE-1's HTLC-timeout and CE-4's claim ladder, with the vectors
                     [os.path.join(build, "core", "channel", "test_channel_htlc"),
                      os.path.join(src, "tests", "channel", "vectors.txt")],
                     [os.path.join(build, "core", "channel", "test_channel_rungs"),
                      os.path.join(src, "tests", "channel", "vectors.txt")],
                     # critic round of #354 (LT-01 (e)): the release check's count of the payment released
                     [os.path.join(build, "core", "channel", "test_channel_limits")]]
    channel_targets = ["--target", "test_channel", "--target", "test_channel_engine", "--target", "test_channel_htlc",
                       "--target", "test_channel_rungs", "--target", "test_channel_limits"]
    # The constant-time test too, under memcheck, where valgrind and its
    # headers are (review B of #71, M3): a secret-dependent branch changes no
    # result, so only this test can kill such a mutant.
    if shutil.which("valgrind") and os.path.exists("/usr/include/valgrind/memcheck.h"):
        targets += ["--target", "test_signer_ctime"]
        signer_tests.append(["valgrind", "--quiet", "--error-exitcode=9", "--track-origins=yes",
                             os.path.join(build, "signer", "test_signer_ctime")])
    else:
        print("note: no valgrind here; the constant-time test is not run (ctime-* mutants will survive)")
    # The test builds' own copy of the signer (signer/CMakeLists.txt, gazpacho_signer_solo; SOLO-SWITCHES.md 7 step
    # 7): every signer test has a twin built against it, <target>_solocopy, and every mutant of the signer's sources
    # is in both copies at once, since they are one source. A mutant is killed only when the release copy's tests
    # kill it and the test copy's tests kill it, each alone. test_signer_tower has no twin: gazpacho_signer_tower is
    # one library, with no lock in it.
    def twin(cmd):
        at = [i for i, x in enumerate(cmd) if x.startswith(os.path.join(build, "signer", "test_signer"))][0]
        return cmd[:at] + [cmd[at] + "_solocopy"] + cmd[at + 1:]
    solo_tests = [twin(t) for t in signer_tests if os.path.basename(t[0]) != "test_signer_tower"]
    targets += [x for t in targets if t != "--target" and t != "test_signer_tower" for x in ("--target", t + "_solocopy")]
    if need_build:
        # GZ_MUTATION_BUILD: a variable a fault leaves unused must not stop the build.
        subprocess.run(["cmake", "-S", src, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DGZW_BREAK_CHECKS=OFF",
                        "-DGZ_VALGRIND_TESTS=OFF", "-DGZ_MUTATION_BUILD=ON"], check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["cmake", "--build", build] + targets + channel_targets + ["-j", jobs], check=True,
                       stdout=subprocess.DEVNULL)
        for t in signer_tests + solo_tests + channel_tests:
            r = subprocess.run(t, capture_output=True, text=True)
            if r.returncode != 0:
                sys.exit("%s fails before any mutant:\n%s" % (t[0], r.stdout))
    for tool, test in TOOL_TESTS.items():
        if any(m[1] == tool for m in mutants):
            r = subprocess.run([sys.executable, "-I", os.path.join(src, test)], capture_output=True, text=True)
            if r.returncode != 0:
                sys.exit("%s fails before any mutant:\n%s" % (test, r.stdout))
    # The line before the first mutant's: tools/node-mutant-weights.py times each mutant from the line before it.
    print("unmutated tree built and its tests pass")

    killed, survived, bad, kept = [], [], [], []
    start = time.time()
    for name, rel, old, new, n in mutants:
        path = os.path.join(src, rel)
        with open(path, encoding="utf-8") as f:
            original = f.read()
        changed = apply(original, old, new, n)
        if changed is None:
            bad.append((name, "does not apply"))
            print("BAD      %s (does not apply)" % name)
            continue
        with open(path, "w", encoding="utf-8") as f:
            f.write(changed)
        try:
            if rel.startswith(SIGNER_TREES) or rel.startswith("core/channel/"):
                chan = rel.startswith("core/channel/")
                b = subprocess.run(["cmake", "--build", build] + targets + (channel_targets if chan else []) +
                                   ["-j", jobs], capture_output=True, text=True)
                if b.returncode != 0:
                    bad.append((name, "does not compile"))
                    print("BAD      %s (does not compile)" % name)
                    print(b.stdout[-2000:])
                    continue
                # the channel's own tests link neither copy: run once, first, they kill for both
                suites = ([[channel_tests, channel_tests]] if chan else []) + [[signer_tests, solo_tests]]
                # a change in what the test builds' copy alone compiles leaves the release signer's code as it
                # was: no test of the release copy can see it, and the copy's tests alone must kill it
                if release_view(src, changed) == release_view(src, original):
                    suites = [[solo_tests]]
            elif rel in TOOL_TESTS:
                suites = [[[[sys.executable, "-I", os.path.join(src, TOOL_TESTS[rel])]]]]
            else:
                bad.append((name, "no test for " + rel))
                print("BAD      %s (no test for %s)" % (name, rel))
                continue
            # Killed: by one group of tests, in each of its copies alone. A copy's tests stop at the first that kills.
            dead, ran = False, {}
            for copies in suites:
                alive = False
                for cmds in copies:
                    here = False
                    for cmd in cmds:
                        key = tuple(cmd)
                        if key not in ran:
                            try:
                                ran[key] = subprocess.run(cmd, capture_output=True, text=True, timeout=600).returncode != 0
                            except subprocess.TimeoutExpired:
                                ran[key] = True
                        here = ran[key]
                        if here:
                            break
                    if not here:
                        alive = True                           # this copy's tests all pass: not killed by this group
                        break
                if not alive:
                    dead = True
                    break
            if dead:
                killed.append(name)
                print("killed   %s" % name)
            elif name in triaged:
                kept.append(name)
                print("triaged  %s (%s)" % (name, triaged[name]))
            else:
                survived.append(name)
                print("SURVIVED %s" % name)
        finally:
            with open(path, "w", encoding="utf-8") as f:
                f.write(original)
    if manifest:
        ran = [b[0] for b in bad] + killed + survived + kept
        time_shards.write_manifest(manifest, shard_k, shard_n, selection, mine, ran)
    # A killed mutant still triaged equivalent: its note no longer describes the code (tools/mutant_lists.py).
    _, stale = mutant_lists.triage_report([], killed, [], triaged, False, "signer")
    print("%d mutants: %d killed, %d survived untriaged, %d triaged, %d bad, %d stale triage, %.0f s" %
          (len(mutants), len(killed), len(survived), len(kept), len(bad), len(stale), time.time() - start))
    return 1 if survived or bad or stale else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
