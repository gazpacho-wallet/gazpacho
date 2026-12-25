#!/usr/bin/env python3
"""Mutation run for ports/net (engineering checklist item 8).

Each line of tests/net/mutants.txt is a deliberate small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
Each mutant is applied to a scratch copy (never to the source tree), the
programs of the transport's registered tests (RUNS) are compiled there, and
every test is run. A mutant no test notices is a survivor. A survivor the
list triages as harmless ("# harmless NAME: why", tools/mutant_lists.py)
prints TRIAGED and does not fail the run; any other survivor does.

Each program is compiled from the sources CMake compiles into it (its own
and those of its libraries in this tree), with its include folders and
definitions, and linked with the rest of its link line as CMake writes it
(libsecp256k1.a, OpenSSL) and its own link flags (the --wrap of the wipes
and fault tests): all read from the configured build's code model
(tools/mutant_build.py), never from a list kept here. So the GZ_TEST_KINDS
copy of the library (gazpacho_net_testkinds, for net_test_kind) is built
too, and code under #ifdef GZ_TEST_KINDS is mutated and tested (review of
PR 23, round 2, R8).

usage: tools/mutate-net.py [--first] SOURCE-DIR BUILD-DIR [NAME...]
BUILD-DIR is a configured CMake build in which the targets build_needs
names (the libraries the programs link that are not compiled here:
libsecp256k1) are built; "NOT BUILT: ..." otherwise.
--first stops at the first test that notices a mutant (much faster; the
report then names only that test).
The unmutated code must pass first ("BASELINE FAILS" otherwise). A mutant
that does not compile or link tests nothing: it is NOT-COMPILED /
NOT-LINKED, never a kill, and fails the run unless the list marks it
"# expected not to compile NAME: why".
"""
import os
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_build  # noqa: E402
import mutant_lists  # noqa: E402

LIST = "tests/net/mutants.txt"
# The registered tests run, fast ones first, each with the arguments given
# here (shorter than CTest's where it is a fuzz or frame count); None: the
# test is a script, run below (net_gz_net with gz-net and net_peer, and
# net_keepalive with gz-net).
RUNS = [("net_noise", []), ("net_frame", ["3000"]), ("net_envelope", []), ("net_lnmsg", []), ("net_wipes", []),
        ("net_conn", []), ("net_conn_faults", []), ("net_test_kind", []), ("net_peers", []),
        ("net_fuzz_envelope", ["5000"]), ("net_fuzz_noise", ["30000"]), ("net_fuzz_tlv", ["100000"]),
        ("net_gz_net", None), ("net_keepalive", None)]
KEEPALIVE_ARGS = ["3", "100", "1000"]  # seconds, ping_ms, pong_ms: short, as in CI
COPY = ("ports", "tests", "tools", "core/gazpacho/include")   # what the scratch copy holds


def unescape(text):
    """In mutants.txt, \\n is a newline and \\\\ a backslash."""
    out, i = [], 0
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            out.append("\n" if text[i + 1] == "n" else text[i + 1])
            i += 2
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def programs(test, reg):
    """The targets whose programs the registered TEST runs: its own program,
    or for a script test every program of its command."""
    return [t for t in reg.targets_of_argv(reg.test(test)["argv"], "test " + test)
            if reg.targets[t].get("type") == "EXECUTABLE"]


def hand_libs(prog, reg):
    """The libraries of this tree PROG links (transitively) whose sources are
    compiled here."""
    return [t for t in reg.closure(prog)[1:] if reg.sources(t, deps=False)]


def link_rest(prog, reg):
    """PROG's link line as CMake writes it without the archives compiled
    here: the libraries linked prebuilt (libsecp256k1.a) and OpenSSL."""
    drop = {reg.path(t) for t in hand_libs(prog, reg) if reg.targets[t].get("artifacts")}
    return [x for x in reg.link_inputs(prog) if x not in drop]


def link_flags(prog, reg):
    """PROG's own link flags as CMake writes them (-Wl,--wrap=...)."""
    out = []
    for f in reg.targets[prog].get("link", {}).get("commandFragments", []):
        if f.get("role") == "flags" and f["fragment"].startswith("-Wl,"):
            out += f["fragment"].split()
    return out


def build_needs(path, reg):
    """The CMake targets a mutant of PATH needs built: those whose files the
    programs link prebuilt (link_rest; libsecp256k1)."""
    return reg.targets_of_paths([p for _, p in uses(path, reg)], "mutate-net")


def uses(path, reg):
    """[("file", path)]: the files of the build the programs link prebuilt."""
    out = []
    for test, _ in RUNS:
        for prog in programs(test, reg):
            for x in link_rest(prog, reg):
                if not x.startswith("-") and reg.in_build(x) and ("file", x) not in out:
                    out.append(("file", x))
    return out


def compiles(path, reg):
    """[(test, the repository sources compiled into one of its programs here,
    the libraries linked prebuilt)] for a mutant of PATH, one per program."""
    out = []
    for test, _ in RUNS:
        for prog in programs(test, reg):
            out.append((test, reg.sources(prog), []))
    return out


def plan_of(reg):
    """{program target: its build plan} for every program RUNS needs."""
    src = reg.source

    def mapped(p):
        return os.path.relpath(p, src) if p.startswith(src + os.sep) else None
    plan = {}
    for test, _ in RUNS:
        for prog in programs(test, reg):
            if prog in plan:
                continue
            own = reg.sources(prog, deps=False)
            libs = [s for s in reg.sources(prog) if s not in own]
            plan[prog] = {"own": own, "lib": libs, "defs": ["-D" + d for d in reg.defines(prog)],
                          "inc": [(mapped(i), i) for i in reg.includes(prog)],
                          "link": link_rest(prog, reg), "flags": link_flags(prog, reg)}
            bad = [s for s in own + libs if not s.startswith(tuple(c + "/" for c in COPY))]
            if bad:
                sys.exit("NOT BUILT: %s compiles %s, outside the scratch copy (%s)" % (prog, ", ".join(bad), ", ".join(COPY)))
    return plan


def apply(path, old, new, nth):
    with open(path) as f:
        text = f.read()
    count = text.count(old)
    if nth is None:
        if count != 1:
            return "occurs %d times" % count
        text = text.replace(old, new)
    else:
        if count < nth:
            return "occurs %d times, wanted occurrence %d" % (count, nth)
        at = -1
        for _ in range(nth):
            at = text.index(old, at + 1)
        text = text[:at] + new + text[at + len(old):]
    with open(path, "w") as f:
        f.write(text)
    return None


def run_all(work, reg, plan, first=False):
    """Builds every program of PLAN in the copy WORK and runs RUNS. Returns
    the tests that noticed (a list; empty: none did), or ("not compiled" |
    "not linked", the compiler's output) when a program did not build."""
    objsets, exes = {}, {}
    for prog, p in plan.items():
        inc = []
        for rel, full in p["inc"]:
            inc += ["-I", os.path.join(work, rel) if rel is not None else full]
        cc = ["gcc", "-std=c11", "-O1", "-w"] + inc + p["defs"]
        key = (tuple(p["lib"]), tuple(p["defs"]), tuple(inc))
        if key not in objsets:   # the library once per flavour (release, the GZ_TEST_KINDS copy)
            objs = []
            for src in p["lib"]:
                obj = os.path.join(work, "%d-%s.o" % (len(objsets), os.path.basename(src)))
                r = subprocess.run(cc + ["-c", os.path.join(work, src), "-o", obj], capture_output=True, text=True)
                if r.returncode != 0:
                    return ("not compiled", r.stderr)
                objs.append(obj)
            objsets[key] = objs
        exe = os.path.join(work, prog + ".bin")
        r = subprocess.run(cc + [os.path.join(work, s) for s in p["own"]] + objsets[key] + p["link"] + p["flags"] +
                           ["-o", exe], capture_output=True, text=True)
        if r.returncode != 0:
            return (mutant_lists.build_failure(r.stderr), r.stderr)
        exes[prog] = exe
    caught = []
    for name, args in RUNS:
        progs = [exes[t] for t in programs(name, reg)]
        if name == "net_gz_net":
            cmd = ["sh", os.path.join(work, "tests/net/test_gz_net.sh")] + progs
        elif name == "net_keepalive":
            cmd = ["sh", os.path.join(work, "tests/net/test_keepalive.sh")] + progs + KEEPALIVE_ARGS
        else:
            cmd = progs + args
        label = name[len("net_"):]
        try:
            rc = subprocess.call(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120, cwd=work)
        except subprocess.TimeoutExpired:
            rc = "timeout"
        if rc != 0:
            caught.append(label if rc != "timeout" else label + "(timeout)")
            if first:
                return caught
    return caught


def load(src):
    """The mutants of tests/net/mutants.txt and of its folder tests/net/mutants.d/."""
    mutants = []
    for _, line in mutant_lists.lines(os.path.join(src, LIST), encoding=None):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        nth = int(parts[4]) if len(parts) > 4 else None
        mutants.append((parts[0], parts[1], unescape(parts[2]), unescape(parts[3]), nth))
    return mutants


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    argv = sys.argv[1:]
    first = "--first" in argv
    argv = [a for a in argv if a != "--first"]
    if len(argv) < 2:
        print(__doc__)
        return 2
    src, build = os.path.abspath(argv[0]), os.path.abspath(argv[1])
    only = set(argv[2:])
    reg = mutant_build.Registry(build)
    plan = plan_of(reg)
    gone = mutant_build.missing(reg, build_needs(None, reg))
    if gone:
        print("NOT BUILT: %s (build the targets build_needs names)" % ", ".join(gone), flush=True)
        return 1
    mutants = load(src)
    triaged = mutant_lists.harmless(os.path.join(src, LIST))
    expected = mutant_lists.expected_no_build(os.path.join(src, LIST))
    survivors, killed, broken, dead, nobuild = [], 0, [], [], []
    for i, (name, path, old, new, nth) in enumerate([("baseline", None, None, None, None)] + mutants):
        if only and name not in only and name != "baseline":
            continue
        work = tempfile.mkdtemp(prefix="gz-mut-")
        try:
            for d in COPY:
                shutil.copytree(os.path.join(src, d), os.path.join(work, d))
            if path:
                err = apply(os.path.join(work, path), old, new, nth)
                if err:
                    print("NOT APPLIED %-28s %s" % (name, err), flush=True)
                    broken.append(name)
                    continue
            caught = run_all(work, reg, plan, first and name != "baseline")
        finally:
            shutil.rmtree(work, ignore_errors=True)
        if name == "baseline":
            if isinstance(caught, tuple):
                print("BASELINE FAILS: %s: %s" % (caught[0], mutant_lists.first_error(caught[1])))
                return 1
            if caught:
                print("BASELINE FAILS: %s" % ", ".join(caught))
                return 1
            print("baseline passes", flush=True)
            continue
        if isinstance(caught, tuple):   # did not compile or link: never a kill
            nobuild.append(mutant_lists.not_built(name, caught[1], expected, kind=caught[0]))
        elif caught:
            print("KILLED      %-28s by %s" % (name, ", ".join(caught)), flush=True)
            killed += 1
            dead.append(name)
        elif name in triaged:
            print("TRIAGED     %-28s harmless: %s" % (name, triaged[name]), flush=True)
            survivors.append(name)
        else:
            print("SURVIVED    %-28s %s: %r -> %r" % (name, path, old, new), flush=True)
            survivors.append(name)
    untriaged, orphans = mutant_lists.triage_report([m[0] for m in mutants], dead, survivors, triaged, not only)
    print("RESULT: %d mutants, %d killed, %d survived (%s; untriaged: %s), %d not applied, %d not built"
          % (killed + len(survivors) + len(broken) + len(nobuild), killed, len(survivors),
             ", ".join(survivors) or "none", ", ".join(untriaged) or "none", len(broken), len(nobuild)))
    print(mutant_lists.not_built_counts(nobuild))
    return 1 if untriaged or broken or orphans or [v for v in nobuild if v != "expected"] else 0


if __name__ == "__main__":
    sys.exit(main())
