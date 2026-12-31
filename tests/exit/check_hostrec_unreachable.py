#!/usr/bin/env python3
"""The host's design-2 recovery is reached by test builds only (MT-86; docs/design-2026-12/HOST-RECOVERY.md section 5,
part 2).

usage: check_hostrec_unreachable.py [REPO]

Fails when product code names the engine's calls (gz_xhr_*, gz_chhp_*, gz_tdl_*, the node's gz_node_rec_* and the
channel part's gz_chp_rec_*, or their headers) outside the files that are the engine and outside a region only a test
build compiles: `#ifdef GZ_TEST_KINDS` (or GZP_TEST_BUILD) up to its `#endif`, or the `#else` side of `#ifndef
GZ_TEST_KINDS`. It also fails when a release node would not refuse the engine's memory and its records (core/node/
recslot.c). Part 6 removes this with MT-86.
"""
import os
import re
import sys

DIRS = ("core", "program", "ports", "wallet", "signer")
OWN = {"core/exit/exit_hostrec.c", "core/exit/include/gazpacho/exit_hostrec.h",
       "core/exit/exit_tdl.c", "core/exit/include/gazpacho/exit_tdl.h",
       "core/channel/chan_hostpub.c", "core/channel/include/gazpacho/channel_hostpub.h"}
CALLS = re.compile(r"\bgz_(?:xhr|chhp|tdl|chp_rec|node_rec)_\w+|\b(?:exit_hostrec|exit_tdl|channel_hostpub)\.h")
# what a release build may name: the size it is asked for (0), and the header of the records' numbers
ALLOWED = re.compile(r"\bsize_t gz_node_rec_size\(void\)")
TEST = re.compile(r"\b(?:GZ_TEST_KINDS|GZP_TEST_BUILD)\b")
REFUSES = ("gz_status_t gz_rec_init(gz_node_t *c) { return c->cfg.rec_mem ? GZ_ERR_ARGUMENT : GZ_OK; }",
           "return GZ_ERR_VERSION;")


def code(text):
    """`text` without comments, its line numbers kept."""
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)


def only_test(cond, word):
    """Is this branch compiled by a test build alone? `cond` names only test macros, joined by ||, none negated."""
    if word == "ifdef":
        return bool(TEST.fullmatch(cond.strip()))
    if word == "if":
        parts = [p.strip() for p in cond.split("||")]
        return all(re.fullmatch(r"defined\s*\(?\s*(?:GZ_TEST_KINDS|GZP_TEST_BUILD)\s*\)?", p) for p in parts)
    return False


def released(text):
    """(line number, line) of every line a release build may compile."""
    stack = []                                             # per open #if: [test only now, test only after its #else]
    for i, line in enumerate(code(text).split("\n"), 1):
        m = re.match(r"[ \t]*#[ \t]*(ifdef|ifndef|if|elif|else|endif)\b(.*)", line)
        if m:
            word, cond = m.group(1), m.group(2)
            if word in ("ifdef", "if", "ifndef"):
                stack.append([only_test(cond, word), word == "ifndef" and cond.strip() == "GZ_TEST_KINDS"])
            elif word == "elif" and stack:
                stack[-1] = [False, False]
            elif word == "else" and stack:
                stack[-1] = [stack[-1][1], False]
            elif word == "endif" and stack:
                stack.pop()
            continue
        if not any(s[0] for s in stack):
            yield i, line


def findings(root):
    out, seen = [], set()
    for top in DIRS:
        for d, sub, names in os.walk(os.path.join(root, top)):
            sub[:] = [s for s in sub if s != "tests"]
            for n in sorted(names):
                if not n.endswith((".c", ".h", ".cc", ".cpp", ".inc")):
                    continue
                rel = os.path.relpath(os.path.join(d, n), root).replace(os.sep, "/")
                if rel in OWN:
                    seen.add(rel)
                    continue
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    text = f.read()
                if CALLS.search(text):
                    out += ["%s:%d: %s" % (rel, i, line.strip()) for i, line in released(text)
                            if CALLS.search(ALLOWED.sub("", line))]
    out += ["%s is not there" % p for p in sorted(OWN - seen)]
    try:
        with open(os.path.join(root, "core", "node", "recslot.c"), encoding="utf-8") as f:
            rel = "\n".join(line for _, line in released(f.read()))
        out += ["core/node/recslot.c: a release node does not say `%s`" % w for w in REFUSES if w not in rel]
    except OSError as e:
        out.append(str(e))
    return out


def self_test():
    """The reader tells a test region from a release one."""
    def lines(t):
        return [x.strip() for _, x in released(t) if x.strip()]
    assert lines("a\n#ifdef GZ_TEST_KINDS\nb\n#else\nc\n#endif\nd") == ["a", "c", "d"]
    assert lines("#ifndef GZ_TEST_KINDS\na\n#else\nb\n#if X\nc\n#endif\n#endif") == ["a"]
    assert lines("#if defined(GZ_TEST_KINDS) || defined(GZP_TEST_BUILD)\na\n#endif") == []
    assert lines("#if defined(GZ_TEST_KINDS) || defined(X)\na\n#endif") == ["a"]
    assert lines("#if !defined(GZ_TEST_KINDS)\na\n#endif") == ["a"]
    assert lines("#ifdef X\na\n#elif defined(GZ_TEST_KINDS)\nb\n#endif /* gz_xhr_ */") == ["a", "b"]


def main():
    self_test()
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    bad = findings(root)
    for b in bad:
        print(b)
    print("FAIL: %d" % len(bad) if bad else "PASS: only test builds reach the host's recovery")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
