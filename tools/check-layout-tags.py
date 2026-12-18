#!/usr/bin/env python3
"""The layout tags stay true (spec/journal.md 9.4; docs/design-2026-12/
JOURNAL-STEP1.md 3, D-jstep1-3 to D-jstep1-5).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

1. The committed core/gazpacho/include/gazpacho/layout_tags.h is exactly what
   tools/gen-layout-tags.py writes now. A struct change that moves, resizes or
   adds a leaf changes the generated header, so it fails here until the header
   is generated again (which changes the tag).
2. With --base-ref REF (CI: the pull request's base, or main): a tag that
   differs from REF's is refused unless the same tree
   - holds a decoder for the old tag: a source line under core/ marked
     `LAYOUT-DECODER 0x<old tag>`, and a test under tests/ marked
     `LAYOUT-DECODER-TEST 0x<old tag>` (its round trip; when the old tag is the
     base tag, also on a journal of whole records); or
   - is labelled `layout-break` (GZ_LAYOUT_BREAK=1, set by CI from the pull
     request's label), with an owner decision that accepts "older journals
     stop with version_mismatch until a migration exists".
   A base tag (GZ_LAYOUT_*_BASE) never changes.

usage: tools/check-layout-tags.py [--base-ref REF] [--cc CC] [-I DIR]...
"""
import argparse
import importlib.util
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = "core/gazpacho/include/gazpacho/layout_tags.h"
TAG = re.compile(r"#define GZ_LAYOUT_([A-Z0-9]+(?:_BASE)?) UINT64_C\(0x([0-9a-f]{16})\)")


def load_gen():
    spec = importlib.util.spec_from_file_location("gen_layout_tags", os.path.join(ROOT, "tools", "gen-layout-tags.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def tags(text):
    return {k: int(v, 16) for k, v in TAG.findall(text)}


def markers(root, word, dirs):
    found = set()
    pat = re.compile(r"\b%s 0x([0-9a-f]{16})\b" % re.escape(word))
    for d in dirs:
        for dirpath, _, files in os.walk(os.path.join(root, d)):
            for f in files:
                if not f.endswith((".c", ".h", ".py")):
                    continue
                try:
                    with open(os.path.join(dirpath, f), errors="replace") as fh:
                        found.update(int(x, 16) for x in pat.findall(fh.read()))
                except OSError:
                    pass
    return found


def judge(committed, generated, base_text, decoders, decoder_tests, layout_break):
    """The failures, as lines (empty: the check passes)."""
    fails = []
    if committed != generated:
        fails.append("%s differs from what tools/gen-layout-tags.py writes: a struct the journal saves as bytes "
                     "changed; generate the header again (its tag changes) and see --base-ref's rule" % HEADER)
    if base_text is None:
        return fails
    now, then = tags(generated), tags(base_text)
    for name, old in sorted(then.items()):
        new = now.get(name)
        if name.endswith("_BASE"):
            if new != old:
                fails.append("GZ_LAYOUT_%s changed (%016x to %s): a base tag never changes" %
                             (name, old, "none" if new is None else "%016x" % new))
            continue
        if new == old:
            continue
        if old in decoders and old in decoder_tests:
            continue
        if layout_break:
            print("check-layout-tags: GZ_LAYOUT_%s %016x -> %016x accepted by the layout-break label "
                  "(older journals stop with version_mismatch until a migration exists)" % (name, old, new or 0))
            continue
        fails.append("GZ_LAYOUT_%s changed (%016x to %s): add a decoder of the old layout (LAYOUT-DECODER 0x%016x "
                     "under core/, with its round-trip test LAYOUT-DECODER-TEST 0x%016x under tests/), or label "
                     "the pull request layout-break with a linked owner decision"
                     % (name, old, "none" if new is None else "%016x" % new, old, old))
    return fails


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-ref")
    ap.add_argument("--cc", default=os.environ.get("GZ_LAYOUT_CC", "clang"))
    ap.add_argument("-I", dest="inc", action="append", default=[])
    a = ap.parse_args()
    gen = load_gen()
    flags = gen.default_flags() + ["-I" + d for d in a.inc]
    try:
        generated = gen.header_text(gen.generate(a.cc, flags))
    except (gen.LayoutError, subprocess.CalledProcessError) as e:
        print("check-layout-tags: the generator failed: %s" % e, file=sys.stderr)
        return 1
    with open(os.path.join(ROOT, HEADER)) as fh:
        committed = fh.read()
    base_text = None
    if a.base_ref:
        r = subprocess.run(["git", "-C", ROOT, "show", "%s:%s" % (a.base_ref, HEADER)], capture_output=True, text=True)
        base_text = r.stdout if r.returncode == 0 else ""   # no header there yet: nothing to compare
    fails = judge(committed, generated, base_text, markers(ROOT, "LAYOUT-DECODER", ["core"]),
                  markers(ROOT, "LAYOUT-DECODER-TEST", ["tests"]), os.environ.get("GZ_LAYOUT_BREAK") == "1")
    for f in fails:
        print("check-layout-tags: FAIL %s" % f)
    if not fails:
        print("check-layout-tags: ok (%s)" % ", ".join("%s=%016x" % kv for kv in sorted(tags(generated).items())))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
