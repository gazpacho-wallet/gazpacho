#!/usr/bin/env python3
"""Write core/gazpacho/include/gazpacho/layout_tags.h: the layout tags of the
structs the journal saves as bytes, and a static assert for every leaf of each
(spec/journal.md 9.5; docs/design-2026-12/JOURNAL-STEP1.md 3, D-jstep1-3 and
D-jstep1-4).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

The leaves come from clang's own record layout (-fdump-record-layouts) over a
small file that includes the structs' headers. Each struct is flattened into
its leaves: member structs expanded, arrays of structs expanded once with
their count and stride. A leaf is its offset, its size, its element count and
its scalar class (u: unsigned integer, s: signed integer, b: byte array).
Padding is not a leaf. The tag is the first 8 bytes of SHA-256 over the
struct's size and its leaves in offset order, each with its member path
(review B of #315, M2: two members of one type and size swapped change no
offset, size or class, only which name sits where). No type spellings and no
target: uint64_t spelt unsigned long long leaves it equal, and journals move
between x86_64 and aarch64. A member renamed changes it unless RENAMES maps
the new path to the old one (a rename that keeps the meaning). Moving,
resizing, adding or swapping members changes it. The tag covers the layout,
not the meaning: an enum renumbered or a field's unit changed keeps it, and
is a change the reviewer must catch (spec/journal.md 9.5).

The header holds, for each struct: the tag, the base tag (the tag of the
struct when the journal first saved sparse records: a whole record, which
carries no tag, is read as having it), its size, a sizeof static assert, and
an offsetof and sizeof static assert for every leaf (a leaf inside an array
asserted at its first element, and the array at its count and stride). Any
compiler or platform whose layout differs fails to build.

Usage: gen-layout-tags.py [--cc CC] [-I DIR]... [--out FILE | --print-tags]
       [--header H]... [--struct NAME]...
With no -I, the core's include folders and the secp256k1-zkp headers of the
first build folder that has them.
"""
import argparse
import glob
import hashlib
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = "core/gazpacho/include/gazpacho/layout_tags.h"
# The structs the journal saves as bytes: (struct, macro stem, header).
STRUCTS = [
    ("gz_che_persist_t", "CHE", "gazpacho/channel_engine.h"),
    ("gz_pay_persist_t", "PAY", "gazpacho/payment.h"),
]
# The base tags (JOURNAL-STEP1.md 3, "Whole records too"): each struct's tag
# when step 1 merged. Never changed: a whole record (channel field 6, payment
# field 4) is read as having it, so a decoder of a base-tag layout reads them.
# gz_che_persist_t's is the tag with solo-3's leaf_form (#332, merged before
# step 1): a leaf in what was padding, which gz_che_restore sets from the
# configuration and never reads from saved bytes, so a whole record of before
# it reads the same.
BASE = {
    "gz_che_persist_t": 0x54b92bdf05501937,
    "gz_pay_persist_t": 0x10aaf9c2a3280118,
}

# Renames that keep a member's meaning: {struct: {new path: old path}}. The tag
# hashes the old path, so it stays equal (and the static asserts use the new).
RENAMES = {
    "gz_che_persist_t": {},
    "gz_pay_persist_t": {},
}

SIGNED = {"signed char": 1, "short": 2, "int": 4, "long": 8, "long long": 8}
UNSIGNED = {"unsigned char": 1, "unsigned short": 2, "unsigned int": 4, "unsigned long": 8,
            "unsigned long long": 8, "_Bool": 1, "char": 1}


class LayoutError(Exception):
    pass


def scalar_sizes(cc, flags):
    """The target's integer sizes, from the compiler's own macros."""
    out = subprocess.run([cc, "-dM", "-E", "-x", "c", "-"] + flags, input="", capture_output=True, text=True,
                         check=True).stdout
    m = dict(re.findall(r"#define (__SIZEOF_[A-Z_]+__) (\d+)", out))
    size = {"short": int(m["__SIZEOF_SHORT__"]), "int": int(m["__SIZEOF_INT__"]),
            "long": int(m["__SIZEOF_LONG__"]), "long long": int(m["__SIZEOF_LONG_LONG__"])}
    s = dict(SIGNED)
    u = dict(UNSIGNED)
    for k, v in size.items():
        s[k] = v
        u["unsigned " + k] = v
    return s, u


def dump(cc, flags, headers, names, extra=""):
    src = "".join('#include "%s"\n' % h for h in headers) + extra
    src += "".join("_Static_assert(sizeof(%s) > 0, \"\");\n" % n for n in names)
    with tempfile.TemporaryDirectory() as d:
        f = os.path.join(d, "probe.c")
        with open(f, "w") as fh:
            fh.write(src)
        r = subprocess.run([cc, "-std=c11", "-fsyntax-only", "-Xclang", "-fdump-record-layouts",
                            "-Xclang", "-fdump-record-layouts-canonical"] + flags + [f],
                           capture_output=True, text=True)
    if r.returncode != 0:
        raise LayoutError("the compiler refused the probe:\n" + r.stderr)
    return r.stdout


def blocks(text):
    """Every record's block: name -> (size, [(offset, depth, type, name)])."""
    out = {}
    for blk in text.split("*** Dumping AST Record Layout")[1:]:
        lines = [ln for ln in blk.splitlines() if "|" in ln]
        if not lines:
            continue
        head = lines[0].split("|", 1)[1].strip()
        members, size = [], None
        for ln in lines[1:]:
            left, right = ln.split("|", 1)
            m = re.search(r"\[sizeof=(\d+)", right)
            if m:
                size = int(m.group(1))
                continue
            if not left.strip():
                continue
            depth = (len(right) - len(right.lstrip(" "))) // 2
            body = right.strip()
            typ, name = body.rsplit(" ", 1)
            if not re.fullmatch(r"\s*\d+\s*", left):
                # a bit-field: refused when a saved struct reaches it (Flattener)
                members.append((int(left.split(":")[0]), depth, "<bit-field> " + typ, name))
                continue
            members.append((int(left), depth, typ, name))
        if head.startswith("struct "):
            head = head[len("struct "):]
        if size is not None and head not in out:
            out[head] = (size, members)
    return out


def split_array(typ):
    dims = [int(x) for x in re.findall(r"\[(\d+)\]", typ)]
    base = re.sub(r"\[\d+\]", "", typ).strip()
    if base.startswith("struct "):
        base = base[len("struct "):]
    return base, dims


def prod(xs):
    n = 1
    for x in xs:
        n *= x
    return n


class Flattener:
    def __init__(self, recs, signed, unsigned, enums):
        self.recs, self.signed, self.unsigned, self.enums = recs, signed, unsigned, enums

    def scalar(self, base):
        if base in self.unsigned:
            return "u", self.unsigned[base]
        if base in self.signed:
            return "s", self.signed[base]
        if base in self.enums:
            return self.enums[base]
        return None

    def leaves(self, name, base_off=0, path="", arrays=()):
        """The leaves of record `name` placed at base_off, as
        (offset, size, count, class, arrays, c_path, total_bytes)."""
        size, members = self.recs[name]
        out = []
        first = min((d for _, d, _, _ in members), default=1)
        top = [(i, m) for i, m in enumerate(members) if m[1] == first]
        for i, (off, depth, typ, mname) in top:
            if typ.startswith("<bit-field>") or "*" in typ or typ.startswith("union ") or "(" in typ:
                raise LayoutError("%s.%s: %r is a bit-field, pointer, union or function: a struct saved as bytes "
                                  "holds none" % (name, mname, typ))
            base, dims = split_array(typ)
            cpath = path + mname
            sc = self.scalar(base)
            if sc is not None:
                cls, esz = sc
                n = prod(dims)
                if cls == "u" and esz == 1 and dims:
                    cls = "b"
                if base == "char":
                    cls = "b"
                out.append((base_off + off, esz, n, cls, arrays, cpath, esz * n))
            elif base in self.recs:
                esz = self.recs[base][0]
                if dims:
                    n = prod(dims)
                    idx = "".join("[0]" for _ in dims)
                    out.append((base_off + off, esz, n, "r", arrays, cpath, esz * n))
                    out += self.leaves(base, base_off + off, cpath + idx + ".", arrays + ((n, esz),))
                else:
                    out += self.leaves(base, base_off + off, cpath + ".", arrays)
            else:
                raise LayoutError("%s.%s: type %r is not a known scalar, enum or struct" % (name, mname, typ))
        return out


def tag_of(size, leaves, renames=None):
    renames = renames or {}
    h = hashlib.sha256()
    h.update(b"gazpacho layout tag v2\n")
    h.update(("size %d\n" % size).encode())
    for off, esz, n, cls, arrays, cpath, _ in sorted(leaves, key=lambda x: (x[0], x[3] == "r" and 0 or 1, -x[6])):
        if cls == "r":
            continue  # its leaves are hashed; its count and stride go with them
        arr = "".join("[%d/%d]" % a for a in arrays)
        h.update(("%d %d %d %s%s %s\n" % (off, esz, n, cls, arr, renames.get(cpath, cpath))).encode())
    return int.from_bytes(h.digest()[:8], "big")


def enum_probe(cc, flags, headers, names, unknown):
    """Each enum's size and signedness, from the compiler: a probe struct per
    enum whose two byte arrays are one long if it is signed (else two) and as
    long as the enum."""
    extra = ""
    for i, t in enumerate(sorted(unknown)):
        extra += "struct gz_lt_probe_%d { char s[((%s)-1 < 0) ? 1 : 2]; char z[sizeof(%s)]; };\n" % (i, t, t)
        extra += "_Static_assert(sizeof(struct gz_lt_probe_%d) > 0, \"\");\n" % i
    recs = blocks(dump(cc, flags, headers, names, extra))
    out = {}
    for i, t in enumerate(sorted(unknown)):
        b = recs.get("gz_lt_probe_%d" % i)
        if not b:
            raise LayoutError("no probe for %s (not an enum?)" % t)
        dims = {m[3]: split_array(m[2])[1] for m in b[1]}
        out[t] = ("s" if dims["s"] == [1] else "u", dims["z"][0])
    return out


def generate(cc, flags, structs=STRUCTS, base=BASE, renames=None):
    renames = RENAMES if renames is None else renames
    headers = [h for _, _, h in structs]
    names = [s for s, _, _ in structs]
    signed, unsigned = scalar_sizes(cc, flags)
    recs = blocks(dump(cc, flags, headers, names))
    # the names that are neither scalars nor records: enums, probed
    unknown = set()
    for r in recs.values():
        for _, _, typ, _ in r[1]:
            b, _ = split_array(typ)
            if "*" in typ or "<" in typ or "(" in typ or typ.startswith("union "):
                continue
            if b not in signed and b not in unsigned and b not in recs:
                unknown.add(b)
    enums = enum_probe(cc, flags, headers, names, unknown) if unknown else {}
    fl = Flattener(recs, signed, unsigned, enums)
    result = []
    for sname, stem, header in structs:
        if sname not in recs:
            raise LayoutError("no layout for %s" % sname)
        size = recs[sname][0]
        leaves = fl.leaves(sname)
        result.append((sname, stem, header, size, leaves, tag_of(size, leaves, renames.get(sname)), base.get(sname, 0)))
    return result


def header_text(result):
    out = ["/* Generated by tools/gen-layout-tags.py: do not edit. tools/check-layout-tags.py fails",
           " * when this file differs from what the generator writes.",
           " *",
           " * Built on tentative owner decisions (2026-12-07); to be compared with the",
           " * owner's final answers.",
           " *",
           " * The layout tags of the structs the journal saves as bytes (spec/journal.md",
           " * 9.5): a sparse snapshot carries its struct's tag and size and is refused",
           " * (GZ_ERR_VERSION) on either mismatch. A whole snapshot carries no tag: it is",
           " * read as having the base tag. Every leaf is asserted below, so a compiler or",
           " * platform whose layout differs fails to build, never at a person's start. */",
           "#ifndef GAZPACHO_LAYOUT_TAGS_H",
           "#define GAZPACHO_LAYOUT_TAGS_H",
           "",
           "#include <stddef.h>",
           "#include <stdint.h>"]
    for _, _, header, _, _, _, _ in result:
        out.append('#include "%s"' % header)
    for sname, stem, _, size, leaves, tag, base in result:
        out += ["", "/* %s: %d bytes, %d leaves */" % (sname, size, sum(1 for x in leaves if x[3] != "r")),
                "#define GZ_LAYOUT_%s UINT64_C(0x%016x)" % (stem, tag),
                "#define GZ_LAYOUT_%s_BASE UINT64_C(0x%016x)" % (stem, base),
                "#define GZ_LAYOUT_%s_SIZE %du" % (stem, size),
                "_Static_assert(sizeof(%s) == %d, \"%s: the layout the tag names\");" % (sname, size, sname)]
        for off, esz, n, cls, arrays, cpath, total in leaves:
            out.append("_Static_assert(offsetof(%s, %s) == %d && sizeof(((%s *)0)->%s) == %d, \"%s\");"
                       % (sname, cpath, off, sname, cpath, total, cpath))
            if cls == "r":
                out.append("_Static_assert(sizeof(((%s *)0)->%s[0]) == %d, \"%s's stride\");"
                           % (sname, cpath, esz, cpath))
    out += ["", "#endif", ""]
    return "\n".join(out)


def default_flags():
    flags = ["-I" + d for d in sorted(glob.glob(os.path.join(ROOT, "core", "*", "include")))]
    for b in sorted(glob.glob(os.path.join(ROOT, "build*", "_deps", "secp256k1-zkp-src", "include"))):
        flags.append("-I" + b)
        break
    return flags


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cc", default=os.environ.get("GZ_LAYOUT_CC", "clang"))
    ap.add_argument("-I", dest="inc", action="append", default=[])
    ap.add_argument("--out", default=os.path.join(ROOT, OUT))
    ap.add_argument("--print-tags", action="store_true")
    a = ap.parse_args()
    flags = default_flags() + ["-I" + d for d in a.inc]
    try:
        result = generate(a.cc, flags)
    except (LayoutError, subprocess.CalledProcessError) as e:
        print("gen-layout-tags: %s" % e, file=sys.stderr)
        return 1
    if a.print_tags:
        for sname, stem, _, size, _, tag, base in result:
            print("%s %s size=%d tag=%016x base=%016x" % (stem, sname, size, tag, base))
        return 0
    with open(a.out, "w") as fh:
        fh.write(header_text(result))
    return 0


if __name__ == "__main__":
    sys.exit(main())
