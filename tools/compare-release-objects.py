#!/usr/bin/env python3
"""Two builds of the programs people install, compared object by object.

usage: compare-release-objects.py BASE_BUILD HEAD_BUILD [--map OLD=NEW] [--expect FILE]

For a change that must leave the release libraries' compiled code as it was (docs/design-2026-12/SOLO-SWITCHES.md 7,
step 7: the test builds' own copies are new targets; the libraries every program links are not touched). Both folders
are builds of the same configuration (the same compiler, build type and options), of the base and of the head, each of
the targets people install (at least `gazpacho`).

Every object file and every linked program of BASE_BUILD (its fetched dependencies aside) is looked for at the same place in HEAD_BUILD and
compared: the bytes of each section the program is made of (code, constants, data; not the debug or comment sections),
its relocations, and the names it defines and asks for. --map OLD=NEW replaces the bytes OLD by NEW (of the same length)
in the base's sections first: a source path the compiler wrote into a constant (__FILE__), where the two trees stand in
folders of different names. Put the two source folders, and the two build folders, at paths of ONE LENGTH (base/ and head/,
b-bas/ and b-rel/): a path of another length cannot be mapped, moves everything after it in the section, and the object and
each program that holds it then differ for that alone. The commit in the build's own version text is of one length always:
--map BASECOMMIT=HEADCOMMIT (12 figures each). No CI job runs this: it is a measurement, made once for a change that promises
it, with one compiler and one build type, which the pull request names. An object of the base that the head does not have is a difference.

Prints each object that differs with the sections that do, then the count. Exit 0 when none differs, or when those that
do are exactly the lines of --expect FILE (one object path a line; `#` starts a comment): the differences a person has
read and named. Needs objdump, objcopy and nm (binutils).
"""
import hashlib
import os
import subprocess
import sys
import tempfile

KEEP = (".text", ".rodata", ".data", ".bss", ".init_array", ".fini_array", ".tdata", ".tbss")


def run(*a):
    """The tool's output; a tool that is missing or fails ends the comparison: no answer is never "the same"."""
    try:
        r = subprocess.run(a, capture_output=True, text=True, check=False)
    except OSError as e:
        sys.exit("compare-release-objects: cannot run %s: %s" % (a[0], e))
    if r.returncode != 0:
        sys.exit("compare-release-objects: %s failed on %s: %s" % (a[0], a[-1], r.stderr.strip()[:200]))
    return r.stdout


def sections(path):
    """[(name, size)] of the sections the program is made of."""
    out = []
    for line in run("objdump", "-h", path).splitlines():
        p = line.split()
        if len(p) >= 7 and p[0].isdigit() and p[1].startswith(KEEP):
            out.append((p[1], int(p[2], 16)))
    return out


def facts(path, maps):
    """{what: digest} of one object."""
    out = {}
    with tempfile.TemporaryDirectory() as d:
        for i, (name, size) in enumerate(sections(path)):
            raw = b""
            if size and not name.startswith((".bss", ".tbss")):
                dump = os.path.join(d, "s%d" % i)
                run("objcopy", "-O", "binary", "--only-section=" + name, path, dump)
                if not os.path.exists(dump):
                    sys.exit("compare-release-objects: objcopy wrote nothing for %s of %s" % (name, path))
                with open(dump, "rb") as f:
                    raw = f.read()
                if len(raw) != size:
                    sys.exit("compare-release-objects: %s of %s: %d bytes read, %d expected" % (name, path, len(raw), size))
            for old, new in maps:
                raw = raw.replace(old, new)
            key = "section " + name
            n = 1
            while key in out:            # several sections of one name (a function each): in the object's order
                n += 1
                key = "section %s #%d" % (name, n)
            out[key] = hashlib.sha256(b"%d:" % size + raw).hexdigest()
    rel, kept = [], False                # the relocations of the compared sections alone: the debug sections' are
    for line in run("objdump", "-r", path).splitlines():      # offsets into the build folder's own name
        if line.startswith("RELOCATION RECORDS FOR ["):
            kept = line.split("[", 1)[1].split("]", 1)[0].startswith(KEEP)
        if kept and ".debug_" not in line:
            rel.append(line)
    rel = "\n".join(rel)
    out["relocations"] = hashlib.sha256(rel.encode()).hexdigest()
    names = sorted(" ".join(line.split()[-2:]) for line in run("nm", path).splitlines() if line.strip())
    out["names"] = hashlib.sha256("\n".join(names).encode()).hexdigest()
    return out


def linked(path):
    """1 for a linked program: an ELF file that may be run and is no object or library."""
    if os.path.islink(path) or not os.access(path, os.X_OK) or path.endswith((".o", ".a", ".so", ".py", ".sh")):
        return False
    with open(path, "rb") as f:
        return f.read(4) == b"\x7fELF"


def objects(build):
    """The object files of a build and its linked programs: a program holds what was really linked into it, so a
    library that got one more object, or another library in the link, shows there."""
    out = []
    for d, sub, names in os.walk(build):
        sub[:] = [s for s in sub if s != "_deps"]
        out += [os.path.relpath(os.path.join(d, n), build) for n in names
                if n.endswith(".o") or ("CMakeFiles" not in d and "-build" not in d and linked(os.path.join(d, n)))]
    return sorted(out)


def main(argv):
    maps, expect = [], None
    while "--map" in argv:
        k = argv.index("--map")
        old, new = argv[k + 1].split("=", 1)
        if len(old) != len(new):
            sys.exit("--map wants two texts of one length")
        maps.append((old.encode(), new.encode()))
        del argv[k:k + 2]
    if "--expect" in argv:
        k = argv.index("--expect")
        with open(argv[k + 1], encoding="utf-8") as f:
            expect = sorted(line.split("#")[0].strip() for line in f if line.split("#")[0].strip())
        del argv[k:k + 2]
    if len(argv) != 2:
        sys.exit(__doc__)
    base, head = argv
    differ = []
    objs = objects(base)
    if not objs:
        sys.exit("%s holds no object file" % base)
    for rel in objs:
        other = os.path.join(head, rel)
        if not os.path.exists(other):
            differ.append(rel)
            print("DIFFERS %s: not in the head's build" % rel)
            continue
        a, b = facts(os.path.join(base, rel), maps), facts(other, [])
        what = sorted(k for k in set(a) | set(b) if a.get(k) != b.get(k))
        if what:
            differ.append(rel)
            print("DIFFERS %s: %s" % (rel, ", ".join(what)))
    print("%d objects of the base compared, %d differ" % (len(objs), len(differ)))
    if expect is not None:
        if sorted(differ) != expect:
            print("the objects that differ are not the ones named in --expect")
            return 1
        return 0
    return 1 if differ else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
