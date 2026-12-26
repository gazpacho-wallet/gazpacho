#!/usr/bin/env python3
"""Check the [MILESTONE-ONLY] markers of the specifications and design documents.

spec/PROTOCOL.md 14 defines the marker. A measure that exists only because of
the first milestone's choices (the advanceless tree, one member per leaf, no
sales, INTERIM trees, and the rest of docs/MILESTONE-TEMPORARY.md) is marked
where the documents state it, so that nobody takes it for the real 1.0's
design. This check makes the marker's form mechanical:

  1. A marker begins a line, or a table cell. Anywhere else (inside a
     sentence) it is refused; inside a code span it is only a mention.
  2. Its form is
       [MILESTONE-ONLY] MT-<nn>, <measure>. Here: <what>. Real 1.0: <what
       replaces it>. Designed: <`path` [section]; ...> | not yet designed.
     "Real 1.0:" must say something, and "Designed:" must name at least one
     existing file (and, where a section number follows the path, a heading
     of that file with that number), or say "not yet designed".
  3. Every MT number is used by exactly one marker.
  4. docs/MILESTONE-TEMPORARY.md has one table row per MT number (first cell
     `MT-<nn>`), and that row's second cell names the marked file. A row with
     no marker, or a marker with no row, is a finding.
  5. Code locks (LOCKS below). While a listed MT marker exists in its file,
     each listed source file must still hold every listed line, so a lock
     can be removed only in the change that removes its marker. MT-58
     (docs/notes/d2-open.md 10, revbsb L-4): the member balance stays off
     while core/node/chanpart.c keeps both `cc->design2 = 0` (switch S-B)
     and the channel engine's stand-in stop (switch S-C); B9d removes them
     and MT-58 in one change. MT-26 (spec/close.md 0; audit of #382, M-3):
     the cooperative close refuses while the node records a member balance,
     in core/close/close.c and core/node/closeslot.c, until the close reads
     the channel and MT-26 goes. Only live code counts (rev286a L-3): comments
     and lines under `#if 0` (or the `#else` of `#if 1`) are not code, and a
     marker moved to another file than its lock names is a finding (move the
     lock with it).

Scans every .md file under spec/ and docs/, and the top-level .md files.
Prints one line per finding (FILE:LINE: what) and exits 1 if there is any.

    python3 -I tools/check-milestone-marks.py [--root DIR]

Standard library only.
"""
import os
import re
import sys

MARK = "[MILESTONE-ONLY]"
REGISTER = "docs/MILESTONE-TEMPORARY.md"
FORM = re.compile(
    r"^\[MILESTONE-ONLY\] (MT-\d{2,}), (?P<measure>[^.]\S.*?)\. Here: (?P<here>.+?) "
    r"Real 1\.0: (?P<real>.+?)\. Designed: (?P<designed>.+?)\.?\s*$")
REF = re.compile(r"`([^`]+)`(?: (\d+(?:\.\d+)*))?")
# (MT number, the file its marker must be in for the lock to hold, source file, lines it must contain)
LOCKS = [
    ("MT-58", "docs/notes/d2-open.md", "core/node/chanpart.c",
     ("cc->design2 = 0;", "cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;")),
    # The fail-closed gate before balances (second-opinion audit of #382, M-3; exit audit F-cl-1): while the
    # Slice 1.5 form of the close (MT-26: b and the quiet state are constants, the close signed outside the
    # signer) is marked in spec/close.md, the member's two refusals on a recorded balance and the line that
    # reads the record stay. They go only in the change that removes MT-26 (docs/MILESTONE-PLAN.md 9, the
    # close gate before balances).
    ("MT-26", "spec/close.md", "core/close/close.c",
     ("if (m->recorded_balance != 0) return GZ_CLOSE_A_BALANCE_HELD;",
      "if (m->recorded_balance != 0) FAIL(GZ_CCL_BALANCE, GZ_CLOSE_R_SHAPE);")),
    ("MT-26", "spec/close.md", "core/node/closeslot.c",
     ("m->recorded_balance = recorded_balance(c, b);", "return held > state ? held : state;",
      "int why = gz_chp_close_held(c, b->scope, &held);")),
    # review b of #424, L-1: the call that reads the channels (in a product build the record's only source) and
    # the line that fails closed on a channel that cannot be read
    ("MT-26", "spec/close.md", "core/node/chanpart.c", ("if (!k->active && !k->have_snap) {",)),
]


def md_files(root):
    out = []
    for f in sorted(os.listdir(root)):
        if f.endswith(".md") and os.path.isfile(os.path.join(root, f)):
            out.append(f)
    for top in ("spec", "docs"):
        for base, dirs, files in os.walk(os.path.join(root, top)):
            dirs.sort()
            for f in sorted(files):
                if f.endswith(".md"):
                    out.append(os.path.relpath(os.path.join(base, f), root).replace(os.sep, "/"))
    return out


def in_code(line, pos):
    """True when pos lies inside an inline code span (an odd number of backticks before it)."""
    return line.count("`", 0, pos) % 2 == 1


def markers(line):
    """(text, problem) for each marker on a line that is not a mere mention."""
    out = []
    start = 0
    while True:
        pos = line.find(MARK, start)
        if pos < 0:
            return out
        start = pos + len(MARK)
        if in_code(line, pos):
            continue
        before = line[:pos]
        if before.strip() == "":
            out.append((line[pos:].rstrip(), None))
        elif before.rstrip().endswith("|") and before.lstrip().startswith("|"):
            cell = line[pos:]
            end = re.search(r"(?<!\\)\|", cell)
            out.append(((cell[:end.start()] if end else cell).rstrip(), None))
        else:
            out.append((None, "a marker must begin a line or a table cell"))


def headings(path):
    nums = set()
    with open(path, encoding="utf-8") as fh:
        for l in fh:
            m = re.match(r"^#{1,6}\s+(\d+(?:\.\d+)*[a-z]?)\.?(?:\s|$)", l)
            if m:
                nums.add(m.group(1))
    return nums


def check_designed(root, text):
    if text.strip().rstrip(".") == "not yet designed":
        return []
    refs = REF.findall(text)
    if not refs:
        return ["'Designed:' names no file in backticks and does not say 'not yet designed'"]
    problems = []
    for path, sec in refs:
        full = os.path.join(root, path)
        if not os.path.isfile(full):
            problems.append("'Designed:' names %s, which does not exist" % path)
        elif sec and sec not in headings(full):
            problems.append("'Designed:' names section %s of %s, which has no such heading" % (sec, path))
    return problems


def register_rows(root):
    rows, problems = {}, []
    path = os.path.join(root, REGISTER)
    try:
        with open(path, encoding="utf-8") as fh:
            lines = fh.read().split("\n")
    except OSError:
        return rows, ["%s: missing" % REGISTER]
    for n, l in enumerate(lines, 1):
        if not l.startswith("|"):
            continue
        cells = [c.strip() for c in l.strip().strip("|").split("|")]
        m = re.match(r"^`?(MT-\d{2,})`?$", cells[0])
        if not m:
            continue
        if m.group(1) in rows:
            problems.append("%s:%d: %s has two rows" % (REGISTER, n, m.group(1)))
        rows[m.group(1)] = (n, cells[1] if len(cells) > 1 else "")
    return rows, problems


def live_code(text):
    """The stripped lines of C source that are code: comments blanked (strings and character constants kept as
    they are), and every line under `#if 0`, or under the `#else` of `#if 1`, dropped with its nested blocks.
    Other conditions are not evaluated: their lines count as live."""
    out, buf, i, n = [], [], 0, len(text)
    state = None   # None, "block", "line", '"' or "'"
    while i < n:
        ch = text[i]
        if state is None:
            if text.startswith("/*", i):
                state, i = "block", i + 2
                buf.append(" ")
                continue
            if text.startswith("//", i):
                state, i = "line", i + 2
                continue
            if ch in "\"'":
                state = ch
            buf.append(ch)
        elif state == "block":
            if text.startswith("*/", i):
                state, i = None, i + 2
                continue
            if ch == "\n":
                buf.append(ch)
        elif state == "line":
            if ch == "\n":
                state = None
                buf.append(ch)
        else:
            buf.append(ch)
            if ch == "\\" and i + 1 < n:
                buf.append(text[i + 1])
                i += 1
            elif ch == state or ch == "\n":
                state = None
        i += 1
    stack = []   # per open #if: (dead before it, dead now, dead in its #else)
    dead = False
    for line in "".join(buf).split("\n"):
        t = line.strip()
        d = re.match(r"#\s*(if|ifdef|ifndef|elif|else|endif)\b\s*(.*)$", t)
        if d:
            kw, arg = d.group(1), d.group(2).strip()
            if kw in ("if", "ifdef", "ifndef"):
                now = dead or (kw == "if" and arg == "0")
                alt = dead or (kw == "if" and arg == "1")
                stack.append((dead, now, alt))
                dead = now
            elif kw in ("elif", "else") and stack:
                before, _, alt = stack[-1]
                dead = alt if kw == "else" else before
                stack[-1] = (before, dead, alt)
            elif kw == "endif" and stack:
                dead = stack.pop()[0]
            continue
        if not dead:
            out.append(t)
    return out


def check_locks(root, seen):
    """Rule 5: each lock whose marker exists in its file needs every line in its source file's live code."""
    out = []
    for mid, marked_in, src, lines in LOCKS:
        if mid not in seen:
            continue
        if seen[mid][0] != marked_in:
            out.append("%s:%d: %s locks %s, but its marker is here, not in %s (move the lock with the marker)"
                       % (seen[mid][0], seen[mid][1], mid, src, marked_in))
            continue
        try:
            with open(os.path.join(root, src), encoding="utf-8", errors="replace") as fh:
                code = live_code(fh.read())
        except OSError:
            out.append("%s:%d: %s locks %s, which is missing" % (marked_in, seen[mid][1], mid, src))
            continue
        for want in lines:
            if not any(l.startswith(want) for l in code):
                out.append("%s:%d: %s locks %s, which no longer has '%s' (remove the lock and the marker "
                           "together)" % (marked_in, seen[mid][1], mid, src, want))
    return out


def check(root):
    findings = []
    seen = {}
    for rel in md_files(root):
        with open(os.path.join(root, rel), encoding="utf-8", errors="replace") as fh:
            lines = fh.read().split("\n")
        fence = False
        for n, line in enumerate(lines, 1):
            if line.lstrip().startswith("```"):
                fence = not fence
                continue
            if fence or MARK not in line:
                continue
            for text, problem in markers(line):
                if problem:
                    findings.append("%s:%d: %s" % (rel, n, problem))
                    continue
                m = FORM.match(text)
                if not m:
                    findings.append("%s:%d: marker not in the form '[MILESTONE-ONLY] MT-nn, measure. Here: what. "
                                    "Real 1.0: replacement. Designed: `file` section | not yet designed.'" % (rel, n))
                    continue
                mid = m.group(1)
                if mid in seen:
                    findings.append("%s:%d: %s already marks %s:%d" % (rel, n, mid, seen[mid][0], seen[mid][1]))
                    continue
                seen[mid] = (rel, n)
                for p in check_designed(root, m.group("designed")):
                    findings.append("%s:%d: %s %s" % (rel, n, mid, p))
    rows, problems = register_rows(root)
    findings += problems
    for mid, (rel, n) in sorted(seen.items()):
        if mid not in rows:
            findings.append("%s:%d: %s has no row in %s" % (rel, n, mid, REGISTER))
        elif rel not in rows[mid][1]:
            findings.append("%s:%d: %s's row does not name %s" % (REGISTER, rows[mid][0], mid, rel))
    for mid, (n, _) in sorted(rows.items()):
        if mid not in seen:
            findings.append("%s:%d: %s has no marker" % (REGISTER, n, mid))
    findings += check_locks(root, seen)
    return findings, len(seen)


def main(argv):
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if "--root" in argv:
        root = argv[argv.index("--root") + 1]
    findings, count = check(root)
    for f in findings:
        print(f)
    print("check-milestone-marks: %d marker(s), %d finding(s)" % (count, len(findings)))
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
