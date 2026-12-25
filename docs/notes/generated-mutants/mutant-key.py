#!/usr/bin/env python3
"""The baseline key proposed in docs/notes/generated-mutants.md section 4
(D-mutgen-1, revised as D-mutgen-8), computed over every mutant the two
generators make, and its collisions counted. A record of the note's numbers,
not a gate: nothing runs it, and it runs no test.

    mutant-key.py REPO [JOURNAL_RESULTS LOBBY_RESULTS...]

REPO is a checkout (the note used the nightly's commit, 89e2fb8c). With the
nightly's results.txt files the old key's survivor-and-killed pairs are
counted too.

The key of a mutant:
    file | function | context | operator | ordinal | occurrence
  file      the mutated file's path in the repository;
  function  the enclosing function's name ("" at file scope);
  context   the first 16 hex digits of the SHA-256 of the mutated line and
            the two code lines before and after it (code lines as the
            generator counts them: no comment, blank or # lines), each with
            its white space collapsed;
  operator  the generator's operator (journal: the substitution, "const+1"
            or "delete"; lobby: its own label without the column), with the
            first 16 hex digits of the SHA-256 of the mutated line's text,
            white space collapsed;
  ordinal   which match of that operator on the line (0, 1, ...);
  occurrence  the n-th mutant, in file order, with the same five fields
            before it (0 for almost all).
The lobby's named mutants are keyed by file, "named" and their label.
"""
import collections
import hashlib
import os
import re
import sys
import types


def h16(s):
    return hashlib.sha256(s.encode()).hexdigest()[:16]


def norm(s):
    return " ".join(s.split())


FUNC = re.compile(r"^[A-Za-z_][\w \*]*?\b([A-Za-z_]\w*)\s*\(")


def functions(lines):
    """The enclosing function's name per line: the last line at column 0 that
    opens a definition (a name and '(' not ending in ';')."""
    out, cur = [], ""
    for line in lines:
        if line and not line[0].isspace() and line[0] not in "{}#/*":
            m = FUNC.match(line)
            if m and not line.rstrip().endswith(";"):
                cur = m.group(1)
        out.append(cur)
    return out


def load(path, argv):
    """The generator's definitions, without running it (lobby-mutate.py calls
    main() at its end, unguarded: that call is left out)."""
    saved = sys.argv
    sys.argv = argv
    src = open(path).read()
    src = re.sub(r"\nmain\(\)\s*$", "\n", src)
    mod = types.ModuleType(os.path.basename(path)[:-3].replace("-", "_"))
    mod.__file__ = path
    exec(compile(src, path, "exec"), mod.__dict__)
    sys.argv = saved
    return mod


def keyed(file, text, items, code_idx):
    """items: (line index, operator label, mutated line) in the generator's
    order. Returns (old key, new key without occurrence) per mutant."""
    lines = text.split("\n")
    fn = functions(lines)
    pos = {i: k for k, i in enumerate(code_idx)}
    out, per_line = [], collections.Counter()
    for i, op, new in items:
        if i < 0:
            out.append(((file, "named", op), (file, "named", op, "", 0)))
            continue
        k = pos[i]
        ctx = [norm(lines[j]) for j in code_idx[max(0, k - 2):k + 3]]
        ordinal = per_line[(i, op)]
        per_line[(i, op)] += 1
        old = (file, fn[i], norm(lines[i]), norm(new), op)
        out.append((old, (file, fn[i], h16("\n".join(ctx)), op + ":" + h16(norm(new)), ordinal)))
    return out


def journal(repo):
    mut = load(os.path.join(repo, "tests/journal/mutate.py"), ["mutate.py", repo, repo, repo])
    text = open(os.path.join(repo, "ports/storage/journal.c")).read()
    labels = [p + " -> " + r for p, r in mut.SUBS]
    items = []
    # The generator's own order; the operator is recovered as it yields.
    lines = text.split("\n")
    for i in mut.code_lines(text):
        code = lines[i].split("/*")[0]
        for (pat, rep), lab in zip(mut.SUBS, labels):
            for _ in re.finditer(pat, code):
                items.append([i, lab])
        for _ in re.finditer(r"(?<![\w.])(0x[0-9a-fA-F]+|\d+)(u|ull|ULL)?(?![\w.])", code):
            items.append([i, "const+1"])
        if code.strip().endswith(";") and not mut.DECL.match(code):
            items.append([i, "delete"])
    gen = list(mut.mutants(text))
    assert len(gen) == len(items) and all(a[0] == b[0] for a, b in zip(gen, items))
    return keyed("ports/storage/journal.c", text,
                 [(i, lab, new) for (i, lab), (_, new) in zip(items, gen)], mut.code_lines(text))


def lobby(repo):
    mut = load(os.path.join(repo, "tools/lobby-mutate.py"), ["lobby-mutate.py", repo, "", "", repo])
    out = []
    named = list(mut.named_mutants(None))
    for name in mut.FILES:
        text = open(os.path.join(repo, "core/lobby", name)).read()
        code_idx = [i for i, _ in mut.code_lines(text)]
        items = [(i, re.sub(r" @\d+$", "", what), new or "(deleted)")
                 for _, i, what, new in mut.mutants(name, text)]
        items += [(-1, what, "") for n, _, what, _ in named if n == name]
        out += keyed("core/lobby/" + name, text, items, code_idx)
    return out


def collisions(keys):
    c = collections.Counter(keys)
    shared = {k: n for k, n in c.items() if n > 1}
    return len(shared), sum(shared.values())


def with_occurrence(keys):
    seen, out = collections.Counter(), []
    for k in keys:
        out.append(k + (seen[k],))
        seen[k] += 1
    return out


def main():
    repo = sys.argv[1]
    for name, got in (("journal", journal(repo)), ("lobby", lobby(repo))):
        old = [o for o, _ in got]
        new = [n for _, n in got]
        full = with_occurrence(new)
        print("%s: %d mutants" % (name, len(got)))
        print("  old key (file, function, line before and after, operator): %d keys shared by %d mutants"
              % collisions(old))
        print("  new key without the occurrence index: %d keys shared by %d mutants" % collisions(new))
        print("  new key: %d keys shared by %d mutants; %d distinct" % (collisions(full) + (len(set(full)),)))
        if name == "journal" and len(sys.argv) > 2:
            verdict = {}
            text = open(sys.argv[2]).read().split("\n")
            for k in range(0, len(text) - 1, 2):
                m = re.match(r"(\d{4}) line \d+: (.*)", text[k])
                if m:
                    verdict[int(m.group(1))] = m.group(2)
            groups = collections.defaultdict(set)
            for n, o in enumerate(old):
                v = verdict.get(n, "")
                groups[o].add("S" if v == "SURVIVED" else "K" if v.startswith("killed") else "-")
            print("  old keys pairing a survivor with a killed twin: %d" %
                  sum(1 for g in groups.values() if {"S", "K"} <= g))


if __name__ == "__main__":
    main()
