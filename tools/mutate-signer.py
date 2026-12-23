#!/usr/bin/env python3
"""Mutation run for signer/ and the two S1 checks (docs/notes/signer.md 8).

Each line of signer/tests/mutants.txt is a deliberate small fault, one per
check:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
In OLD and NEW, \\n is a newline, \\t a tab and \\\\ a backslash.

The repository's tracked files are copied to WORK/src once. A mutant of a
file under signer/ rebuilds test_signer, test_signer_vectors, test_signer_sweep and test_signer_sweep_raw (host_sweep),
test_signer_chan_sign, test_signer_chan_sign_off35 and test_signer_channel (the channel signer), test_signer_hold and test_signer_round (the
tree hold, the round operations and the creation checks), test_signer_hold_solo (the solo tree's hold; solo-3),
test_signer_tower and test_signer_tower_session (the tower keys)
incrementally in WORK/build (configured once, Release, GZ_MUTATION_BUILD) and runs them; a mutant of a file under tools/ runs
that tool's own test (tests/tools/test_check_*.py) on the copy. A mutant of
core/channel/ (solo-3: CN-1b) runs the signer's tests and test_channel and
test_channel_engine. The file is
restored after each. A mutant that no test notices is a survivor; one that
does not compile is reported apart. A survivor the list names in a line
"# equivalent NAME: why" has been triaged; the run exits 1 if any survivor is
not triaged, or any mutant does not apply or compile.
The targets rebuilt are build_needs(FILE, reg): those whose files the
commands of commands() run or take, read from the scratch build's CMake
registration (tools/mutant_build.py), never a hand-kept --target list. A
mutant that does not compile or link is NOT-COMPILED / NOT-LINKED: never a
kill, and it fails the run unless the list marks it "# expected not to
compile NAME: why" (tools/mutant_lists.py).

usage: tools/mutate-signer.py SOURCE-DIR WORK-DIR [-j N] [--shard I/N] [--manifest FILE] [NAME...]
       tools/mutate-signer.py --check-manifests SOURCE-DIR FILE...

--shard I/N (I from 0) runs only the Ith of N shards of the selected mutants,
split by measured time exactly as tools/mutate-node.py does
(tools/time_shards.py): tools/signer-mutant-weights.json gives each mutant's
seconds in CI (a mutant it does not list counts as its default_s), and the
mutants are dealt longest first, each to the shard with the least time so
far; within a shard they run in list order. Every shard computes the same
split and checks, before running, that the N shards hold each selected mutant
exactly once. --manifest FILE writes the selection, the shard, its mutants
and the mutants it ran (each with a result line) to FILE. --check-manifests
passes only if one run's N manifests have one selection, which is every
mutant of SOURCE-DIR's list, are shards 0 to N-1 once each, and between them
ran each mutant exactly once: CI's required job "signer mutants" runs it.
Output is line-buffered, so CI's time stamps time each mutant:
tools/node-mutant-weights.py --signer refreshes the weights from a CI run.
"""
import os
import shutil
import subprocess
import sys
import time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402
import time_shards  # noqa: E402

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "signer-mutant-weights.json")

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


def pick(mutants, k, n, weights, default):
    """Shard K of N by measured time, in list order, and each shard's seconds. split() raises unless the N
    shards hold each mutant exactly once."""
    shards, load_s = time_shards.split([m[0] for m in mutants], n, weights, default)
    mine = set(shards[k])
    return [m for m in mutants if m[0] in mine], load_s


def ctime_here():
    """Whether the constant-time test runs here: under memcheck, where
    valgrind and its headers are (review B of #71, M3): a secret-dependent
    branch changes no result, so only this test can kill such a mutant."""
    return bool(shutil.which("valgrind")) and os.path.exists("/usr/include/valgrind/memcheck.h")


def signer_commands(src, build):
    """The commands every mutant of signer/ runs, in order."""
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
                     [os.path.join(build, "signer", "test_signer_tower")]]
    if ctime_here():
        signer_tests.append(["valgrind", "--quiet", "--error-exitcode=9", "--track-origins=yes",
                             os.path.join(build, "signer", "test_signer_ctime")])
    return signer_tests


def channel_commands(src, build):
    """The commands a mutant of core/channel/ runs besides the signer's (solo-3: CN-1b, the member
    commitment's nSequence): the channel's own commitment and engine tests, which compile against it."""
    return [[os.path.join(build, "core", "channel", "test_channel"),
             os.path.join(src, "tests", "channel", "vectors.txt")],
            [os.path.join(build, "core", "channel", "test_channel_engine")],
            # claim safety (job claim1): CE-1's HTLC-timeout and CE-4's claim ladder, with the vectors
            [os.path.join(build, "core", "channel", "test_channel_htlc"),
             os.path.join(src, "tests", "channel", "vectors.txt")],
            [os.path.join(build, "core", "channel", "test_channel_rungs"),
             os.path.join(src, "tests", "channel", "vectors.txt")],
            # critic round of #354 (LT-01 (e)): the release check's count of the payment released
            [os.path.join(build, "core", "channel", "test_channel_limits")]]


def commands(rel, src, build):
    """The commands a mutant of REL runs (none: no test for it)."""
    if rel.startswith("signer/"):
        return signer_commands(src, build)
    if rel.startswith("core/channel/"):
        return signer_commands(src, build) + channel_commands(src, build)
    if rel in TOOL_TESTS:
        return [[sys.executable, "-I", os.path.join(src, TOOL_TESTS[rel])]]
    return []


def uses(path, reg):
    """What a mutant of PATH runs: commands()."""
    return [("argv", cmd) for cmd in commands(path, reg.source, reg.build)]


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs rebuilt: those whose files
    its commands run or take (REG: the build's registration; a tool's own
    test needs none)."""
    out = []
    for _, argv in uses(path, reg):
        for t in reg.targets_of_argv(argv, "mutate-signer"):
            if t not in out:
                out.append(t)
    return out


def main(argv):
    # One line at a time: CI stamps each line with its time when it arrives, and the weights are read from those
    # stamps (a block-buffered pipe gave two stamps for a whole run).
    sys.stdout.reconfigure(line_buffering=True)
    if argv[:1] == ["--check-manifests"]:
        if len(argv) < 3:
            sys.exit(__doc__)
        mutants, _ = load(os.path.join(os.path.abspath(argv[1]), "signer", "tests", "mutants.txt"))
        return time_shards.check_manifests(argv[2:], "the signer mutant shards", "mutant",
                                           expect=[m[0] for m in mutants])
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
    # Imported here, not at the top: CI's manifest check (--check-manifests) checks out this file
    # without tools/mutant_build.py.
    import mutant_build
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
    need_build = any(m[1].startswith("signer/") or m[1].startswith("core/channel/") for m in mutants)
    if not ctime_here():
        print("note: no valgrind here; the constant-time test is not run (ctime-* mutants will survive)")
    expected = mutant_lists.expected_no_build(os.path.join(source, "signer", "tests", "mutants.txt"))
    reg = None
    if need_build:
        # GZ_MUTATION_BUILD: a variable a fault leaves unused must not stop the build.
        mutant_build.request(build)
        subprocess.run(["cmake", "-S", src, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DGZW_BREAK_CHECKS=OFF",
                        "-DGZ_VALGRIND_TESTS=OFF", "-DGZ_MUTATION_BUILD=ON"], check=True, stdout=subprocess.DEVNULL)
        reg = mutant_build.Registry(build)
        # The unmutated tree builds and passes the signer's and the channel's tests, as a core/channel/ mutant runs them.
        base = build_needs("core/channel/", reg)
        subprocess.run(["cmake", "--build", build, "--target"] + base + ["-j", jobs], check=True,
                       stdout=subprocess.DEVNULL)
        gone = mutant_build.missing(reg, base)
        if gone:
            sys.exit("NOT BUILT: %s (the targets build_needs names)" % ", ".join(gone[:5]))
        for t in commands("core/channel/", src, build):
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

    killed, survived, bad, kept, nobuild = [], [], [], [], []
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
            cmds = commands(rel, src, build)
            if rel.startswith("signer/") or rel.startswith("core/channel/"):
                b = subprocess.run(["cmake", "--build", build, "--target"] + build_needs(rel, reg) + ["-j", jobs],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                if b.returncode != 0:   # tests nothing: never a kill
                    nobuild.append((name, mutant_lists.not_built(name, b.stdout, expected)))
                    continue
            elif not cmds:
                bad.append((name, "no test for " + rel))
                print("BAD      %s (no test for %s)" % (name, rel))
                continue
            dead = False
            for cmd in cmds:
                try:
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
                    dead = dead or r.returncode != 0
                except subprocess.TimeoutExpired:
                    dead = True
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
        ran = [b[0] for b in bad] + [b[0] for b in nobuild] + killed + survived + kept
        time_shards.write_manifest(manifest, shard_k, shard_n, selection, mine, ran)
    print("%d mutants: %d killed, %d survived untriaged, %d triaged, %d bad, %.0f s" %
          (len(mutants), len(killed), len(survived), len(kept), len(bad), time.time() - start))
    print(mutant_lists.not_built_counts([v for _, v in nobuild]))
    failed = [n for n, v in nobuild if v != "expected"]
    return 1 if survived or bad or failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
