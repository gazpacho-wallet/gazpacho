#!/usr/bin/env python3
"""dectrack: a summary of the decision register, and the rows that look wrong.

    python3 -I tools/decisions/dectrack.py REGISTER [--strict]

Counts the register's rows by tag (a row with two tags counts under both;
rows with none are counted apart) and its decision IDs by prefix (the
<source> of D-<source>-<n>; each ID once, ranges D-x-3..7 expanded). Then
names the rows that look malformed:

- a column count other than the header's (the commonest count when there
  is no header);
- a row number used by more than one row (split numbers such as 2a count
  as written, so a second 2a is caught).

Split rows (2a, 2b, ... under row 2) are listed for information; they are
not findings.

Prints counts, line numbers and row numbers only, never a row's text.

Exit: 0 (also with findings, unless --strict, which exits 1 on any);
2 the register could not be read.
"""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import declib  # noqa: E402


def summarize(reg):
    rows = reg["rows"]
    by_tag = collections.Counter()
    untagged = 0
    ids = set()
    for r in rows:
        tags = set(declib.TAG.findall(r["raw"]))
        for t in tags:
            by_tag[t] += 1
        if not tags:
            untagged += 1
        ids |= declib.ids_in_text(r["raw"])
    by_prefix = collections.Counter(declib.DECISION_ID.fullmatch(i).group(1) for i in ids)
    if reg["header"] is not None:
        expect = len(reg["header"])
    else:
        counts = collections.Counter(len(r["cells"]) for r in rows)
        expect = counts.most_common(1)[0][0] if counts else 0
    wrong_cols = [(r["line"], len(r["cells"])) for r in rows if len(r["cells"]) != expect]
    seen = collections.defaultdict(list)
    split = collections.defaultdict(list)
    for r in rows:
        k = declib.row_key(r["cells"])
        if k is None:
            continue
        if k not in seen and not k.isdigit():
            split[declib.row_number(r["cells"])].append((k, r["line"]))
        seen[k].append(r["line"])

    def order(k):
        return (int(k.rstrip("abcdefghijklmnopqrstuvwxyz")), k)
    dups = sorted(((k, lines) for k, lines in seen.items() if len(lines) > 1), key=lambda kv: order(kv[0]))
    splits = sorted(split.items())
    return {"rows": len(rows), "by_tag": by_tag, "untagged": untagged, "ids": len(ids),
            "by_prefix": by_prefix, "expect": expect, "wrong_cols": wrong_cols, "dups": dups,
            "splits": splits}


def main(argv):
    args = list(argv)
    strict = "--strict" in args
    if strict:
        args.remove("--strict")
    if len(args) != 1 or args[0].startswith("-"):
        print("usage: dectrack.py REGISTER [--strict]", file=sys.stderr)
        return 2
    try:
        reg = declib.read_register(args[0])
    except (OSError, UnicodeDecodeError) as e:
        print("dectrack: " + declib.redact(str(e)), file=sys.stderr)
        return 2
    s = summarize(reg)
    print(f"rows: {s['rows']}")
    print("by tag:")
    for t in declib.TAGS:
        print(f"  [{t}] {s['by_tag'][t]}")
    print(f"  no tag {s['untagged']}")
    print(f"decision IDs: {s['ids']} in {len(s['by_prefix'])} prefixes")
    for p, n in sorted(s["by_prefix"].items(), key=lambda kv: (-kv[1], kv[0])):
        print(f"  D-{p}  {n}")
    print(f"malformed: {len(s['wrong_cols'])} rows without {s['expect']} columns, "
          f"{len(s['dups'])} row numbers used twice or more")
    for line, n in s["wrong_cols"]:
        print(f"  line {line}: {n} columns")
    for num, lines in s["dups"]:
        print(f"  row {num}: lines {', '.join(str(x) for x in lines)}")
    print(f"split rows: {len(s['splits'])} row numbers split into lettered rows")
    for num, parts in s["splits"]:
        print(f"  row {num} split into {', '.join(k for k, _ in parts)} "
              f"(lines {', '.join(str(x) for _, x in parts)})")
    return 1 if strict and (s["wrong_cols"] or s["dups"]) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
