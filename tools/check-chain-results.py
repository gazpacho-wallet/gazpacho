#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Every caller handles every chain result code (D-chainwire-1).

The result codes are read from the enum gz_chain_result in
ports/chain/include/gazpacho/chain.h. Two rules, over the C sources outside
test folders:

  1. A switch with a case label naming a result code is a switch over chain
     results. It must name EVERY code of the enum with a case label of its own;
     a default may follow, but it never stands in for a code. So a code added
     to the enum fails this check until every such switch says what it does
     with it.
  2. In the callers (program/, ports/api/, tools/, wallet/, the chain worker
     ports/chain/watch.c and the tool ports/chain/tools/), a function that
     compares a value with GZ_CHAIN_NOT_FOUND must also name
     GZ_CHAIN_NEEDS_OTHER_SOURCE in its code (comments do not count): a source
     that no longer has the data is never taken for "not found" by a test
     written before the code existed.

usage: check-chain-results.py [--root DIR] [--selftest]
Exit 0 when clean, 1 with one line per finding."""
import os
import re
import sys

CALLER_PREFIXES = ("program/", "ports/api/", "tools/", "wallet/", "ports/chain/watch.c", "ports/chain/tools/")
SKIP_PARTS = ("/tests/", "/test/", "/third_party/", "/fake/", "build")


def strip_comments(src):
    """C source without comments or string contents, newlines kept."""
    out, i, n = [], 0, len(src)
    while i < n:
        c = src[i]
        if src.startswith("/*", i):
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(ch if ch == "\n" else " " for ch in src[i:j]))
            i = j
        elif src.startswith("//", i):
            j = src.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and src[j] != c:
                j += 2 if src[j] == "\\" else 1
            out.append(c + " " * max(0, min(j, n) - i - 1) + (c if j < n else ""))
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def enum_codes(header_text):
    m = re.search(r"typedef enum gz_chain_result \{(.*?)\} gz_chain_result;", strip_comments(header_text), re.S)
    if not m:
        return []
    return re.findall(r"\b(GZ_CHAIN_[A-Z_]+)\s*=", m.group(1))


def block_at(text, open_brace):
    """The index one past the brace matching text[open_brace] == '{'."""
    depth = 0
    for k in range(open_brace, len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return k + 1
    return len(text)


def switches(text):
    for m in re.finditer(r"\bswitch\s*\(", text):
        depth, k = 1, m.end()
        while k < len(text) and depth:
            depth += {"(": 1, ")": -1}.get(text[k], 0)
            k += 1
        b = text.find("{", k)
        if b < 0:
            continue
        yield m.start(), text[b:block_at(text, b)]


def own_cases(body):
    """Case labels of this switch, not of switches nested in it."""
    labels, depth, k = [], 0, 0
    for m in re.finditer(r"[{}]|\bcase\s+([A-Z_0-9]+)\s*:", body):
        if m.group(0) == "{":
            depth += 1
        elif m.group(0) == "}":
            depth -= 1
        elif depth == 1:
            labels.append(m.group(1))
        k = m.end()
    return labels


def functions(text):
    """(start, body) of every top-level brace block that follows a ')' (a function body)."""
    k, depth = 0, 0
    n = len(text)
    while k < n:
        c = text[k]
        if c == "{" and depth == 0:
            before = text[:k].rstrip()
            end = block_at(text, k)
            if before.endswith(")"):
                yield k, text[k:end]
            k = end
            continue
        k += 1


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


def check_text(rel, raw, codes, caller):
    text = strip_comments(raw)
    found = []
    codeset = set(codes)
    for pos, body in switches(text):
        labels = own_cases(body)
        if not any(l in codeset for l in labels):
            continue
        missing = [c for c in codes if c not in labels]
        if missing:
            found.append("%s:%d: a switch over chain results does not name %s" %
                         (rel, line_of(text, pos), ", ".join(missing)))
    if caller:
        for pos, body in functions(text):
            if re.search(r"[!=]=\s*GZ_CHAIN_NOT_FOUND\b|\bGZ_CHAIN_NOT_FOUND\s*[!=]=", body) and \
                    "GZ_CHAIN_NEEDS_OTHER_SOURCE" not in body:
                found.append("%s:%d: compares with GZ_CHAIN_NOT_FOUND but never names GZ_CHAIN_NEEDS_OTHER_SOURCE" %
                             (rel, line_of(text, pos)))
    return found


def scan(root):
    with open(os.path.join(root, "ports/chain/include/gazpacho/chain.h")) as f:
        codes = enum_codes(f.read())
    if "GZ_CHAIN_NEEDS_OTHER_SOURCE" not in codes:
        return ["ports/chain/include/gazpacho/chain.h: GZ_CHAIN_NEEDS_OTHER_SOURCE is not in the enum"], 0
    found, files = [], 0
    for top in ("program", "ports", "tools", "wallet", "core", "signer"):
        for d, dirs, names in os.walk(os.path.join(root, top)):
            dirs.sort()
            for name in sorted(names):
                if not name.endswith(".c"):
                    continue
                rel = os.path.relpath(os.path.join(d, name), root).replace(os.sep, "/")
                if any(p in "/" + rel for p in SKIP_PARTS):
                    continue
                with open(os.path.join(d, name), errors="replace") as f:
                    raw = f.read()
                files += 1
                found += check_text(rel, raw, codes, rel.startswith(CALLER_PREFIXES))
    return found, files


def selftest():
    codes = ["GZ_CHAIN_OK", "GZ_CHAIN_NOT_FOUND", "GZ_CHAIN_NEEDS_OTHER_SOURCE"]
    hdr = "typedef enum gz_chain_result {\n GZ_CHAIN_OK = 0, /* a */\n GZ_CHAIN_NOT_FOUND = 1,\n" \
          " GZ_CHAIN_NEEDS_OTHER_SOURCE = 16\n} gz_chain_result;\n"
    assert enum_codes(hdr) == codes, enum_codes(hdr)
    cases = [
        # (source, caller, findings expected)
        ("int f(int r) { switch (r) { case GZ_CHAIN_OK: return 1; case GZ_CHAIN_NOT_FOUND: return 2; "
         "default: return 3; } }", False, 1),                                   # a code taken by default
        ("int f(int r) { switch (r) { case GZ_CHAIN_OK: case GZ_CHAIN_NOT_FOUND: "
         "case GZ_CHAIN_NEEDS_OTHER_SOURCE: return 1; default: return 0; } }", False, 0),
        ("int f(int k) { switch (k) { case KIND_A: return 1; default: return 0; } }", False, 0),  # not results
        ("int f(int r) { /* case GZ_CHAIN_OK: */ switch (r) { case 1: return 0; } return 1; }", False, 0),
        ("int f(int r) { switch (r) { case GZ_CHAIN_OK: { switch (r) { case X: break; } } "
         "case GZ_CHAIN_NOT_FOUND: case GZ_CHAIN_NEEDS_OTHER_SOURCE: break; } return 0; }", False, 0),
        ("int f(int r) { if (r == GZ_CHAIN_NOT_FOUND) return 0; return 1; }", True, 1),
        ("int f(int r) { if (r == GZ_CHAIN_NOT_FOUND) return 0; return 1; }", False, 0),   # not a caller
        ("int f(int r) { if (r == GZ_CHAIN_NOT_FOUND) return 0; /* GZ_CHAIN_NEEDS_OTHER_SOURCE */ return 1; }",
         True, 1),                                                              # a comment is not handling
        ("int f(int r) { if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE) return 2; if (GZ_CHAIN_NOT_FOUND != r) return 1; "
         "return 0; }", True, 0),
        ("static const char *s = \"switch (r) { case GZ_CHAIN_OK: }\"; int g(void) { return 0; }", False, 0),
    ]
    bad = 0
    for src, caller, want in cases:
        got = check_text("x.c", src, codes, caller)
        if len(got) != want:
            print("selftest FAIL: want %d findings, got %r for: %s" % (want, got, src))
            bad += 1
    print("selftest: %d cases, %d failed" % (len(cases), bad))
    return bad == 0


def main(argv):
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    if "--root" in argv:
        root = argv[argv.index("--root") + 1]
    if "--selftest" in argv and not selftest():
        return 1
    found, files = scan(root)
    for f in found:
        print(f)
    print("check-chain-results: %d files, %d findings" % (files, len(found)))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
