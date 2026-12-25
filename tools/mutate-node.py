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
mutant that no test notices is a survivor; one that does not compile is
reported apart. The source tree is never written. A survivor the list names
in a line "# equivalent NAME: why" (the fault changes nothing a caller can
see) or "# untested NAME: why" (a real fault these tests do not reach, with
where it is covered or why not) has been triaged; the run exits 1 if any
survivor is not triaged, or any mutant does not apply or compile.
The targets rebuilt are build_needs(FILE, reg): the programs of TESTS, read
from the scratch build's CMake registration (tools/mutant_build.py), never a
hand-kept list. A mutant that does not compile or link is NOT-COMPILED /
NOT-LINKED: never a kill, and it fails the run unless the list marks it
"# expected not to compile NAME: why" (tools/mutant_lists.py).

usage: tools/mutate-node.py SOURCE-DIR WORK-DIR [-j N] [--shard I/N] [--manifest FILE] [NAME...]
       tools/mutate-node.py --check-manifests SOURCE-DIR FILE...

--shard I/N (I from 0) runs only the Ith of N shards of the selected mutants,
split by measured time (tools/time_shards.py): tools/node-mutant-weights.json
gives each mutant's seconds in CI (a mutant it does not list counts as its
default_s), and the mutants are dealt longest first, each to the shard with
the least time so far. Within a shard they run in list order (neighbours in
the list mostly change the same file, which rebuilds less). Every shard
computes the same split and checks, before running, that the N shards hold
each selected mutant exactly once. --manifest FILE writes the selection, the
shard, its mutants and the mutants it ran (each with a result line) to FILE.
--check-manifests passes only if one run's N manifests have one selection,
which is every mutant of SOURCE-DIR's list, are shards 0 to N-1 once each, and
between them ran each mutant exactly once: CI's required job "node mutants"
runs it. tools/node-mutant-weights.py refreshes the weights from a CI run.
"""
import os
import shutil
import subprocess
import sys
import time
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402
import time_shards  # noqa: E402

WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "node-mutant-weights.json")

# A name with a folder is built there (the channel engine's zero-balance gate test, C513: the gate's mutants; the
# payee's, CN-18's kept release in the payment engine).
TESTS = ["node", "node_route", "node_conns", "node_timers", "node_handoff", "node_sizing", "node_hostile", "node_release", "node_exit", "node_exit_host", "action",
         "node_lobby", "node_close", "core/channel/channel_interim",
         "core/payment/payment_payee",
         "core/payment/payment_slots",   # job invslots: the invoice slots (pay_payee.c inv_slot, payment.md PM-3a)
         "core/channel/channel_engine",   # SL2-B9 B9-5: the opening's order and S5 (chan_engine.c)
         "core/channel/channel_reconnect",   # rev285b: the channel_reestablish nonce kept for a resent commitment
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
         "core/payment/payment_deadline"]   # claim safety I-2, fix round 1: no payer-chosen expiry forces the host


def test_exe(build, t):
    return os.path.join(build, os.path.dirname(t), "test_" + os.path.basename(t))


def uses(path, reg):
    """What a mutant of PATH runs: every program of TESTS, in order."""
    return [("argv", [test_exe(reg.build, t)]) for t in TESTS]


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs rebuilt: those whose files
    its tests run (REG: the build's registration)."""
    out = []
    for _, argv in uses(path, reg):
        for t in reg.targets_of_argv(argv, "mutate-node"):
            if t not in out:
                out.append(t)
    return out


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
        mutants, _ = load(os.path.join(os.path.abspath(args[1]), "tests/node/mutants.txt"))
        return time_shards.check_manifests(args[2:], "the node mutant shards", "mutant",
                                           expect=[m[0] for m in mutants])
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
    # Imported here, not at the top: CI's manifest check (--check-manifests) checks out this file
    # without tools/mutant_build.py.
    import mutant_build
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
        mutant_build.request(build)
        code, out = run(["cmake", "-S", src, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DGZ_VALGRIND_TESTS=OFF",
                         "-DGZ_MUTATION_BUILD=ON"])
        if code:
            sys.exit("configure failed:\n" + out[-3000:])
    reg = mutant_build.Registry(build)
    targets = mutant_build.union(sys.modules[__name__], [m[1] for m in mutants] or ["core/node"], reg)
    expected = mutant_lists.expected_no_build(os.path.join(source, "tests/node/mutants.txt"))
    make = ["cmake", "--build", build, "-j", jobs, "--target"] + targets
    code, out = run(make, timeout=3600)
    if code:
        sys.exit("the unmutated tree does not build:\n" + out[-3000:])
    gone = mutant_build.missing(reg, targets)
    if gone:
        sys.exit("NOT BUILT: %s (the targets build_needs names)" % ", ".join(gone[:5]))
    for _, argv in uses(None, reg):
        code, out = run(argv)
        if code:
            sys.exit("the unmutated tree fails test %s:\n%s" % (argv[0], out[-2000:]))
    # The line before the first mutant's: tools/node-mutant-weights.py times each mutant from the line before it.
    print("unmutated tree built and its tests pass", flush=True)
    killed, survivors, broken, nobuild = [], [], [], []
    start = time.time()
    for name, rel, old, new, nth in mutants:
        path = os.path.join(src, rel)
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
            if code:   # tests nothing: never a kill
                nobuild.append((name, mutant_lists.not_built(name, out, expected)))
                continue
            by = None
            for t, (_, argv) in zip(TESTS, uses(rel, reg)):
                code, out = run(argv, timeout=300)
                if code:
                    by = t
                    break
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
        ran = [b[0] for b in broken] + [b[0] for b in nobuild] + [x[0] for x in killed] + survivors
        time_shards.write_manifest(manifest, k, n, selection, mine, ran)
    untriaged = [s for s in survivors if s not in triaged]
    print("mutants %d: killed %d, survived %d (triaged %d), not applied or not compiled %d, %.0f s"
          % (len(mutants), len(killed), len(survivors), len(survivors) - len(untriaged), len(broken) + len(nobuild),
             time.time() - start))
    print(mutant_lists.not_built_counts([v for _, v in nobuild]))
    if orphans and not only:
        print("%d orphaned triage lines" % len(orphans))
    failed = [n for n, v in nobuild if v != "expected"]
    return 1 if untriaged or broken or failed or (orphans and not only) else 0


if __name__ == "__main__":
    sys.exit(main())
