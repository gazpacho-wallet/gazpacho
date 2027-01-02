#!/usr/bin/env python3
"""The solo tree's switch is no flag: each way to give its macro to a whole build is refused (rev472a M1; D-switch8-1).

usage: check_solo_refused.py SOURCE_DIR BUILD_DIR

The test builds' own copies of the libraries that hold the solo tree's locks are compiled with GZ_SOLO_TEST_BUILD and with
the mark GZ_SOLO_COPY_NOT_A_RELEASE, from one line of core/tree/CMakeLists.txt. A person who builds the program for themselves
and gives the macro as a flag must get no program:

  1. THE CONFIGURE. A fresh configure of SOURCE_DIR stops, with the refusal's own words, for the macro in CMAKE_C_FLAGS, in
     the flags of each configuration, in the environment's CFLAGS or CC, in a compiler's argument, in the top-level
     folder's compile options or definitions, and in an option added while the folders are read; and for the mark and the
     two older switches in a flag; and for a copy's archive among the options of a link line.
  2. THE COMPILER. Every source of BUILD_DIR's release targets (every target that is not of the test builds' copies, its
     source outside a tests folder; each source once) is preprocessed with its own command and the macro
     added. Either the compiler stops at the compile error, or the text it reads is the text it reads without the macro,
     token for token. A source it stops reads the same text with the mark alone as with nothing. So no one flag changes a
     line of what people install, whatever put it there. The node's sources are read with its older switch GZ_CT_SOLO alone too.

Its own faults, in the same run: a tree library's header without the compile error is found by 2, a project that never asks
the refusal by 1, and a project that does and is given nothing configures.
"""
import concurrent.futures
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_solo_copies import is_copy    # noqa: E402  (the one list of the targets that may)

MACRO, MARK = "GZ_SOLO_TEST_BUILD", "GZ_SOLO_COPY_NOT_A_RELEASE"
REFUSED = "the solo tree's switch is refused"
STOPPED = re.compile(r"error: .*the solo tree's switch (?:outside the test builds' own copies|in the program people install)")
# a source or header the build itself makes, not made yet
MADE = re.compile(r"(?:gzp_build_commit\.h|/static_files\.c|/offpath_plant/\S+\.c): No such file")
# a release target of each library that holds a lock, and the program: the macro must stop at least one source of each
MUST_STOP = ("gazpacho_tree", "gazpacho_signer", "gazpacho_funding", "gazpacho_node", "gazpacho_program", "gazpacho")


def cache(build):
    out = {}
    with open(os.path.join(build, "CMakeCache.txt"), encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"([^#/:][^:]*):[A-Z]+=(.*)$", line)
            if m:
                out[m.group(1)] = m.group(2)
    return out


def configure(source, build, args, env):
    """(exit code, what it said) of one fresh configure."""
    e = {k: v for k, v in os.environ.items() if k not in ("CFLAGS", "CPPFLAGS", "CC", "LDFLAGS")}
    e.update(env)
    have = cache(build)
    with tempfile.TemporaryDirectory() as d:
        cmd = [have["CMAKE_COMMAND"], "-S", source, "-B", os.path.join(d, "b"), "-G", have["CMAKE_GENERATOR"],
               "-DCMAKE_BUILD_TYPE=Release", "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"]
        if "CC" not in env:
            cmd.append("-DCMAKE_C_COMPILER=" + have["CMAKE_C_COMPILER"])
        deps = os.path.join(build, "_deps")
        given = {k: v for k, v in have.items() if k.startswith("FETCHCONTENT_SOURCE_DIR_") and v}   # the build's own sources
        for n in sorted(os.listdir(deps) if os.path.isdir(deps) else []):
            if n.endswith("-src"):
                given.setdefault("FETCHCONTENT_SOURCE_DIR_" + n[:-4].upper(), os.path.join(deps, n))
        cmd += ["-D%s=%s" % kv for kv in sorted(given.items())]
        if have.get("GZ_DEPS_DIR"):
            cmd.append("-DGZ_DEPS_DIR=" + have["GZ_DEPS_DIR"])
        r = subprocess.run(cmd + [a.replace("@D@", d) for a in args], capture_output=True, text=True, env=e, check=False,
                           timeout=600)
        return r.returncode, " ".join((r.stdout + r.stderr).split())


def ways(build, d):
    """[(name, arguments, environment)]: each way a flag reaches every source of a build."""
    flag = "-D" + MACRO
    cc = cache(build)["CMAKE_C_COMPILER"]

    def included(name, text):
        path = os.path.join(d, name)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    # an archive with nothing in it, so that the compiler's own trial at the start of a configure links
    archive = "-Wl,--whole-archive,%s,--no-whole-archive" % included("libgazpacho_tree_solo.a", "!<arch>\n")
    out = [("CMAKE_C_FLAGS", ["-DCMAKE_C_FLAGS=" + flag], {}),
           ("CMAKE_C_FLAGS, a blank after -D, with a value, among others", ["-DCMAKE_C_FLAGS=-O2 -D %s=1 -g" % MACRO], {}),
           ("the environment's CFLAGS", [], {"CFLAGS": flag}),
           ("an argument of the environment's CC", [], {"CC": "%s %s" % (cc, flag)}),
           ("add_compile_options", ["-DCMAKE_PROJECT_INCLUDE=" + included("o.cmake", "add_compile_options(%s)\n" % flag)], {}),
           ("add_compile_definitions",
            ["-DCMAKE_PROJECT_INCLUDE=" + included("d.cmake", "add_compile_definitions(%s=1)\n" % MACRO)], {}),
           ("add_definitions", ["-DCMAKE_PROJECT_INCLUDE=" + included("e.cmake", "add_definitions(%s)\n" % flag)], {}),
           ("an option added to the top folder while another is read", ["-DCMAKE_PROJECT_libsecp256k1_INCLUDE=" + included(
               "l.cmake", "set_property(DIRECTORY \"${CMAKE_SOURCE_DIR}\" APPEND PROPERTY COMPILE_OPTIONS %s)\n" % flag)], {}),
           ("the copies' mark with the macro", ["-DCMAKE_C_FLAGS=%s -D%s" % (flag, MARK)], {}),
           ("the copies' mark alone", ["-DCMAKE_C_FLAGS=-D" + MARK], {}),
           ("a copy's archive in CMAKE_EXE_LINKER_FLAGS", ["-DCMAKE_EXE_LINKER_FLAGS=" + archive], {}),
           ("a copy's archive in the environment's LDFLAGS", [], {"LDFLAGS": archive}),
           ("the node's older switch", ["-DCMAKE_C_FLAGS=-DGZ_CT_SOLO=1"], {}),
           ("the signer's older switch", ["-DCMAKE_C_FLAGS=-DGZ_SG_SOLO_HOLD=1"], {})]
    out += [("CMAKE_C_FLAGS_" + c, ["-DCMAKE_C_FLAGS_%s=%s" % (c, flag)], {})
            for c in ("RELEASE", "DEBUG", "RELWITHDEBINFO", "MINSIZEREL")]
    return out


def not_refused(source, build, cases):
    """The cases whose configure went on, or stopped for another reason than the refusal."""
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        got = list(pool.map(lambda c: configure(source, build, c[1], c[2]), cases))
    return ["%s: %s" % (name, "the configure went on" if rc == 0 else "the configure stopped for another reason: " + said[-300:])
            for (name, _, _), (rc, said) in zip(cases, got) if rc == 0 or REFUSED not in said]


def release_sources(build):
    """[(target, file, folder, command without its output)] of every source outside the tests that a release target compiles,
    once: as a library or program of MUST_STOP compiles it, else by the target that gives it the fewest definitions (the
    variants built for tests add definitions of their own, and none of them has to do with the macro)."""
    with open(os.path.join(build, "compile_commands.json"), encoding="utf-8") as f:
        entries = json.load(f)
    names = set()
    for e in entries:
        words = shlex.split(e["command"])
        m = re.search(r"CMakeFiles/([^/]+)\.dir/", words[words.index("-o") + 1]) if "-o" in words else None
        if m:
            names.add(m.group(1))
    best = {}
    for e in entries:
        words = shlex.split(e["command"])
        if "-o" not in words or "/_deps/" in e["file"] or "/tests/" in e["file"]:
            continue
        k = words.index("-o")
        m = re.search(r"CMakeFiles/([^/]+)\.dir/", words[k + 1])
        if not m or is_copy(m.group(1), names):
            continue
        rank = (m.group(1) not in MUST_STOP, sum(w.startswith("-D") for w in words))
        if e["file"] not in best or rank < best[e["file"]][0]:
            best[e["file"]] = (rank, (m.group(1), e["file"], e["directory"],
                                      [w for i, w in enumerate(words) if i not in (k, k + 1) and w != "-c"]))
    return [entry for _, entry in best.values()]


def read(folder, command, *flags):
    """(what the compiler's preprocessor read, its tokens; None when it stopped; what it said)."""
    r = subprocess.run(command + list(flags) + ["-E", "-P"], cwd=folder, capture_output=True, text=True, check=False,
                       errors="replace")
    return (" ".join(r.stdout.split()) if r.returncode == 0 else None), r.stderr


def one(entry, *front):
    """(1 if the macro stopped this source, the finding or None); `front`: options put before the command's own."""
    target, name, folder, command = entry
    command = command[:1] + list(front) + command[1:]
    if target == "gazpacho_node":       # the node's older switch by itself: a compile error, or nothing of the source changes
        older, said = read(folder, command, "-DGZ_CT_SOLO=1")
        if (older is None and not STOPPED.search(said)) or (older is not None and older != read(folder, command)[0]):
            return 0, "%s (%s): the node's older switch alone is not stopped by the compile error: %s" % (name, target, said.strip()[:200])
    with_, said = read(folder, command, "-D" + MACRO)
    if with_ is None and not STOPPED.search(said):
        if MADE.search(said):       # a build of some targets alone: nothing of this source is there to read
            return 0, None
        return 0, "%s (%s): stopped by something else than the compile error: %s" % (name, target, said.strip()[:200])
    plain, said = read(folder, command)
    if plain is None and not MADE.search(said):
        return 0, "%s (%s): not read at all: %s" % (name, target, said.strip()[:200])
    if with_ is None:
        if read(folder, command, "-D" + MARK)[0] != plain:
            return 0, "%s (%s): the mark alone changes what the compiler reads" % (name, target)
        return 1, None
    if with_ != plain:
        return 0, "%s (%s): the macro alone changes what the compiler reads, and nothing stops it" % (name, target)
    return 0, None


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source, build = (os.path.abspath(a) for a in sys.argv[1:])
    bad = []
    entries = release_sources(build)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        got = list(pool.map(one, entries))
    bad += [f for _, f in got if f]
    stopped = {}
    for (target, _, _, _), (stop, _) in zip(entries, got):
        stopped[target] = stopped.get(target, 0) + stop
    bad += ["%s: no source of it is stopped by the macro (or it is no target of this build)" % t for t in MUST_STOP
            if not stopped.get(t)]
    with tempfile.TemporaryDirectory() as d:
        cases = ways(build, d)
        bad += ["the configure is not refused: " + b for b in not_refused(source, build, cases)]
        # its own faults
        with open(os.path.join(source, "core", "tree", "include", "gazpacho", "tree.h"), encoding="utf-8") as f:
            header = f.read()
        loose = re.sub(r"#ifndef %s\n#error[^\n]*\n#endif\n" % MARK, "", header)
        os.makedirs(os.path.join(d, "gazpacho"))
        with open(os.path.join(d, "gazpacho", "tree.h"), "w", encoding="utf-8") as f:
            f.write(loose)
        checks = [e for e in entries if e[0] == "gazpacho_tree" and e[1].endswith("/core/tree/checks.c")]
        if loose == header or len(checks) != 1 or "nothing stops it" not in (one(checks[0], "-I" + d)[1] or ""):
            bad.append("self-test: a header without the compile error is not found")
        refusal = "include(%s)\ngz_solo_refuse_flags()\n" % os.path.join(source, "tools", "solo-flag-refusal.cmake")
        for name, text, args, want in (
                ("a project that never asks", "", cases[0][1], 1),
                ("one that asks, given nothing", refusal + "gz_solo_refuse_targets()\n", [], 1),
                ("one that asks, given the flag", refusal, cases[0][1], 0),
                ("one whose own target has the macro", refusal + "add_library(l STATIC l.c)\ntarget_compile_definitions("
                 "l PRIVATE %s)\ngz_solo_refuse_targets()\n" % MACRO, [], 0),
                ("one whose own program has a copy among its link options", refusal + "add_executable(l l.c)\ntarget_link_options("
                 "l PRIVATE libgazpacho_signer_solo.a)\ngz_solo_refuse_targets()\n", [], 0),
                ("one whose own program is marked for the copies", refusal + "add_executable(l l.c)\nset_target_properties("
                 "l PROPERTIES GZ_SOLO_COPIES ON)\ngz_solo_refuse_targets()\n", [], 0)):
            p = os.path.join(d, "p")
            os.makedirs(p, exist_ok=True)
            with open(os.path.join(p, "l.c"), "w", encoding="utf-8") as f:
                f.write("int l;\n")
            with open(os.path.join(p, "CMakeLists.txt"), "w", encoding="utf-8") as f:
                f.write("cmake_minimum_required(VERSION 3.14)\nproject(p LANGUAGES C)\n" + text)
            rc, said = configure(p, build, args, {})
            if (rc == 0) != bool(want) or (not want and REFUSED not in said):
                bad.append("self-test: %s: exit %d: %s" % (name, rc, said[-300:]))
    for b in bad:
        print(b)
    print("check_solo_refused: %s (%d sources of what people install, %d stopped by the macro alone; %d ways to configure)"
          % ("FAIL" if bad else "PASS", len(entries), sum(stopped.values()), len(cases)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
