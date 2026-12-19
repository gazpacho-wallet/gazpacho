#!/usr/bin/env python3
"""regdoc: register rows for a pull request's decisions the register lacks.

    python3 -I tools/decisions/regdoc.py PR_NUMBER REGISTER [--write]
                                         [--body-file FILE] [--today YYYY-MM-DD]

Finds the labels decgate reports missing and builds one row for each, in
the register's own column format: the column count, and the columns holding
the label, the pull request and the date, are those of the register's last
row that carries a decision label (the header's when no row does). The row
number is the largest in the register plus one; other cells say "see text".
The label cell is the decision line itself, pipes escaped and anything that
looks like a credential redacted.

A label the body only cites mid-sentence, with no line defining it, gets no
row: it is named on standard error instead, since a citation is not the
decision's text.

Prints the rows. Only with --write does it append them to the end of
REGISTER: the file's bytes are kept as they are and the new rows use its
own line ending (CRLF or LF); the whole is written to a temporary file and
renamed, and the write is refused if the file changed since it was read.
It refuses to
write a register inside a git work tree: the register is private and must
never be committed. Never writes to GitHub.

Exit: 0 done (also when nothing is missing); 2 bad input or a refused write.
"""
import collections
import datetime
import os
import re
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import declib  # noqa: E402

ISO_DATE = re.compile(r"[0-9]{4}-[0-9]{2}-[0-9]{2}")
PR_REF = re.compile(r"PR #[0-9]+")


def parse_args(argv):
    args = list(argv)
    opts = {"write": False, "body_file": None, "today": None}
    if "--write" in args:
        args.remove("--write")
        opts["write"] = True
    for name in ("--body-file", "--today"):
        if name in args:
            i = args.index(name)
            if i + 1 >= len(args):
                raise ValueError(name + " needs a value")
            opts[name[2:].replace("-", "_")] = args[i + 1]
            del args[i:i + 2]
    if len(args) != 2 or any(a.startswith("-") for a in args):
        raise ValueError("usage: regdoc.py PR_NUMBER REGISTER [--write] [--body-file FILE] [--today YYYY-MM-DD]")
    declib.check_pr(args[0])
    today = (datetime.date.fromisoformat(opts["today"]) if opts["today"]
             else datetime.datetime.now(datetime.timezone.utc).date())
    return args[0], args[1], opts["write"], opts["body_file"], today


RECENT = 20


def _mode(values):
    vals = [v for v in values if v is not None]
    if not vals:
        return None
    return collections.Counter(vals).most_common(1)[0][0]


def layout(reg):
    """-> {"ncols", "number", "label", "source", "date"} (column indexes or None).

    Each is the commonest among the register's last RECENT rows that carry a
    decision label, so one odd row does not set the format; the header's
    names are used when no row carries a label.
    """
    header = reg["header"]
    recent = [r["cells"] for r in reg["rows"]
              if any(declib.DECISION_ID.search(c) for c in r["cells"])][-RECENT:]
    if not recent and header is None:
        raise ValueError("the register has neither a header nor a labelled row to copy")
    lay = {"number": None, "label": None, "source": None, "date": None}
    if recent:
        ncols = _mode(len(c) for c in recent)
        same = [c for c in recent if len(c) == ncols]
        lay["ncols"] = ncols
        if _mode(declib.row_number(c) is not None for c in same):
            lay["number"] = 0

        def first(cells, pred, skip=None):
            for i, c in enumerate(cells):
                if i != skip and i != lay["number"] and pred(c):
                    return i
            return None
        lay["label"] = _mode(first(c, lambda x: declib.DECISION_ID.search(x)) for c in same)
        lay["source"] = _mode(first(c, lambda x: PR_REF.search(x), lay["label"]) for c in same)
        lay["date"] = _mode(first(c, lambda x: ISO_DATE.fullmatch(x), lay["label"]) for c in same)
    else:
        lay["ncols"] = len(header)
        names = [h.lower() for h in header]
        if names and names[0] == "#":
            lay["number"] = 0
        lay["label"] = names.index("decision") if "decision" in names else (1 if len(names) > 1 else 0)
        lay["source"] = names.index("written in") if "written in" in names else None
        lay["date"] = names.index("date") if "date" in names else None
    if lay["label"] is None or lay["label"] >= lay["ncols"]:
        lay["label"] = 1 if lay["ncols"] > 1 else 0
    return lay


def label_cell(text):
    t = text.strip()
    t = re.sub(r"^([-*+]|[0-9]+\.)\s+", "", t)
    if len(t) >= 2 and t.startswith("`") and t.endswith("`"):
        t = t[1:-1]
    t = declib.redact(t)
    return re.sub(r"(?<!\\)\|", r"\\|", t)


def build_rows(reg, missing, pr, today):
    lay = layout(reg)
    nums = [declib.row_number(r["cells"]) for r in reg["rows"]]
    nxt = max([n for n in nums if n is not None], default=0) + 1
    out = []
    for d in missing:
        cells = ["see text"] * lay["ncols"]
        if lay["number"] is not None:
            cells[lay["number"]] = str(nxt)
            nxt += 1
        if lay["source"] is not None:
            cells[lay["source"]] = f"PR #{pr}"
        if lay["date"] is not None:
            cells[lay["date"]] = today.isoformat()
        cells[lay["label"]] = label_cell(d["text"])
        out.append("| " + " | ".join(cells) + " |")
    return out


def inside_git(path):
    d = os.path.dirname(os.path.realpath(path))
    while True:
        if os.path.exists(os.path.join(d, ".git")):
            return True
        up = os.path.dirname(d)
        if up == d:
            return False
        d = up


def append(path, reg, rows):
    """Append rows after the register's bytes, which are kept unchanged."""
    raw, eol = reg["raw"], reg["eol"]
    with open(path, "rb") as f:
        if f.read() != raw:
            raise OSError("the register changed since it was read; run regdoc again")
    if raw and not raw.endswith((b"\n", b"\r")):
        raw += eol.encode()
    new = raw + "".join(r + eol for r in rows).encode("utf-8")
    d = os.path.dirname(os.path.realpath(path))
    fd, tmp = tempfile.mkstemp(dir=d, prefix=".regdoc-")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(new)
            f.flush()
            os.fsync(f.fileno())
        os.chmod(tmp, os.stat(path).st_mode & 0o7777)
        os.replace(tmp, os.path.realpath(path))
    except BaseException:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise


def main(argv):
    try:
        pr, register, write, body_file, today = parse_args(argv)
        reg = declib.read_register(register)
        body = declib.load_body(pr, body_file)
        labelled, _ = declib.decisions_in_body(body)
        known = declib.register_ids(reg)
        missing = [d for d in labelled if d["label"] not in known and d["defined"]]
        cited_only = [d for d in labelled if d["label"] not in known and not d["defined"]]
        rows = build_rows(reg, missing, pr, today) if missing else []
        if write and rows and inside_git(register):
            raise ValueError("refusing to write a register inside a git work tree (it must never be committed)")
    except (ValueError, RuntimeError, OSError) as e:
        print("regdoc: " + declib.redact(str(e)), file=sys.stderr)
        return 2
    for d in cited_only:
        print(f"regdoc: {d['label']} (line {d['line']}) is only cited, never defined; no row built",
              file=sys.stderr)
    for r in rows:
        print(r)
    if not rows:
        if cited_only:
            print(f"PR #{pr}: no rows built; {len(cited_only)} cited-only labels need a defining line")
        else:
            print(f"PR #{pr}: every decision label is already in the register")
        return 0
    if write:
        try:
            append(register, reg, rows)
        except OSError as e:
            print("regdoc: " + declib.redact(str(e)), file=sys.stderr)
            return 2
        print(f"PR #{pr}: appended {len(rows)} rows")
    else:
        print(f"PR #{pr}: {len(rows)} rows (not written; add --write to append them)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
