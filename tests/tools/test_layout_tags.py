#!/usr/bin/env python3
"""T1.6's tag and build parts (docs/design-2026-12/JOURNAL-STEP1.md 5;
spec/journal.md 9.4): tools/gen-layout-tags.py and tools/check-layout-tags.py
on copies of the payment engine's header, nothing built.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

- The committed header is what the generator writes (the check passes).
- Unchanged where the bytes mean the same: a member of gz_pay_persist_t
  renamed with its RENAMES entry, and a uint64_t member spelt unsigned long
  long, leave the tag equal.
- Changed where they do not: a member moved (same size) changes the tag; two
  members of one type and size swapped change it (review B of #315, M2); a
  rename without its RENAMES entry changes it (fail closed); the
  check then fails, and passes only with an old-tag decoder (and its test) or
  the layout-break label. A base tag never changes.
- Build: a copy of the header with one leaf's offsetof assert off by 8 fails
  to compile; the header itself compiles.

usage: test_layout_tags.py [-I DIR]...   (the secp256k1-zkp headers' folder)
"""
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PAY_H = os.path.join(ROOT, "core", "payment", "include", "gazpacho", "payment.h")
TAGS_H = os.path.join(ROOT, "core", "gazpacho", "include", "gazpacho", "layout_tags.h")
fails = []
count = 0


def check(cond, what):
    global count
    count += 1
    if not cond:
        fails.append(what)
        print("FAIL %s" % what)


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


gen = load("gen_layout_tags", os.path.join(ROOT, "tools", "gen-layout-tags.py"))
chk = load("check_layout_tags", os.path.join(ROOT, "tools", "check-layout-tags.py"))
CC = os.environ.get("GZ_LAYOUT_CC", "clang")


def flags(extra):
    inc = []
    i = 1
    while i < len(sys.argv):
        if sys.argv[i] == "-I" and i + 1 < len(sys.argv):
            inc.append(sys.argv[i + 1])
            i += 2
        elif sys.argv[i].startswith("-I"):
            inc.append(sys.argv[i][2:])
            i += 1
        else:
            i += 1
    base = ["-I" + d for d in sorted(__import__("glob").glob(os.path.join(ROOT, "core", "*", "include")))]
    return ["-I" + d for d in extra] + base + ["-I" + d for d in inc]


def with_payment_h(edit, renames=None):
    """The generator's result with payment.h edited (a copy, first on the path)."""
    with open(PAY_H) as fh:
        text = fh.read()
    new = edit(text)
    assert new != text, "the edit changed nothing"
    d = tempfile.mkdtemp()
    try:
        os.makedirs(os.path.join(d, "gazpacho"))
        with open(os.path.join(d, "gazpacho", "payment.h"), "w") as fh:
            fh.write(new)
        return gen.generate(CC, flags([d]), renames=renames)
    finally:
        shutil.rmtree(d)


def tag(result, stem):
    return [r for r in result if r[1] == stem][0][5]


def struct_body(text):
    end = text.index("} gz_pay_persist_t;")
    start = text.rindex("typedef struct {", 0, end)
    return start, end


def in_struct(text, old, new):
    s, e = struct_body(text)
    body = text[s:e]
    assert old in body, old
    return text[:s] + body.replace(old, new, 1) + text[e:]


def main():
    now = gen.generate(CC, flags([]))
    with open(TAGS_H) as fh:
        committed = fh.read()
    check(gen.header_text(now) == committed, "the committed layout_tags.h is what the generator writes")
    check(chk.judge(committed, gen.header_text(now), committed, set(), set(), False) == [],
          "the check passes on the tree as it is")
    pay = tag(now, "PAY")
    check(pay == chk.tags(committed)["PAY"], "the PAY tag is the committed one")

    # unchanged where the bytes mean the same
    ren = lambda t: in_struct(t, "    uint64_t seq;", "    uint64_t batch_seq;")  # noqa: E731
    renamed = with_payment_h(ren, {"gz_pay_persist_t": {"batch_seq": "seq"}, "gz_che_persist_t": {}})
    check(tag(renamed, "PAY") == pay, "a member renamed (seq to batch_seq) with its RENAMES entry: the tag is equal")
    check(tag(with_payment_h(ren), "PAY") != pay, "a member renamed without a RENAMES entry: the tag changes")
    respelt = with_payment_h(lambda t: in_struct(t, "    uint64_t seq;", "    unsigned long long seq;"))
    check(tag(respelt, "PAY") == pay, "uint64_t spelt unsigned long long: the tag is equal")
    check(tag(renamed, "CHE") == tag(now, "CHE"), "the channel's tag does not move with the payment header")

    # changed where they do not: seq moved after instance (the same size, 129,272 bytes)
    def move(t):
        line = re.search(r"\n    uint64_t seq;[^\n]*\n", t).group(0)
        t = in_struct(t, line, "\n")
        return in_struct(t, "    uint8_t instance[32];", "    uint8_t instance[32];\n    uint64_t seq;")
    # two members of one type and size swapped (h22_stale and h22_behind, uint8_t each): no offset, size or
    # class changes, only which member sits where
    def swap(t):
        t = in_struct(t, "    uint8_t h22_stale;", "    uint8_t h22_SWAP;")
        t = in_struct(t, "    uint8_t h22_behind;", "    uint8_t h22_stale;")
        return in_struct(t, "    uint8_t h22_SWAP;", "    uint8_t h22_behind;")
    swapped = with_payment_h(swap)
    check([r for r in swapped if r[1] == "PAY"][0][3] == [r for r in now if r[1] == "PAY"][0][3],
          "the swapped struct has the same size")
    check(tag(swapped, "PAY") != pay, "two members of one type and size swapped: the tag changes")
    moved = with_payment_h(move)
    msize = [r for r in moved if r[1] == "PAY"][0][3]
    check(msize == [r for r in now if r[1] == "PAY"][0][3], "the moved struct has the same size")
    check(tag(moved, "PAY") != pay, "a member moved at the same size: the tag changes")
    mtext = gen.header_text(moved)
    # the header not generated again: the check fails
    check(chk.judge(committed, mtext, None, set(), set(), False) != [],
          "the struct moved and the header not generated again: the check fails")
    # generated again: refused against the base unless a decoder of the old tag or the label
    check(chk.judge(mtext, mtext, committed, set(), set(), False) != [],
          "a tag change with no decoder and no label: the check fails")
    check(chk.judge(mtext, mtext, committed, {pay}, set(), False) != [],
          "a decoder without its round-trip test is not enough")
    check(chk.judge(mtext, mtext, committed, {pay}, {pay}, False) == [],
          "a decoder of the old tag with its test: the check passes")
    check(chk.judge(mtext, mtext, committed, set(), set(), True) == [],
          "the layout-break label: the check passes")
    # a base tag never changes, label or not
    broken = re.sub(r"(#define GZ_LAYOUT_PAY_BASE UINT64_C\(0x)[0-9a-f]{16}", r"\g<1>0000000000000001", mtext)
    check(chk.judge(broken, broken, committed, {pay}, {pay}, True) != [], "a base tag changed: the check fails")

    # build: one leaf's offsetof assert off by 8 fails to compile
    m = re.search(r"offsetof\(gz_pay_persist_t, seq\) == (\d+)", committed)
    check(m is not None, "the header asserts seq's offset")
    d = tempfile.mkdtemp()
    try:
        os.makedirs(os.path.join(d, "gazpacho"))
        src = os.path.join(d, "t.c")
        with open(src, "w") as fh:
            fh.write('#include "gazpacho/layout_tags.h"\nint gz_layout_probe;\n')

        def compiles(extra):
            r = subprocess.run([CC, "-std=c11", "-pedantic", "-Werror", "-fsyntax-only"] + flags(extra) + [src],
                               capture_output=True, text=True)
            return r.returncode == 0
        check(compiles([]), "the committed header compiles")
        off = committed.replace(m.group(0), "offsetof(gz_pay_persist_t, seq) == %d" % (int(m.group(1)) + 8))
        with open(os.path.join(d, "gazpacho", "layout_tags.h"), "w") as fh:
            fh.write(off)
        check(not compiles([d]), "a leaf's offsetof assert off by 8: the build fails")
    finally:
        shutil.rmtree(d)

    print("RESULT: %s (%d checks)" % ("FAIL" if fails else "PASS", count))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
