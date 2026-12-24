#!/usr/bin/env python3
"""Mutation run for the tower's rules (core/tower and program/tower/twstore.c).

Each line of tests/tower/tower_mutants.txt is a deliberate small fault:

    NAME ## FILE ## OLD ## NEW [## N]

OLD must occur exactly once in FILE (a path under the repository root), or N
says which occurrence (1-based). "\\n" in OLD or NEW is a newline. Each mutant
is applied to a scratch copy of the tower's sources (never to the source
tree); the library, the store and the five unit tests are compiled there with
the C compiler alone and run. A mutant no test notices is a survivor; one that
does not compile is reported apart, since it tests nothing. Mutants are
compiled with warnings off (-w): a mutant that leaves a parameter unused, for
example, builds here although the project's GZ_WERROR build would refuse it.

The rung verifier's mutants (tests/tower/tower_mutants.d/verify.txt, the
folder read after the list) are caught by test_tower_verify, which links the
channel's builders and the member's signer from the build directory (build
test_tower_verify there) and runs only for core/tower/verify.c's mutants.

The tower links libsecp256k1 and libsodium: point GZ_BUILD at a configured
build directory (--build DIR, or GZ_BUILD; else build-rel next to the
repository, or ./build) whose _deps and libsodium trees hold them; building
the target test_tower_store there makes both.

usage: tools/mutate-tower.py [--check] [--build DIR] [-j N] [NAME...]
--check only confirms that every listed OLD still applies. Prints one line
per mutant and the counts; exits 1 if any survived, did not compile, or no
longer applies. Standard library only.
"""
import concurrent.futures
import glob
import os
import shutil
import subprocess
import sys
import tempfile
sys.path.append(os.path.dirname(os.path.abspath(__file__)))   # tools/mutant_lists.py, under python3 -I too
import mutant_lists  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "tests", "tower", "tower_mutants.txt")
# tests/program: keys_vectors.h, which the member's tests include (tw_member_sg.h).
TREES = ["core/tower", "program/tower", "tests/tower", "ports/net", "signer", "tests/program", "tests/channel"]
# tests/check.h: the plain checks test_tower_verify includes ("../check.h").
FILES = ["tests/check.h"]
LIB = ["core/tower/" + f for f in ("crypto.c", "tx.c", "blob.c", "engine.c", "sched.c", "fbackup.c", "wire.c",
                                   "serve.c", "verify.c")] + ["signer/tower.c", "signer/tests/tw_test_keys.c"]
# The member's side signs through the wallet signer's session keys
# (signer-process.md 5.9): its tests also compile member.c and link the
# wallet signer and what it needs, prebuilt in the build directory (signer/
# mutants are signer/tests/mutants.txt's, tools/mutate-signer.py).
MEMBER = ["core/tower/member.c"]
MEMBER_TESTS = ("member", "serve")
DROP = ("libgazpacho_tower.a", "libgazpacho_tower_member.a", "libgazpacho_signer_tower.a",
        "libgazpacho_signer_tower_test_keys.a", "libgazpacho_tower_link.a")
# The rung verifier (T-1, core/tower/verify.c) is called by test_tower_verify
# alone, which builds its honest rungs with the channel's builders and the
# member's signer (the two-party simulator): it links those prebuilt from the
# build directory, as the member's tests do, takes the channel vectors as its
# argument, and runs first and only for verify.c's mutants (and the baseline),
# since no other test calls the verifier and the verifier calls no other file.
VERIFY = ("verify", "tests/tower/test_tower_verify.c", "verify")
VERIFY_FILE = "core/tower/verify.c"
TESTS = [VERIFY, ("lib", "tests/tower/test_tower_lib.c", False), ("engine", "tests/tower/test_tower_engine.c", False),
         ("sched", "tests/tower/test_tower_sched.c", False), ("store", "tests/tower/test_tower_store.c", True),
         ("rev2nd184", "tests/tower/test_rev2nd184.c", True), ("wire", "tests/tower/test_tower_wire.c", False),
         ("vectors", "tests/tower/test_tower_vectors.c", False), ("member", "tests/tower/test_tower_member.c", False),
         ("serve", "tests/tower/test_tower_serve.c", "link"), ("signer", "signer/tests/test_signer_tower.c", False)]
# The listener's test also needs the BOLT 8 link and the transport (OpenSSL for its ChaCha20-Poly1305).
LINK = ["program/tower/twlink.c", "program/tower/twserve.c"] + ["ports/net/" + f for f in (
    "noise.c", "frame.c", "conn.c", "wipe.c", "envelope.c", "lnmsg.c", "peers.c")]
LIMIT = 300
CC = os.environ.get("CC", "cc")
NL_MARK = chr(92) + "n"


def deps(build):
    cands = [build, os.environ.get("GZ_BUILD", ""), os.path.join(os.path.dirname(ROOT), "build-rel"),
             os.path.join(ROOT, "build")]
    for b in cands:
        if not b:
            continue
        sec = glob.glob(os.path.join(b, "_deps", "secp256k1-zkp-build", "src", "libsecp256k1.a"))
        sod = os.path.join(b, "libsodium", "lib", "libsodium.a")
        if sec and os.path.exists(sod):
            return (["-I" + os.path.join(b, "_deps", "secp256k1-zkp-src", "include"),
                     "-I" + os.path.join(b, "libsodium", "include")], [sec[0], sod])
    sys.exit("mutate-tower: no build directory with libsecp256k1.a and libsodium.a (set GZ_BUILD)")


def signer_libs(build, target="test_tower_member"):
    """The libraries TARGET (test_tower_member, test_tower_verify) links
    beyond the tower's own sources, read from CMake's link line in the build
    directory, as absolute paths."""
    for b in (build, os.environ.get("GZ_BUILD", ""), os.path.join(os.path.dirname(ROOT), "build-rel"),
              os.path.join(ROOT, "build")):
        d = os.path.join(b, "tests", "tower") if b else ""
        link = os.path.join(d, "CMakeFiles", target + ".dir", "link.txt") if d else ""
        if link and os.path.exists(link):
            with open(link) as f:
                words = f.read().split()
            # Shared libraries too: the wallet signer's archives need OpenSSL's libcrypto.
            out = [w if w.startswith("-l") else os.path.normpath(os.path.join(d, w)) for w in words
                   if (w.startswith("-l") or w.endswith((".a", ".so")) or ".so." in os.path.basename(w))
                   and os.path.basename(w) not in DROP]
            return ["-Wl,--start-group"] + out + ["-Wl,--end-group"]
    sys.exit("mutate-tower: no build directory with %s's link line (build %s)" % (target, target))


def signer_incs():
    """The wallet signer's public headers and those it includes (core and wallet)."""
    dirs = sorted(glob.glob(os.path.join(ROOT, "core", "*", "include"))) + [
        os.path.join(ROOT, "wallet", "include"), os.path.join(ROOT, "wallet", "tx", "include")]
    return ["-I" + d for d in dirs if os.path.isdir(d)]


def load():
    out = []
    for where, line in mutant_lists.lines(LIST, encoding=None):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        part = line.split(" ## ")
        if len(part) not in (4, 5):
            sys.exit("%s: expected NAME ## FILE ## OLD ## NEW [## N]" % where)
        name, path, old, new = part[:4]
        which = int(part[4]) if len(part) == 5 else 0
        out.append((name, path, old.replace(NL_MARK, chr(10)), new.replace(NL_MARK, chr(10)), which))
    return out


def apply(text, old, new, which):
    count = text.count(old)
    if count == 0 or (which == 0 and count != 1) or which > count:
        return None, count
    at = -1
    for _ in range(which or 1):
        at = text.index(old, at + 1)
    return text[:at] + new + text[at + len(old):], count


def first_error(stderr):
    """The compiler's first error line (not an "In file included from" line)."""
    lines = stderr.strip().splitlines() or [""]
    return next((l for l in lines if "error" in l), lines[0]).strip()[:240]


def run_one(mutant, inc, libs, slibs):
    name, path, old, new, which = mutant
    work = tempfile.mkdtemp(prefix="gz-twmut-")
    try:
        for t in TREES:
            shutil.copytree(os.path.join(ROOT, t), os.path.join(work, t))
        for f in FILES:
            shutil.copy(os.path.join(ROOT, f), os.path.join(work, f))
        if path is not None:                        # None: the baseline, the code as it is
            target = os.path.join(work, path)
            with open(target) as f:
                text, count = apply(f.read(), old, new, which)
            if text is None:
                return name, "BAD-LIST", "OLD occurs %d times in %s" % (count, path)
            with open(target, "w") as f:
                f.write(text)
        for test, source, store in TESTS:
            if store == "verify" and path is not None and path != VERIFY_FILE:
                continue
            exe = os.path.join(work, "t_" + test)
            cmd = [CC, "-std=c11", "-O1", "-w", "-I" + os.path.join(work, "core/tower/include"),
                   "-I" + os.path.join(work, "signer/include"), "-I" + os.path.join(work, "signer/tests"),
                   "-I" + os.path.join(work, "tests/program"),
                   "-I" + os.path.join(work, "program/tower"), "-I" + os.path.join(work, "tests/tower")] + inc
            cmd += [os.path.join(work, s) for s in LIB]
            if test in MEMBER_TESTS:
                cmd += [os.path.join(work, s) for s in MEMBER] + slibs["inc"]
            if store == "verify":
                cmd += slibs["inc"] + ["-I" + os.path.join(work, "tests/channel")]
            if store is True:
                cmd.append(os.path.join(work, "program/tower/twstore.c"))
            if store == "link":
                cmd += ["-I" + os.path.join(work, "ports/net"), "-D_GNU_SOURCE"] + [os.path.join(work, s) for s in LINK]
            cmd += [os.path.join(work, source), "-o", exe] + (slibs["libs"] if test in MEMBER_TESTS else []) + \
                (slibs["verify"] if store == "verify" else []) + libs + \
                ["-lpthread"] + (["-lcrypto"] if store == "link" else [])
            built = subprocess.run(cmd, capture_output=True, text=True)
            if built.returncode != 0:
                return name, "NO-COMPILE", "%s: %s" % (test, first_error(built.stderr))
            try:
                argv = [exe] + ([os.path.join(work, "tests/channel/vectors.txt")] if store == "verify" else [])
                ran = subprocess.run(argv, capture_output=True, timeout=LIMIT, cwd=work)
                if ran.returncode != 0:
                    return name, "caught", test
            except subprocess.TimeoutExpired:
                return name, "caught", test + " (hung)"
        return name, "SURVIVED", ""
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main():
    args = sys.argv[1:]
    jobs, check, build = 2, False, ""
    while args[:1] in (["-j"], ["--check"], ["--build"]):
        if args[0] == "--check":
            check, args = True, args[1:]
        elif args[0] == "--build":
            build, args = args[1], args[2:]
        else:
            jobs, args = int(args[1]), args[2:]
    mutants = [m for m in load() if not args or m[0] in args]
    names = [m[0] for m in mutants]
    if len(set(names)) != len(names):
        sys.exit("tower_mutants.txt: a name is used twice")
    if check:
        bad = 0
        for name, path, old, new, which in mutants:
            with open(os.path.join(ROOT, path)) as f:
                text, count = apply(f.read(), old, new, which)
            if text is None:
                bad += 1
                print("BAD-LIST   %-34s OLD occurs %d times in %s" % (name, count, path))
        print("%d mutants: %d apply, %d do not" % (len(mutants), len(mutants) - bad, bad))
        return 1 if bad else 0
    inc, libs = deps(build)
    slibs = {"libs": signer_libs(build), "inc": signer_incs(), "verify": signer_libs(build, "test_tower_verify")}
    # The unmutated code must build and pass every test, or every verdict
    # below is the runner's, not a mutant's (27 to 29 of 66 once "did not
    # compile" for a header the runner did not copy).
    _, verdict, detail = run_one(("baseline", None, None, None, 0), inc, libs, slibs)
    if verdict != "SURVIVED":
        print("FAIL: the unmutated tower does not pass: %s %s" % (verdict, detail), flush=True)
        return 1
    print("baseline: every test passes on the unmutated tower", flush=True)
    counts = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for name, verdict, detail in pool.map(lambda m: run_one(m, inc, libs, slibs), mutants):
            counts[verdict] = counts.get(verdict, 0) + 1
            print("%-10s %-34s %s" % (verdict, name, detail), flush=True)
    print("%d mutants: %d caught, %d survived, %d did not compile, %d bad list entries" % (
        len(mutants), counts.get("caught", 0), counts.get("SURVIVED", 0),
        counts.get("NO-COMPILE", 0), counts.get("BAD-LIST", 0)))
    return 0 if counts.get("caught", 0) == len(mutants) else 1


if __name__ == "__main__":
    sys.exit(main())
