#!/usr/bin/env python3
"""Mutation run for ports/net (engineering checklist item 8).

Each line of tests/net/mutants.txt is a deliberate small fault:
    NAME <tab> FILE <tab> OLD <tab> NEW [<tab> N]
OLD must occur exactly once in FILE, or N says which occurrence (1-based).
Each mutant is applied to a scratch copy (never to the source tree), the
transport and its tests are built there, and every test is run. A mutant no
test notices is a survivor. A survivor the list triages as harmless
("# harmless NAME: why", tools/mutant_lists.py) prints TRIAGED and does not
fail the run; any other survivor does.

usage: tools/mutate-net.py [--first] SOURCE-DIR BUILD-DIR [NAME...]
BUILD-DIR is a configured CMake build, used only to find libsecp256k1.
--first stops at the first test that notices a mutant (much faster; the
report then names only that test).
The library is built twice, the second time with -DGZ_TEST_KINDS for the
tests in WITH_TEST_KINDS, so code under #ifdef GZ_TEST_KINDS is mutated
and tested too (review of PR 23, round 2, R8).
"""
import os
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

TESTS = [  # name, sources, arguments, extra link flags; fast ones first
    ("noise", ["tests/net/test_noise.c"], [], []),
    ("frame", ["tests/net/test_frame.c"], ["3000"], []),
    ("envelope", ["tests/net/test_envelope.c"], [], []),
    ("lnmsg", ["tests/net/test_lnmsg.c"], [], []),
    ("wipes", ["tests/net/test_wipes.c"], [], ["-Wl,--wrap=gz_net_wipe,--wrap=HMAC"]),
    ("conn", ["tests/net/test_conn.c"], [], []),
    ("conn_faults", ["tests/net/test_conn_faults.c"], [], ["-Wl,--wrap=gz_noise_remote_static,--wrap=recv,--wrap=send"]),
    ("test_kind", ["tests/net/test_testkind.c"], [], []),  # with GZ_TEST_KINDS
    ("peers", ["tests/net/test_peers.c"], [], []),
    ("fuzz_envelope", ["tests/net/fuzz_envelope.c", "tests/net/fuzz_main.c"], ["5000"], []),
    ("fuzz_noise", ["tests/net/fuzz_noise.c", "tests/net/fuzz_main.c"], ["30000"], []),
    ("fuzz_tlv", ["tests/net/fuzz_tlv.c", "tests/net/fuzz_main.c"], ["100000"], []),
    ("net_peer", ["tests/net/net_peer.c"], None, []),  # built only, for gz_net
    ("gz_net", ["tools/gz-net/gz-net.c"], None, []),   # run through tests/net/test_gz_net.sh and test_keepalive.sh
]
LIB = ["ports/net/noise.c", "ports/net/frame.c", "ports/net/conn.c", "ports/net/wipe.c",
       "ports/net/envelope.c", "ports/net/lnmsg.c", "ports/net/peers.c"]
WITH_TEST_KINDS = {"test_kind"}  # built against the GZ_TEST_KINDS copy of the library
KEEPALIVE_ARGS = ["3", "100", "1000"]  # seconds, ping_ms, pong_ms: short, as in CI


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


def secp_paths(build):
    src = os.path.join(build, "_deps", "secp256k1-zkp-src")
    with open(os.path.join(build, "CMakeCache.txt")) as f:
        for line in f:
            if line.upper().startswith("FETCHCONTENT_SOURCE_DIR_SECP256K1-ZKP") and "=" in line:
                value = line.split("=", 1)[1].strip()
                if value:
                    src = value
    return os.path.join(src, "include"), os.path.join(build, "_deps", "secp256k1-zkp-build", "src", "libsecp256k1.a")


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


def run_all(work, inc, lib, first=False):
    cc = ["gcc", "-std=c11", "-O1", "-w", "-I", work + "/ports/net", "-I", inc]  # no core header (contract v2, 12)
    objsets = {}
    for tag, defs in (("", []), ("-tk", ["-DGZ_TEST_KINDS"])):  # release, and the test-kind copy
        objs = []
        for src in LIB:
            obj = os.path.join(work, os.path.basename(src) + tag + ".o")
            if subprocess.call(cc + defs + ["-c", os.path.join(work, src), "-o", obj], stderr=subprocess.DEVNULL) != 0:
                return None
            objs.append(obj)
        objsets[tag] = (defs, objs)
    caught = []
    for name, srcs, args, ldflags in TESTS:
        exe = os.path.join(work, name + ".bin")
        defs, objs = objsets["-tk" if name in WITH_TEST_KINDS else ""]
        if subprocess.call(cc + defs + [os.path.join(work, s) for s in srcs] + objs + [lib, "-lcrypto"] + ldflags + ["-o", exe],
                           stderr=subprocess.DEVNULL) != 0:
            caught.append(name + "(build)")
            if first:
                return caught
            continue
        if name == "net_peer":
            continue
        if args is None:
            cmds = [("gz_net", ["sh", os.path.join(work, "tests/net/test_gz_net.sh"), exe, os.path.join(work, "net_peer.bin")]),
                    ("keepalive", ["sh", os.path.join(work, "tests/net/test_keepalive.sh"), exe] + KEEPALIVE_ARGS)]
        else:
            cmds = [(name, [exe] + args)]
        for label, cmd in cmds:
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
    for _, line in mutant_lists.lines(os.path.join(src, "tests/net/mutants.txt"), encoding=None):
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
    inc, lib = secp_paths(build)
    mutants = load(src)
    triaged = mutant_lists.harmless(os.path.join(src, "tests/net/mutants.txt"))
    survivors, killed, broken, dead = [], 0, [], []
    for i, (name, path, old, new, nth) in enumerate([("baseline", None, None, None, None)] + mutants):
        if only and name not in only and name != "baseline":
            continue
        work = tempfile.mkdtemp(prefix="gz-mut-")
        try:
            for d in ("ports", "tests", "tools", "core/gazpacho/include"):
                shutil.copytree(os.path.join(src, d), os.path.join(work, d))
            if path:
                err = apply(os.path.join(work, path), old, new, nth)
                if err:
                    print("NOT APPLIED %-28s %s" % (name, err), flush=True)
                    broken.append(name)
                    continue
            caught = run_all(work, inc, lib, first and name != "baseline")
        finally:
            shutil.rmtree(work, ignore_errors=True)
        if name == "baseline":
            if caught:
                print("BASELINE FAILS: %s" % ", ".join(caught or ["library build"]))
                return 1
            print("baseline passes", flush=True)
            continue
        if caught is None:
            print("KILLED      %-28s by the compiler" % name, flush=True)
            killed += 1
            dead.append(name)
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
    print("RESULT: %d mutants, %d killed, %d survived (%s; untriaged: %s), %d not applied"
          % (killed + len(survivors) + len(broken), killed, len(survivors), ", ".join(survivors) or "none",
             ", ".join(untriaged) or "none", len(broken)))
    return 1 if untriaged or broken or orphans else 0


if __name__ == "__main__":
    sys.exit(main())
