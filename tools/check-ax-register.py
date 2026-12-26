#!/usr/bin/env python3
"""ax_register: the register of automatic pre-signed spends cannot drift.

    python3 -I tools/check-ax-register.py [ROOT] [--selftest]
    python3 -I tools/check-ax-register.py ROOT BUILD_DIR [NM] --linked     (check 10, after the build)
    python3 -I tools/check-ax-register.py [ROOT] --probes                   (each probe and the finding that refuses it)
    python3 -I tools/check-ax-register.py [ROOT] --write-reach              (rewrite tools/ax-signing-reach.txt)

Owner ruling 9 (2026-12-21/22, DECIDED): automatic pre-signed spends are a
labelled exception to owner decision 3, each family registered. Three sources
say which families there are, and this check fails unless they agree:

  A. the code's register: GZ_AX_FAMILIES in core/gazpacho/include/gazpacho/autospend.h
     (label, NAME, state, map rows);
  B. the table of spec/safety-rule.md 3b (one row per family: id AX-<label>, the
     map rows, the label in code GZ_AX_<NAME>, the state "signed today" or
     "planned, not signed", the files that carry the label);
  C. the map's automatic set: docs/design-2026-12/PRESIGN-MAP.md 1.2a's line
     "Automatic rows: ...", itself checked against table 1.1: every pre-signed
     row (a bold name) whose Holds cell names a holder other than the person's
     own app (Ph): LW, T, H (the counterparty), helpers or broadcasters. This is
     3b's definition of "automatic" applied to the map, so no row the
     definition admits can be missing from the table (fix round 1, a M1, b M-1);
  D. the code itself: every function that references a signature primitive, or a
     wrapper row, is found by the reach scan (check 9 below; until the
     second-opinion audit of #382, M-1, by a list of call names in five folders)
     and must be a row of 3b.1's table of signing sites, which names its family
     or why it has none (b H-1: the register must be true of the code, not only
     of the other sources).

Checked:
  1. A and B hold the same families in the same order, with the same labels,
     names, states and map rows; labels run 1, 2, ... with none reused;
  2. the map rows of all families together are exactly C's set, each row once;
  3. C's set is exactly what table 1.1's Holds column and 1.2a's named acts give;
  4. every family signed today names at least one file, and each file it names
     carries GZ_AX_LABEL(NAME); a planned family names none ("—");
  5. no GZ_AX_LABEL(X) in core/, signer/, program/ or ports/ names anything but a
     family signed today (the compiler refuses it too; this says where);
  6. 3b states the rule "An automatic pre-signed spend not in this table is refused.";
  7. D's signing functions are exactly 3b.1's rows; a row that is automatic names
     at least one family, every family it names is signed today and labelled in
     its file (GZ_AX_LABEL(NAME)); a row that is not automatic names none.
  9. the reach scan (see "9:" in the code): every name of the crypto library the
     tree uses is classified in tools/ax-sign-primitives.txt (sign, nonce, other);
     every function, macro and file-scope object from which a sign or nonce
     primitive can be reached, through any chain of references, is pinned in
     tools/ax-signing-reach.txt with the count of its references to each callee;
     aliases of a primitive, its name in a string, its use at file scope and
     token pasting that could spell a name of the closure are refused.
 10. the linked programs (--linked; ctest ax_register_linked; see "10:" in the
     code): nothing of a test-only folder is in a product program, and no object
     needs a signing symbol that check 9 did not see its source name.
 11. 3b.2, what stands before each automatic signature (audit of #382, M-2): its
     rows are the automatic (site, family) pairs of 3b.1; in each function a row
     names, every content check named occurs before the target, the row's first
     target being its function's first signing step; a row that says "admit"
     names its admit and its family's constant; a row that says "none" has no
     admit of its family in the functions it names (see check_guards).
 (Number 8 is left for the journal sites of pull request #388, which adds it.)
--selftest runs the check, then the same sources with one fault at a time, each of
which must be refused, the probes of the audit (PROBES) among them. Exit 0 and "PASS",
or 1 with every finding. Standard library only (--linked also runs nm).
"""
import os
import re
import sys

HEADER = "core/gazpacho/include/gazpacho/autospend.h"
SPEC = "spec/safety-rule.md"
MAP = "docs/design-2026-12/PRESIGN-MAP.md"
CODE_DIRS = ("core", "signer", "program", "ports")
RULE = "An automatic pre-signed spend not in this table is refused."
STATES = {"IN_CODE": "signed today", "PLANNED": "planned, not signed"}

ROW_X = re.compile(r'X\((\d+),\s*([A-Z0-9_]+),\s*GZ_AX_ST_(IN_CODE|PLANNED),\s*"([0-9 ]+)"\)')
LABEL_USE = re.compile(r"GZ_AX_LABEL\(\s*([A-Za-z0-9_]+)\s*\)")


def rows_of(text):
    return [int(x) for x in re.findall(r"\d+", text)]


def parse_header(text):
    m = re.search(r"#define GZ_AX_FAMILIES\(X\)(.*?)\n\n", text, re.S)
    if not m:
        return None
    return [(int(n), name, st, rows_of(rows)) for n, name, st, rows in ROW_X.findall(m.group(1))]


def section(text, start_re, errs, what):
    m = re.search(start_re, text, re.M)
    if not m:
        errs.append("%s: no section %s" % (what, start_re))
        return ""
    rest = text[m.end():]
    n = re.search(r"^## |^### ", rest, re.M)
    return rest[:n.start()] if n else rest


def cells(line):
    return [c.strip() for c in line.strip().strip("|").split("|")]


def parse_spec(text, errs):
    sec = section(text, r"^## 3b\. ", errs, SPEC)
    fams = []
    for line in sec.splitlines():
        if not line.startswith("| AX-"):
            continue
        c = cells(line)
        if len(c) != 11:
            errs.append("%s 3b: row %s has %d cells, want 11" % (SPEC, c[0], len(c)))
            continue
        m = re.fullmatch(r"AX-(\d+)", c[0])
        lab = re.fullmatch(r"`GZ_AX_([A-Z0-9_]+)`", c[3])
        st = re.match(r"\*\*(signed today|planned, not signed)\*\*", c[9])
        if not m or not lab or not st:
            errs.append("%s 3b: row %s: id, label or state not in the table's form" % (SPEC, c[0]))
            continue
        state = "IN_CODE" if st.group(1) == "signed today" else "PLANNED"
        files = re.findall(r"`([^`]+)`", c[10]) if c[10] != "—" else []
        if c[10] != "—" and not files:
            errs.append("%s 3b: row %s names no file and is not \"—\"" % (SPEC, c[0]))
        fams.append((int(m.group(1)), lab.group(1), state, rows_of(c[2]), files))
    if not fams:
        errs.append("%s 3b: no family rows" % SPEC)
    if RULE not in sec:
        errs.append("%s 3b: the rule \"%s\" is not stated" % (SPEC, RULE))
    return fams


def parse_map(text, errs):
    sec = section(text, r"^### 1\.2a ", errs, MAP)
    m = re.search(r"\*\*Automatic rows:\*\*\s*([0-9, ]+)\.", sec)
    if not m:
        errs.append("%s 1.2a: no \"Automatic rows:\" line" % MAP)
        return set(), set()
    listed = rows_of(m.group(1))
    if len(listed) != len(set(listed)):
        errs.append("%s 1.2a: a row listed twice" % MAP)
    inv = section(text, r"^### 1\.1 The table", errs, MAP)
    derived = set()
    seen = 0
    for line in inv.splitlines():
        c = cells(line)
        if len(c) < 4 or not c[0].isdigit():
            continue
        seen += 1
        if not c[1].startswith("**"):
            continue   # italic: listed so nothing is missed, not pre-signed
        if re.search(r"\b(LW|T|H)\b", c[3]) or re.search(r"helpers|broadcaster", c[3]):
            derived.add(int(c[0]))
    if seen < 20:
        errs.append("%s 1.1: only %d inventory rows read" % (MAP, seen))
    want = derived
    if set(listed) != want:
        errs.append("%s 1.2a: the automatic rows %s are not what table 1.1's Holds column gives %s"
                    % (MAP, sorted(listed), sorted(want)))
    return set(listed), want


def code_labels(root):
    uses = []
    for d in CODE_DIRS:
        for dp, dn, fn in os.walk(os.path.join(root, d)):
            dn[:] = [x for x in dn if not x.startswith(("build", "."))]
            for f in fn:
                if not f.endswith((".c", ".h")):
                    continue
                p = os.path.join(dp, f)
                with open(p, encoding="utf-8", errors="replace") as fh:
                    t = fh.read()
                for name in LABEL_USE.findall(t):
                    if name != "NAME":
                        uses.append((os.path.relpath(p, root), name))
    return uses


# ---------------------------------------------------------------------------------------------------------------
# 9: the reach scan (second-opinion audit of #382, M-1). Check 7 found signing functions by a fixed list of call
# names, line by line, in five named folders; a second call in a listed function, another spelling of the library
# call, a call on a comment-led line, a function pointer or macro alias, a new caller of a listed function and any
# folder called tests or vectors all passed it. This scan has no list of call names and no folder names:
#   - every .c, .h and .inc file of the tree is read, except the exact folders of TEST_ONLY (check 10 proves, on the
#     linked programs, that nothing of those folders is in a product program);
#   - comments are removed, lines spliced, and the text cut into tokens; every function body, macro body and
#     file-scope object with an initialiser is a node; every identifier token in a node, however it is used (a call,
#     an address taken, an initialiser, a macro's replacement), is a reference;
#   - the signature primitives are not listed by this tool: tools/ax-sign-primitives.txt classifies EVERY name of the
#     crypto library the tree uses (secp256k1_*) as sign, nonce or other, and a name it does not classify fails; the
#     imported library's signing functions are derived (every function of IMPORTED that reaches a primitive);
#   - a node that references a primitive, or a node that reaches one, reaches one: the closure is every caller,
#     transitively. Every node of it must be pinned in tools/ax-signing-reach.txt with the exact count of its
#     references to each callee, so a new call, a new caller or a new alias is a changed line of that file;
#   - a node that references a primitive (or a wrapper row) directly is a signing site and must be a row of 3b.1;
#     a macro or a file-scope object that names a primitive (an alias) is refused outright, as is a primitive's name
#     in a string (an asm label, an alias attribute, a symbol lookup), a use at file scope, and token pasting that
#     could spell a name of the closure.
TEST_ONLY = ("tests/", "signer/tests/", "ports/chain/tests/", "ports/chain/electrum/tests/",
             "ports/storage/crypto/tests/", "wallet/tests/", "wallet/tx/tests/", "sim/")
# Files of a TEST_ONLY folder that a product program links (the test build of the program links the signer's
# stand-in hold): read like any other file. Check 10 fails on a linked file of those folders that is not here.
LINKED_TEST_FILES = ("signer/tests/standin_hold.c",)
IMPORTED = ("core/superscalar/",)
PRIMS = "tools/ax-sign-primitives.txt"
REACH = "tools/ax-signing-reach.txt"
LIB_NAME = re.compile(r"secp256k1_\w+\Z")
C_COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
C_TOKEN = re.compile(r'(?P<id>[A-Za-z_]\w*)|(?P<str>"(?:\\.|[^"\\\n])*")|(?P<chr>\'(?:\\.|[^\'\\\n])*\')'
                     r'|(?P<num>\.?\d(?:[eEpP][+-]|[\w.])*)|(?P<op>->|\#\#|[^\s\w])')
C_ATTR = re.compile(r"__attribute__|__asm__|asm|__declspec|[A-Z][A-Z0-9_]*\Z")
C_KEYWORDS = frozenset("if for while switch return sizeof do else case default goto break continue".split())


class CNode(object):
    """A function body, a macro's replacement or a file-scope initialiser: where references are counted."""
    __slots__ = ("file", "name", "kind", "static", "seq", "strs", "pastes")

    def __init__(self, file, name, kind, static):
        self.file, self.name, self.kind, self.static = file, name, kind, static
        self.seq = []       # the identifiers referenced, in order (member names after . and -> left out)
        self.strs = []      # the string literals
        self.pastes = []    # macros: the fixed operands of ## ; None for a pasted parameter pair

    def key(self):
        return self.name if self.kind == "func" else "%s:%s" % (self.kind, self.name)

    def add(self, toks):
        prev = None
        for k, v in toks:
            if k == "id" and prev not in (".", "->"):
                self.seq.append(v)
            elif k == "str":
                self.strs.append(v)
            prev = v


def c_lines(text):
    """The file as logical lines of tokens: comments out, backslash-newlines spliced."""
    text = text.replace("\\\r\n", "").replace("\\\n", "")
    text = C_COMMENT.sub(lambda m: " " if m.group()[0] == "/" else m.group(), text)
    out = []
    for ln in text.split("\n"):
        toks = [(m.lastgroup, m.group()) for m in C_TOKEN.finditer(ln)]
        if toks:
            out.append(toks)
    return out


def c_declared(decl):
    """The name a file-scope declarator declares: in `(*name` for a pointer to function, else the last identifier
    outside brackets and parameter lists."""
    words = [t[1] for t in decl]
    for i in range(len(decl) - 2):
        if words[i] == "(" and words[i + 1] == "*":
            return next((t[1] for t in decl[i + 2:] if t[0] == "id" and t[1] not in ("const", "volatile", "restrict")),
                        None)
    d = 0
    for k, v in reversed(decl):
        if v in ("]", ")"):
            d += 1
        elif v in ("[", "("):
            d -= 1
        elif k == "id" and d == 0:
            return v
    return None


def c_scan(path, text):
    """(nodes, loose, errors) of one file. loose: the tokens of file-scope statements that are in no node
    (prototypes, typedefs, declarations), as a node of kind "file"."""
    nodes, errs = [], []
    loose = CNode(path, "<file scope>", "file", False)
    depth = 0
    cur = None
    stmt = []
    prev = None
    conds = []
    for toks in c_lines(text):
        if toks[0][1] == "#":
            if len(toks) >= 3 and toks[1][1] == "define" and toks[2][0] == "id":
                m = CNode(path, toks[2][1], "macro", False)
                body = toks[3:]
                params = set()
                if body and body[0][1] == "(":
                    # a function-like macro only when "(" follows the name at once; the tokens do not keep spacing,
                    # so an object-like macro whose replacement begins with "(" loses nothing but a parameter guess
                    j = 1
                    while j < len(body) and body[j][1] != ")":
                        if body[j][0] == "id":
                            params.add(body[j][1])
                        j += 1
                m.add(body)
                for j, (k, v) in enumerate(body):
                    if v == "##":
                        left = body[j - 1] if j >= 1 else ("op", "")
                        right = body[j + 1] if j + 1 < len(body) else ("op", "")
                        fixed = [t[1] for t in (left, right) if t[0] in ("id", "num") and t[1] not in params]
                        m.pastes.append(fixed if fixed else None)
                nodes.append(m)
            elif len(toks) >= 2 and toks[1][1] in ("include", "include_next"):
                loose.add(toks[2:])
            elif len(toks) >= 2 and toks[1][1] in ("if", "ifdef", "ifndef"):
                conds.append([(depth, cur, list(stmt)), None])
            elif len(toks) >= 2 and toks[1][1] in ("else", "elif", "endif") and conds:
                # every arm of a conditional is read (a call in any configuration counts); each arm starts from
                # the braces as they stood at the #if, and the arms must leave them alike
                if conds[-1][1] is None:
                    conds[-1][1] = depth
                elif conds[-1][1] != depth:
                    errs.append("%s: the arms of a conditional leave different brace depths" % path)
                if toks[1][1] == "endif":
                    conds.pop()
                else:
                    depth, cur, stmt = conds[-1][0][0], conds[-1][0][1], list(conds[-1][0][2])
            continue
        for k, v in toks:
            if cur is not None:
                if v == "{":
                    depth += 1
                elif v == "}":
                    depth -= 1
                    if depth == 0 and cur.kind != "object":
                        if cur.kind == "type":
                            stmt.append(("op", "}"))
                        else:
                            stmt = []
                        cur = None
                        prev = v
                        continue
                elif v == ";" and depth == 0:
                    cur = None           # the end of a braced initialiser
                    stmt = []
                    prev = v
                    continue
                if cur.kind != "type":
                    if k == "id":
                        if prev not in (".", "->"):
                            cur.seq.append(v)
                    elif k == "str":
                        cur.strs.append(v)
                prev = v
                continue
            if v == "{":
                words = [t[1] for t in stmt]
                if len(words) >= 2 and words[0] == "extern" and stmt[-1][0] == "str":
                    stmt = []            # extern "C" {  : its closing brace is skipped below
                    prev = v
                    continue
                if "=" in words:
                    j = words.index("=")
                    name = c_declared(stmt[:j])
                    cur = CNode(path, name or "?", "object", "static" in words)
                    cur.add(stmt[j:])
                    nodes.append(cur)
                elif words and words[-1] == ")":
                    # a function definition: the name before the parameter list, attributes after it stepped over
                    i = len(stmt) - 1
                    name = None
                    while i >= 0:
                        d = 0
                        while i >= 0:
                            if words[i] == ")":
                                d += 1
                            elif words[i] == "(":
                                d -= 1
                                if d == 0:
                                    break
                            i -= 1
                        if i >= 1 and stmt[i - 1][0] == "id" and not (C_ATTR.match(words[i - 1]) and i >= 2
                                                                     and words[i - 2] == ")"):
                            name = words[i - 1]
                            break
                        i -= 2
                        if i < 0 or words[i] != ")":
                            break
                    if name is None or name in C_KEYWORDS:
                        errs.append("%s: a \"{\" at file scope after \"%s\": no function name found"
                                    % (path, " ".join(words[-6:])))
                        name = "?"
                    cur = CNode(path, name, "func", "static" in words[:i if i > 0 else 0])
                    nodes.append(cur)
                elif any(w in ("struct", "union", "enum") for w in words) and "(" not in words:
                    cur = CNode(path, "<type>", "type", False)
                else:
                    errs.append("%s: a \"{\" at file scope after \"%s\" is neither a function, a type nor an "
                                "initialiser" % (path, " ".join(words[-6:])))
                    cur = CNode(path, "?", "func", False)
                    nodes.append(cur)
                depth = 1
                prev = v
                continue
            if v == "}":
                stmt = []                # the end of extern "C"
            elif v == ";":
                words = [t[1] for t in stmt]
                if "=" in words and "typedef" not in words:
                    j = words.index("=")
                    name = c_declared(stmt[:j])
                    o = CNode(path, name or "?", "object", "static" in words)
                    o.add(stmt[j:])
                    nodes.append(o)
                    loose.add(stmt[:j])
                else:
                    loose.add(stmt)
                stmt = []
            else:
                stmt.append((k, v))
            prev = v
    if cur is not None or depth != 0:
        errs.append("%s: the braces do not balance, so its functions cannot be told apart" % path)
    loose.add(stmt)
    return nodes, loose, errs


def tree_files(root):
    """Every .c, .h and .inc file under the root, outside build output, .git and the TEST_ONLY folders."""
    out = []
    for dp, dn, fn in os.walk(root):
        rel = os.path.relpath(dp, root).replace(os.sep, "/")
        rel = "" if rel == "." else rel + "/"
        dn[:] = sorted(x for x in dn if not x.startswith((".", "build", "_deps", "node_modules"))
                       and not (rel + x + "/").startswith(TEST_ONLY))
        for f in sorted(fn):
            if f.endswith((".c", ".h", ".inc")):
                out.append(rel + f)
    return sorted(out + [f for f in LINKED_TEST_FILES if os.path.isfile(os.path.join(root, f))])


def scan_tree(root, overlay=None, base=None):
    """{file: (nodes, loose, errors)}. overlay: {file: text or None} replaces, adds or removes files over `base`
    (an earlier result), so a probe rescans only what it changed; a file of a TEST_ONLY folder is never scanned."""
    out = dict(base) if base is not None else {}
    if base is None:
        for f in tree_files(root):
            with open(os.path.join(root, f), encoding="utf-8", errors="replace") as fh:
                out[f] = c_scan(f, fh.read())
    for f, text in (overlay or {}).items():
        if text is None:
            out.pop(f, None)
        elif not f.startswith(TEST_ONLY) or f in LINKED_TEST_FILES:
            out[f] = c_scan(f, text)
    return out


def parse_prims(text, errs):
    """tools/ax-sign-primitives.txt: {name: sign | nonce | other}."""
    out = {}
    for n, line in enumerate(text.splitlines(), 1):
        line = line.split("#", 1)[0].split()
        if not line:
            continue
        if len(line) != 2 or line[0] not in ("sign", "nonce", "other") or not LIB_NAME.match(line[1]):
            errs.append("%s:%d: not \"sign|nonce|other secp256k1_NAME\"" % (PRIMS, n))
        elif line[1] in out:
            errs.append("%s:%d: %s classified twice" % (PRIMS, n, line[1]))
        else:
            out[line[1]] = line[0]
    return out


def parse_reach(text, errs):
    """tools/ax-signing-reach.txt: {(file, node): {callee: count}}."""
    out = {}
    for n, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        c = line.split("\t")
        if len(c) != 4 or not c[3].isdigit() or int(c[3]) < 1:
            errs.append("%s:%d: not FILE<TAB>NODE<TAB>CALLEE<TAB>COUNT" % (REACH, n))
            continue
        d = out.setdefault((c[0], c[1]), {})
        if c[2] in d:
            errs.append("%s:%d: %s %s -> %s pinned twice" % (REACH, n, c[0], c[1], c[2]))
        d[c[2]] = int(c[3])
    return out


def format_reach(pins):
    head = ("# Every function, macro and file-scope object from which a signature primitive can be reached, with the\n"
            "# count of its references to each callee on the way (spec/safety-rule.md 3b.1; tools/check-ax-register.py,\n"
            "# check 9). FILE<TAB>NODE<TAB>CALLEE<TAB>COUNT. Written by: python3 -I tools/check-ax-register.py --write-reach\n"
            "# A changed line here is a new signature, a new caller of signing code or a new alias: review it as one.\n")
    rows = []
    for (f, node), callees in pins.items():
        for callee, n in callees.items():
            rows.append("%s\t%s\t%s\t%d\n" % (f, node, callee, n))
    return head + "".join(sorted(rows))


def reach(scan, prims, wrappers):
    """The closure of everything that reaches a signature primitive. Returns a dict:
    errs; pins {(file, node key): {callee: count}} for every node outside IMPORTED; sites, the (file, function)
    that reference a primitive or a wrapper directly; funcs {(file, function): [identifiers in order]} for the
    pinned functions; marks {(file, function): set of callees that sign}; file_refs {file: names of the closure
    its nodes reference, macros and header functions followed}; names, every name of the closure."""
    errs = []
    nodes = []
    looses = []
    for f in sorted(scan):
        n, loose, e = scan[f]
        errs.extend(e)
        nodes.extend(x for x in n if x.kind != "type")
        looses.append(loose)
    imported = [n.file.startswith(IMPORTED) for n in nodes]
    # every name of the crypto library is classified: nothing new is "not a signature" by default
    seen = {}
    for n in nodes + looses:
        for v in n.seq:
            if v not in prims and v not in seen and LIB_NAME.match(v):
                seen[v] = n.file
    for v in sorted(seen):
        errs.append("%s uses %s, which %s does not classify (sign, nonce or other): a new call of the crypto "
                    "library must be classified before it builds" % (seen[v], v, PRIMS))
    signs = set(k for k, v in prims.items() if v in ("sign", "nonce"))
    byname = {}
    refs = {}
    counts = []
    for i, n in enumerate(nodes):
        byname.setdefault(n.name, []).append(i)
        c = {}
        for v in n.seq:
            c[v] = c.get(v, 0) + 1
        c.pop(n.name, None)
        counts.append(c)
        for v in c:
            refs.setdefault(v, []).append(i)

    def targets(i, name):
        cand = byname.get(name, ())
        same = [j for j in cand if nodes[j].file == nodes[i].file]
        if same:
            return same
        return [j for j in cand if not nodes[j].file.endswith(".c") or (nodes[j].kind != "macro" and not nodes[j].static)]

    tainted = set()
    work = []
    for name in signs:
        for i in refs.get(name, ()):
            if i not in tainted:
                tainted.add(i)
                work.append(i)
    while work:
        j = work.pop()
        for i in refs.get(nodes[j].name, ()):
            if i not in tainted and j in targets(i, nodes[j].name):
                tainted.add(i)
                work.append(i)
    lib = set(signs)                       # what a product node may not alias: the primitives ...
    for j in tainted:
        if imported[j] and nodes[j].kind == "func":
            lib.add(nodes[j].name)         # ... and the imported library's functions that reach them
    out = {"errs": errs, "pins": {}, "sites": set(), "funcs": {}, "marks": {}, "file_refs": {}, "names": set(lib)}
    edge = {}
    for i in sorted(tainted):
        n = nodes[i]
        e = {}
        direct = set()
        for v, k in counts[i].items():
            if v in signs:
                e[v] = k
                direct.add(v)
                continue
            t = [j for j in targets(i, v) if j in tainted]
            if t:
                e[v] = k
                if any(imported[j] for j in t) or any((nodes[j].file, nodes[j].name) in wrappers for j in t):
                    direct.add(v)
        edge[i] = e
        if imported[i]:
            continue
        out["names"].add(n.name)
        key = (n.file, n.key())
        if key in out["pins"]:
            # two bodies of one name in a file (the arms of a conditional): one pinned node, the counts added
            for v, k in e.items():
                out["pins"][key][v] = out["pins"][key].get(v, 0) + k
        else:
            out["pins"][key] = dict(e)
        if n.kind == "func":
            out["funcs"].setdefault((n.file, n.name), []).extend(n.seq)
            if direct:
                out["sites"].add((n.file, n.name))
                out["marks"].setdefault((n.file, n.name), set()).update(direct)
        elif direct & lib:
            errs.append("%s: the %s %s names %s: an alias of a signature primitive is refused (call it in a "
                        "function, which is then a signing site of 3b.1)"
                        % (n.file, n.kind, n.name, ", ".join(sorted(direct & lib))))
    # what is refused outright in product files
    closure = out["names"]
    for i, n in enumerate(nodes):
        if imported[i]:
            continue
        for s in n.strs:
            for w in re.findall(r"[A-Za-z_]\w*", s):
                if w in lib:
                    errs.append("%s: %s holds the name %s in a string (an asm label, an alias attribute or a symbol "
                                "lookup would reach it unseen)" % (n.file, n.key(), w))
        for fixed in n.pastes:
            if fixed is None:
                errs.append("%s: the macro %s pastes two of its parameters (##): it can spell any name, a signing "
                            "function's included" % (n.file, n.name))
                continue
            for frag in fixed:
                hit = next((x for x in sorted(closure) if x != frag and (x.startswith(frag) or x.endswith(frag))), None)
                if hit:
                    errs.append("%s: the macro %s pastes \"%s\" (##), which can spell %s, a name that reaches a "
                                "signature" % (n.file, n.name, frag, hit))
    for loose in looses:
        if loose.file.startswith(IMPORTED):
            continue
        for s in loose.strs:
            for w in re.findall(r"[A-Za-z_]\w*", s):
                if w in lib:
                    errs.append("%s: file scope holds the name %s in a string (an asm label, an alias attribute or "
                                "a symbol lookup would reach it unseen)" % (loose.file, w))
        for v in sorted(set(loose.seq)):
            if v in signs:
                errs.append("%s: %s is named at file scope, outside any function (a declaration or an alias of a "
                            "signature primitive)" % (loose.file, v))
            elif any(j in tainted and nodes[j].kind == "macro" and
                     (nodes[j].file == loose.file or not nodes[j].file.endswith(".c")) for j in byname.get(v, ())):
                errs.append("%s: the macro %s, which reaches a signature, is used at file scope, outside any "
                            "function" % (loose.file, v))
    # per file: the names of the closure its code refers to, through macros and header functions (check 10)
    memo = {}

    def through(i, depth=0):
        if i in memo:
            return memo[i]
        memo[i] = got = set()
        for v in edge.get(i, {}):
            got.add(v)
            for j in targets(i, v):
                if j in tainted and (nodes[j].kind == "macro" or not nodes[j].file.endswith(".c")) and depth < 40:
                    got |= through(j, depth + 1)
        return got

    for i in sorted(tainted):
        if not imported[i]:
            out["file_refs"].setdefault(nodes[i].file, set()).update(through(i))
    return out


def parse_sites(text, errs):
    """3b.1's rows: (file, function, families, automatic)."""
    sec = section(text, r"^### 3b\.1 ", errs, SPEC)
    sites = []
    for line in sec.splitlines():
        if not line.startswith("| `"):
            continue
        c = cells(line)
        if len(c) != 6:
            errs.append("%s 3b.1: row %s has %d cells, want 6" % (SPEC, c[0], len(c)))
            continue
        m = re.fullmatch(r"`([a-z][a-z0-9_/.-]*\.c)` `(\w+)`", c[0])
        if not m:
            errs.append("%s 3b.1: row %s: the site is not \"`file` `function`\"" % (SPEC, c[0]))
            continue
        fams = [int(x) for x in re.findall(r"AX-(\d+)", c[3])] if c[3] != "—" else []
        if c[3] != "—" and not fams:
            errs.append("%s 3b.1: row %s names no family and is not \"—\"" % (SPEC, c[0]))
        auto = c[4].startswith("**yes**")
        if not auto and not c[4].startswith("no"):
            errs.append("%s 3b.1: row %s: automatic is neither **yes** nor no (...)" % (SPEC, c[0]))
        # a wrapper row ("no: a wrapper", "no: a message wrapper"): each function that calls it is a row too
        sites.append((m.group(1), m.group(2), fams, auto, bool(re.match(r"no: a (message )?wrapper\b", c[4]))))
    if not sites:
        errs.append("%s 3b.1: no signing sites" % SPEC)
    return sites


def reach_of(src, sites, errs):
    """Check 9's scan of src, with 3b.1's wrapper rows; remembered, so one scan serves every fault of the self-test."""
    perrs = []
    prims = parse_prims(src["prims"], perrs)
    key = (id(src["scan"]), src["prims"], frozenset((s[0], s[1]) for s in sites if s[4]))
    memo = src.setdefault("memo", {})
    if key not in memo:
        memo[key] = reach(src["scan"], prims, key[2])
    errs.extend(perrs)
    return memo[key]


def check_reach(src, r, errs):
    """9: the closure is exactly what tools/ax-signing-reach.txt pins, callee by callee, count by count."""
    errs.extend(r["errs"])
    pinned = parse_reach(src["reach"], errs)
    for key in sorted(set(r["pins"]) | set(pinned)):
        have, want = r["pins"].get(key, {}), pinned.get(key, {})
        if not want:
            errs.append("%s %s reaches a signature (through %s) and is not pinned in %s: a new signing path"
                        % (key[0], key[1], ", ".join(sorted(have)), REACH))
            continue
        if not have:
            errs.append("%s pins %s %s, which reaches no signature in the code: remove the line" % (REACH, key[0], key[1]))
            continue
        for callee in sorted(set(have) | set(want)):
            if have.get(callee, 0) != want.get(callee, 0):
                errs.append("%s %s references %s %d times, %s pins %d: a new or removed signing call"
                            % (key[0], key[1], callee, have.get(callee, 0), REACH, want.get(callee, 0)))


def check_sites(src, hdr, errs):
    sites = parse_sites(src["spec"], errs)
    listed = set((s[0], s[1]) for s in sites)
    if len(listed) != len(sites):
        errs.append("%s 3b.1: a site listed twice" % SPEC)
    r = reach_of(src, sites, errs)
    signers = src["signers"] if "signers" in src else r["sites"]
    for f, fn in sorted(signers - listed):
        errs.append("%s %s signs%s and is not a row of 3b.1's signing sites"
                    % (f, fn, " (%s)" % ", ".join(sorted(r["marks"].get((f, fn), ()))) if (f, fn) in r["marks"] else ""))
    for f, fn in sorted(listed - signers):
        errs.append("3b.1 lists %s %s, which makes no signature in the code" % (f, fn))
    check_reach(src, r, errs)
    by_label = dict((h[0], h) for h in hdr)
    for f, fn, fams, auto, _ in sites:
        if auto and not fams:
            errs.append("3b.1: %s %s is automatic and names no family: unregistered" % (f, fn))
        if not auto and fams:
            errs.append("3b.1: %s %s is not automatic and names a family" % (f, fn))
        for lab in fams:
            h = by_label.get(lab)
            if not h:
                errs.append("3b.1: %s %s names AX-%d, which the register does not hold" % (f, fn, lab))
            elif h[2] != "IN_CODE":
                errs.append("3b.1: %s %s signs AX-%d (%s), which the register holds as planned, not signed"
                            % (f, fn, lab, h[1]))
            elif "GZ_AX_LABEL(%s)" % h[1] not in src["sitefiles"].get(f, ""):
                errs.append("%s: no GZ_AX_LABEL(%s), though 3b.1 says %s signs AX-%d" % (f, h[1], fn, lab))


ORDER_ENTRY = re.compile(r"`([a-z][a-z0-9_/.-]*\.c)` `(\w+)`: ((?:`\w+`(?:, )?)+)(?: → `(\w+)`)?\Z")


def parse_guards(text, errs):
    """3b.2's rows: (label, file, function, admit, [(file, function, [names], target or None)])."""
    sec = section(text, r"^### 3b\.2 ", errs, SPEC)
    rows = []
    for line in sec.splitlines():
        if not line.startswith("| **AX-"):
            continue
        c = cells(line)
        m = re.fullmatch(r"\*\*AX-(\d+)\*\* `([a-z][a-z0-9_/.-]*\.c)` `(\w+)`", c[0])
        if len(c) != 5 or not m:
            errs.append("%s 3b.2: row %s is not \"**AX-n** `file` `function`\" with 5 cells" % (SPEC, c[0]))
            continue
        if c[1].startswith("**admit**"):
            admit = True
        elif c[1].startswith("**none: always allowed by construction**"):
            admit = False
        else:
            errs.append("%s 3b.2: row %s: the admit is neither **admit** nor **none: always allowed by "
                        "construction**" % (SPEC, c[0]))
            continue
        chains = []
        for part in c[3].split("; "):
            e = ORDER_ENTRY.match(part)
            if not e:
                errs.append("%s 3b.2: row %s: \"%s\" is not \"`file` `function`: `name`, ... → `target`\""
                            % (SPEC, c[0], part))
                continue
            chains.append((e.group(1), e.group(2), re.findall(r"`(\w+)`", e.group(3)), e.group(4)))
        if not c[4] or c[4] == "—":
            errs.append("%s 3b.2: row %s names no test" % (SPEC, c[0]))
        rows.append((int(m.group(1)), m.group(2), m.group(3), admit, chains))
    return rows


def check_guards(src, hdr, errs):
    """11: 3b.2 is true of the code. Its rows are the automatic (site, family) pairs of 3b.1, each once; in each
    function a row names, every check named occurs before the first occurrence of the target; the first entry is
    the row's own function and its target is that function's first signing step (the first reference check 9
    pins); a row that says admit names an admit and its family's constant in one of its functions, in order; a row
    that says none has no admit of its family in any function it names."""
    sites = parse_sites(src["spec"], [])
    rows = parse_guards(src["spec"], errs)
    want = set((f, fn, lab) for f, fn, fams, auto, _ in sites if auto for lab in fams)
    have = [(r[1], r[2], r[0]) for r in rows]
    for f, fn, lab in sorted(want - set(have)):
        errs.append("3b.2 has no row for AX-%d at %s %s, an automatic signing site of 3b.1" % (lab, f, fn))
    for f, fn, lab in sorted(set(have) - want):
        errs.append("3b.2 has a row for AX-%d at %s %s, which 3b.1 does not list as automatic with that family"
                    % (lab, f, fn))
    if len(set(have)) != len(have):
        errs.append("%s 3b.2: a family at a site listed twice" % SPEC)
    names = dict((h[0], h[1]) for h in hdr)
    r = reach_of(src, sites, [])
    seqs = {}
    for f in src["scan"]:
        for n in src["scan"][f][0]:
            if n.kind == "func":
                seqs.setdefault((f, n.name), []).extend(n.seq)
    for lab, f, fn, admit, chains in rows:
        what = "3b.2 AX-%d at %s %s" % (lab, f, fn)
        const = "GZ_AX_%s" % names.get(lab, "?")
        if not chains or (chains[0][0], chains[0][1]) != (f, fn) or not chains[0][3]:
            errs.append("%s: the first entry of its order is not its own function with a target" % what)
            continue
        admitted = False
        for cf, cfn, checks, target in chains:
            seq = seqs.get((cf, cfn))
            if seq is None:
                errs.append("%s: %s has no function %s" % (what, cf, cfn))
                continue
            if target is not None and target not in seq:
                errs.append("%s: %s does not refer to %s" % (what, cfn, target))
                continue
            end = seq.index(target) if target is not None else len(seq)
            for name in checks:
                if name not in seq[:end]:
                    errs.append("%s: in %s, %s does not come before %s" % (what, cfn, name, target or "its end")
                                if name in seq else "%s: %s does not refer to %s" % (what, cfn, name))
            if const in checks and any(re.fullmatch(r"gz_(sg_)?ax_admit", x) for x in checks) and \
                    const in seq[:end]:
                admitted = True
            if not admit and const in seq:
                errs.append("%s: the row says no run-time admit, and %s refers to %s" % (what, cfn, const))
        if admit and not admitted:
            errs.append("%s: the row says admit, and no function of its order names an admit and %s before its "
                        "target" % (what, const))
        # the first target is the function's first signing step
        pinned = r["pins"].get((f, fn), {})
        seq = seqs.get((f, fn), [])
        first = [v for v in seq if v in pinned][:1]
        if first and chains[0][3] != first[0]:
            errs.append("%s: its first signing step is %s, and the row's order ends at %s"
                        % (what, first[0], chains[0][3]))
        if not first:
            errs.append("%s: the function reaches no signature" % what)


def check(src, root):
    errs = []
    hdr = parse_header(src["header"])
    if not hdr:
        return ["%s: no GZ_AX_FAMILIES rows" % HEADER]
    spec = parse_spec(src["spec"], errs)
    listed, _ = parse_map(src["map"], errs)
    # 1
    labels = [h[0] for h in hdr]
    if labels != list(range(1, len(hdr) + 1)):
        errs.append("%s: labels %s are not 1 to %d in order" % (HEADER, labels, len(hdr)))
    if len(set(h[1] for h in hdr)) != len(hdr):
        errs.append("%s: a name used twice" % HEADER)
    for i in range(max(len(hdr), len(spec))):
        h = hdr[i] if i < len(hdr) else None
        s = spec[i] if i < len(spec) else None
        if not h or not s:
            errs.append("register and 3b differ in length: %d against %d" % (len(hdr), len(spec)))
            break
        if (h[0], h[1], h[2], h[3]) != (s[0], s[1], s[2], s[3]):
            errs.append("AX-%d: register %s %s rows %s, 3b AX-%d %s %s rows %s"
                        % (h[0], h[1], STATES[h[2]], h[3], s[0], s[1], STATES[s[2]], s[3]))
    # 2
    allrows = [r for h in hdr for r in h[3]]
    if len(allrows) != len(set(allrows)):
        errs.append("%s: a map row in two families" % HEADER)
    if set(allrows) != listed:
        errs.append("the families' map rows %s are not the map's automatic rows %s" % (sorted(allrows), sorted(listed)))
    # 4
    files = src["files"]
    for s in spec:
        if s[2] == "IN_CODE" and not s[4]:
            errs.append("%s 3b: AX-%d is signed today and names no file" % (SPEC, s[0]))
        if s[2] == "PLANNED" and s[4]:
            errs.append("%s 3b: AX-%d is planned and names files" % (SPEC, s[0]))
        for f in s[4]:
            if f not in files:
                errs.append("%s 3b: AX-%d names %s, which does not exist" % (SPEC, s[0], f))
            elif "GZ_AX_LABEL(%s)" % s[1] not in files[f]:
                errs.append("%s: no GZ_AX_LABEL(%s), which 3b's AX-%d names it for" % (f, s[1], s[0]))
    # 5
    in_code = set(h[1] for h in hdr if h[2] == "IN_CODE")
    for path, name in src["uses"]:
        if name not in in_code:
            errs.append("%s: GZ_AX_LABEL(%s) is not a family signed today" % (path, name))
    # 7, 9
    check_sites(src, hdr, errs)
    # 11
    check_guards(src, hdr, errs)
    return errs


def load(root):
    def rd(p):
        with open(os.path.join(root, p), encoding="utf-8") as f:
            return f.read()
    src = {"header": rd(HEADER), "spec": rd(SPEC), "map": rd(MAP), "uses": code_labels(root), "files": {},
           "scan": scan_tree(root), "prims": rd(PRIMS), "reach": rd(REACH), "sitefiles": {}}
    for line in src["spec"].splitlines():
        m = re.match(r"\| `([a-z][a-z0-9_/.-]*\.c)` `\w+` \|", line)
        if m and os.path.isfile(os.path.join(root, m.group(1))):
            src["sitefiles"][m.group(1)] = rd(m.group(1))
    for line in src["spec"].splitlines():
        if line.startswith("| AX-"):
            for f in re.findall(r"`([a-z][a-z0-9_/.-]*\.[ch])`", line):
                p = os.path.join(root, f)
                if os.path.isfile(p):
                    src["files"][f] = rd(f)
    return src


def selftest(root):
    base = load(root)
    errs = check(base, root)
    if errs:
        return errs
    faults = []

    def fault(name, key, old, new, count=1):
        if old not in base[key]:
            faults.append("selftest: fault %s cannot be made (%r not found)" % (name, old))
            return
        s = dict(base)
        s[key] = base[key].replace(old, new, count)
        if not check(s, root):
            faults.append("selftest: fault %s was not refused" % name)

    fault("header-state", "header", 'X(7, LATE, GZ_AX_ST_PLANNED', 'X(7, LATE, GZ_AX_ST_IN_CODE')
    fault("header-row-dropped", "header", '    X(16, HOST_SWEEP, GZ_AX_ST_PLANNED, "30")', "")
    fault("header-map-row", "header", 'X(5, PAYOUT, GZ_AX_ST_IN_CODE, "3 5")', 'X(5, PAYOUT, GZ_AX_ST_IN_CODE, "5")')
    fault("spec-state", "spec", "| **planned, not signed** | — |", "| **signed today** | — |")
    fault("spec-label", "spec", "`GZ_AX_COVER`", "`GZ_AX_COVERS`")
    fault("spec-rule", "spec", RULE, "An automatic pre-signed spend is allowed.")
    fault("map-row-added", "map", "**Automatic rows:** 1, 2,", "**Automatic rows:** 1, 2, 4,")
    fault("map-row-missing", "map", ", 30.\n", ".\n")
    fault("map-holder-host", "map", "| Ph only (never in a file", "| Ph, H (never in a file")
    fault("site-row-dropped", "spec", "| `signer/round.c` `gz_sg_partial` |", "| `signer/round.c` `gz_sg_partial_x` |")
    fault("site-family-planned", "spec", "| `signer/round.c` `gz_sg_partial` |", "| `signer/round.c` `gz_sg_partial` | AX-7 |")
    fault("site-unregistered", "spec", "| AX-11, AX-17 |", "| — |")
    s = dict(base)
    s["signers"] = reach_of(base, parse_sites(base["spec"], []), [])["sites"] | {("signer/new.c", "gz_sg_new_ladder")}
    if not check(s, root):
        faults.append("selftest: a new signing function outside 3b.1 was not refused")
    s = dict(base)
    s["sitefiles"] = {k: v.replace("GZ_AX_LABEL(DISTRIBUTION)", "") for k, v in base["sitefiles"].items()}
    if not check(s, root):
        faults.append("selftest: a signing site without its family's label was not refused")
    s = dict(base)
    s["uses"] = base["uses"] + [("core/x.c", "LATE")]
    if not check(s, root):
        faults.append("selftest: a label of a planned family was not refused")
    s = dict(base)
    s["files"] = {k: v.replace("GZ_AX_LABEL(PENALTY)", "") for k, v in base["files"].items()}
    if not check(s, root):
        faults.append("selftest: a file without its label was not refused")
    # 11: 3b.2 against the code
    fault("guard-row-dropped", "spec", "| **AX-11** `signer/chan_sign.c` `gz_sg_ch_sign_other` |",
          "| **AX-12** `signer/chan_sign.c` `gz_sg_ch_sign_other` |")
    fault("guard-admit-claimed", "spec", "| **AX-11** `signer/chan_sign.c` `gz_sg_ch_sign_other` | **none: always allowed by construction** |",
          "| **AX-11** `signer/chan_sign.c` `gz_sg_ch_sign_other` | **admit**, first |")
    fault("guard-admit-denied", "spec", "| **AX-1** `signer/chan_sign.c` `gz_sg_ch_penalties` | **admit**, first |",
          "| **AX-1** `signer/chan_sign.c` `gz_sg_ch_penalties` | **none: always allowed by construction** |")
    fault("guard-check-absent", "spec", "`sg_ch_point_of`, `gz_ch_penalties` →", "`sg_ch_point_of`, `gz_ch_penalty_judge` →")
    fault("guard-check-late", "spec", "`ch_state_ok`, `sg_ch_point_of`, `gz_ch_penalties` →",
          "`ch_state_ok`, `sg_ch_point_of`, `gz_ch_penalty_finalize` →")
    fault("guard-target-late", "spec", "`gz_ch_build_commitment`, `ch_msg` → `ch_nonce`",
          "`gz_ch_build_commitment`, `ch_msg` → `secp256k1_musig_partial_sign`")
    fault("guard-site-automatic", "spec", "| `signer/chan_sign.c` `gz_sg_ch_complete` | the member's own commitment, completed when it broadcasts it (row 8) | both, each its own | — | no:",
          "| `signer/chan_sign.c` `gz_sg_ch_complete` | the member's own commitment, completed when it broadcasts it (row 8) | both, each its own | AX-11 | **yes**:")
    # the code moved under the table: the admit after the first signature, a content check gone, a new admit
    def code_fault(name, f, old, new):
        text = base["sitefiles"].get(f)
        if text is None or old not in text:
            faults.append("selftest: fault %s cannot be made" % name)
            return
        s2 = dict(base)
        s2["scan"] = scan_tree(root, {f: text.replace(old, new, 1)}, base["scan"])
        if not [e for e in check(s2, root) if e.startswith("3b.2 ")]:
            faults.append("selftest: fault %s was not refused by check 11" % name)

    code_fault("guard-code-check-removed", "signer/chan_sign.c",
               "    e = ch_state_ok(sg, ch, st);\n    if (e != GZ_SG_OK) return e;\n    other = ", "    other = ")
    code_fault("guard-code-admit-removed", "signer/chan_sign.c",
               "    if (gz_sg_ax_admit(GZ_AX_CLAIM) != GZ_SG_OK) return GZ_SG_E_AX_FAMILY;", "")
    code_fault("guard-code-admit-added", "signer/chan_sign.c",
               "    e = ch_msg(ch, st, c, msg);", "    e = gz_sg_ax_admit(GZ_AX_HOST_COMMIT);\n    e = ch_msg(ch, st, c, msg);")
    code_fault("guard-code-open-unchecked", "signer/round.c", "!sg_def_same(sg, in->def) ||", "")
    # 9: the audit's probes and the further ways round a scan by name: each refused, for its own reason
    for name, what, ok, why in run_probes(root, base):
        if not ok:
            faults.append("selftest: probe %s (%s) was not refused as required: %s" % (name, what, why))
    return faults


# ---------------------------------------------------------------------------------------------------------------
# 10: the linked programs (ctest ax_register_linked; it reads the build, so it runs after it). Check 9 reads
# source; this reads what the linker was given, as tools/check-diag-io.sh does (each target's link.txt, the
# objects' undefined symbols by nm -u):
#   - a program is a test program when one of its own objects is built from a TEST_ONLY folder; every other
#     program is a product program, and no object in a product program's link (its own, or a member of a library
#     it links) may be built from a TEST_ONLY folder. This is the proof behind check 9 leaving those folders out;
#   - every secp256k1_* symbol a product program's objects need is classified in tools/ax-sign-primitives.txt;
#   - an object's undefined symbols that are names of check 9's closure must be names check 9 saw its source file
#     refer to. A build flag, generated code, or any spelling the token scan cannot read then shows as an object
#     that needs a signing symbol its source does not name;
#   - an object in a product program that is built from no scanned file (generated code) needs none of them.
def run_nm(nm, objs):
    """{object: set of undefined symbols}, or raises OSError."""
    import subprocess
    out = {}
    objs = sorted(objs)
    for i in range(0, len(objs), 200):
        part = objs[i:i + 200]
        p = subprocess.run([nm, "-A", "-u", "--"] + part, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           universal_newlines=True)
        if p.returncode != 0:
            raise OSError("nm failed: " + p.stderr.strip()[:300])
        for o in part:
            out[o] = set()
        for line in p.stdout.splitlines():
            head, _, rest = line.partition(": ")
            sym = rest.split()[-1] if rest.split() else ""
            if head in out and sym:
                out[head].add(sym.split("@")[0])
    return out


def read_links(build):
    """(programs, archives) from every link.txt: {output: (own objects, archives)}, {archive: members}."""
    programs, archives = {}, {}
    for dp, dn, fn in os.walk(build):
        # a folder below the build with its own CMakeCache.txt is another build, made by a test while it runs
        # (the oracle's bypass check builds one from copied sources): its programs are not this build's, and
        # reading them would make the result depend on which tests ran before this one
        dn[:] = [d for d in dn if not os.path.isfile(os.path.join(dp, d, "CMakeCache.txt"))]
        if "link.txt" not in fn or os.path.basename(os.path.dirname(dp)) != "CMakeFiles":
            continue
        base = os.path.dirname(os.path.dirname(dp))
        with open(os.path.join(dp, "link.txt"), encoding="utf-8", errors="replace") as f:
            first = f.readline().split()
        if not first:
            continue
        path = lambda x: os.path.normpath(os.path.join(base, x))
        objs = [path(x) for x in first if x.endswith((".o", ".obj"))]
        if os.path.basename(first[0]).endswith("ar") and len(first) >= 3:
            archives[path(first[2])] = objs
        elif "-o" in first and first.index("-o") + 1 < len(first):
            libs = [path(x) for x in first if x.endswith(".a")]
            programs[path(first[first.index("-o") + 1])] = (objs, libs)
    return programs, archives


def gather_linked(root, build, nm="nm"):
    """What the build links: (errors, {"product": {object: program}, "source": {object: file or None},
    "undefined": {object: symbols}, "names": [product programs]}). Third-party objects (the build's _deps) left out."""
    import json
    cc = os.path.join(build, "compile_commands.json")
    if not os.path.isfile(cc):
        return ["%s: no compile_commands.json: not a configured build" % build], None
    with open(cc, encoding="utf-8") as f:
        entries = json.load(f)
    source = {}
    for e in entries:
        rel = os.path.relpath(os.path.realpath(e["file"]), os.path.realpath(root)).replace(os.sep, "/")
        rel = None if rel.startswith("../") else rel
        # the object: "output" is given from the top of the build, the command's -o from the entry's directory
        if e.get("output"):
            source[os.path.normpath(os.path.join(build, e["output"]))] = rel
        m = re.search(r"\s-o\s+(\S+)", e.get("command", ""))
        if m:
            source[os.path.normpath(os.path.join(e["directory"], m.group(1)))] = rel
    programs, archives = read_links(build)
    if not programs:
        return ["%s: no link.txt of any program (the check reads the Makefile generator's link lines)" % build], None
    deps = os.path.join(os.path.realpath(build), "_deps") + os.sep
    third = lambda o: os.path.realpath(o).startswith(deps)
    product = {}
    names = []
    for prog in sorted(programs):
        own, libs = programs[prog]
        if own and all(third(o) for o in own):
            continue                    # a third-party library's own tool or test
        if any(source.get(o) is not None and source[o].startswith(TEST_ONLY) for o in own):
            continue                    # a test program: one of its own objects is built from a test-only folder
        names.append(os.path.basename(prog))
        for o in own:
            product.setdefault(o, os.path.basename(prog))
        for a in libs:
            for o in archives.get(a, ()):
                product.setdefault(o, os.path.basename(prog))
    product = dict((o, p) for o, p in product.items() if not third(o))
    missing = sorted(o for o in product if not os.path.isfile(o))
    if missing:
        return ["%s is on the link line of %s and is not built: build every target first"
                % (os.path.relpath(o, build), product[o]) for o in missing[:5]], None
    try:
        undefined = run_nm(nm, product)
    except OSError as e:
        return ["nm cannot read the objects: %s" % e], None
    return [], {"product": product, "source": dict((o, source.get(o)) for o in product), "undefined": undefined,
                "names": names, "build": build}


def judge_linked(data, src):
    errs = []
    if "gazpacho" not in data["names"]:
        errs.append("the program gazpacho is not among the product programs found (%d): is the build complete?"
                    % len(data["names"]))
    r = reach_of(src, parse_sites(src["spec"], []), [])
    prims = parse_prims(src["prims"], [])
    scanned = src["scan"]
    seen = set()
    for o in sorted(data["product"]):
        s = data["source"].get(o)
        where = "%s (in %s)" % (s or os.path.relpath(o, data["build"]), data["product"][o])
        if s is not None and s.startswith(TEST_ONLY) and s not in LINKED_TEST_FILES:
            if s not in seen:
                errs.append("%s: a file of a test-only folder is linked into a product program, and check 9 does "
                            "not read those folders (move it, or name it in LINKED_TEST_FILES so that it is read)"
                            % where)
            seen.add(s)
            continue
        for sym in sorted(data["undefined"][o]):
            if LIB_NAME.match(sym) and sym not in prims and (s, sym) not in seen:
                errs.append("%s needs %s, which %s does not classify" % (where, sym, PRIMS))
                seen.add((s, sym))
            if sym not in r["names"] or (s is not None and s.startswith(IMPORTED)):
                continue
            if s is None or s not in scanned:
                if (o, sym) not in seen:
                    errs.append("%s needs %s, which reaches a signature, and is built from no file check 9 reads"
                                % (where, sym))
                seen.add((o, sym))
            elif sym not in r["file_refs"].get(s, ()) and (s, sym) not in seen:
                errs.append("%s needs %s, which reaches a signature, and its source names no such thing: a build "
                            "flag, generated code or a spelling the scan cannot read" % (where, sym))
                seen.add((s, sym))
    return errs


def check_linked(root, build, src, nm="nm"):
    """10, then the same build's facts with one fault at a time, each of which must be refused."""
    errs, data = gather_linked(root, build, nm)
    if errs:
        return errs
    errs = judge_linked(data, src)
    if errs:
        return errs

    def fault(name, expect, **change):
        d = dict(data)
        for k, v in change.items():
            d[k] = dict(data[k])
            d[k].update(v)
        if not [e for e in judge_linked(d, src) if expect in e]:
            errs.append("selftest: linked fault %s was not refused" % name)

    obj = lambda f: next((o for o in sorted(data["product"]) if data["source"].get(o) == f), None)
    lobby, signer = obj("core/tree/model.c"), obj("signer/chan_sign.c")
    if not lobby or not signer:
        return ["selftest: the objects of core/tree/model.c and signer/chan_sign.c are not in a product program"]
    fault("test-folder-linked", "a file of a test-only folder is linked into a product program",
          source={lobby: "signer/tests/ax_probe.c"})
    fault("unclassified-symbol", "needs secp256k1_frost_partial_sign, which",
          undefined={lobby: data["undefined"][lobby] | {"secp256k1_frost_partial_sign"}})
    fault("unseen-signing-symbol", "needs gz_sg_ch_penalties, which reaches a signature, and its source names no such",
          undefined={lobby: data["undefined"][lobby] | {"gz_sg_ch_penalties"}})
    fault("unseen-primitive", "needs secp256k1_schnorrsig_sign32, which reaches a signature, and its source names no",
          undefined={lobby: data["undefined"][lobby] | {"secp256k1_schnorrsig_sign32"}})
    fault("generated-code-signs", "is built from no file check 9 reads",
          source={signer: None})
    d = dict(data)
    d["names"] = [n for n in data["names"] if n != "gazpacho"]
    if not judge_linked(d, src):
        errs.append("selftest: a build without the program was not refused")
    if not errs:
        print("ax_register_linked: %d product programs, %d of their objects read; 6 faults refused"
              % (len(data["names"]), len(data["product"])))
    return errs


# The probes of the second-opinion audit of #382 (M-1, its probe table), each a change to a copy of the tree that the
# check before this one passed unseen, and further ways round a scan by name. Every one must be refused, and for the
# reason given. (name, what is injected, {file: (anchor or None, text)}, a piece of the finding it must raise):
# with anchors (each found after the one before) the text goes in after the last; without, it is appended, or the
# file is new.
P_SIG = "unsigned char *sig, const unsigned char *m, const secp256k1_keypair *kp"
PROBES = (
    ("P1", "a second secp256k1_schnorrsig_sign32 call, on a new message, inside gz_sg_ch_sign_other (a listed row)",
     {"signer/chan_sign.c": (("\ngz_sg_err_t gz_sg_ch_sign_other(", "\n{\n"),
                             "    { unsigned char ax_probe_sig[64], ax_probe_msg[32] = {0}; secp256k1_keypair ax_probe_kp;\n"
                             "      secp256k1_schnorrsig_sign32(sg->cfg.secp, ax_probe_sig, ax_probe_msg, &ax_probe_kp, NULL); }\n")},
     "gz_sg_ch_sign_other references secp256k1_schnorrsig_sign32 2 times, tools/ax-signing-reach.txt pins 1"),
    ("P2", "a new signer function calling the deprecated name secp256k1_schnorrsig_sign",
     {"signer/chan_sign.c": (None, "\nint ax_probe_p2(secp256k1_context *c, %s)\n{\n"
                                   "    return secp256k1_schnorrsig_sign(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "ax_probe_p2 signs (secp256k1_schnorrsig_sign)"),
    ("P3", "a new signer function whose signing call is on a line that starts with a comment",
     {"signer/chan_sign.c": (None, "\nint ax_probe_p3(secp256k1_context *c, %s)\n{\n"
                                   "    /* a comment first */ return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n"
                                   % P_SIG)},
     "ax_probe_p3 signs (secp256k1_schnorrsig_sign32)"),
    ("P4", "a new signer function that signs through a function pointer",
     {"signer/chan_sign.c": (None, "\nint ax_probe_p4(secp256k1_context *c, %s)\n{\n"
                                   "    int (*f)(const secp256k1_context *, unsigned char *, const unsigned char *,\n"
                                   "             const secp256k1_keypair *, const unsigned char *) = secp256k1_schnorrsig_sign32;\n"
                                   "    return f(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "ax_probe_p4 signs (secp256k1_schnorrsig_sign32)"),
    ("P4-macro", "a macro alias of the signing call, and a new function that uses it",
     {"signer/chan_sign.c": (None, "\n#define AX_PROBE_SIGN secp256k1_schnorrsig_sign32\n"
                                   "int ax_probe_p4m(secp256k1_context *c, %s)\n{\n"
                                   "    return AX_PROBE_SIGN(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "macro AX_PROBE_SIGN names secp256k1_schnorrsig_sign32: an alias"),
    ("P4-table", "a file-scope table of function pointers holding the signing call",
     {"signer/chan_sign.c": (None, "\nstatic int (*const ax_probe_tbl[])(const secp256k1_context *, unsigned char *,\n"
                                   "    const unsigned char *, const secp256k1_keypair *, const unsigned char *) =\n"
                                   "    {secp256k1_schnorrsig_sign32};\n")},
     "object ax_probe_tbl names secp256k1_schnorrsig_sign32: an alias"),
    ("P5", "a new function, in a new file, that calls an existing row (gz_sg_ch_penalties)",
     {"program/ax_probe_p5.c": (None, "#include \"gazpacho/signer_channel.h\"\n"
                                      "int ax_probe_p5(gz_signer_t *sg, const gz_sg_ch_pen_req_t *rq, gz_sg_ch_pen_t *o)\n{\n"
                                      "    return gz_sg_ch_penalties(sg, rq, o);\n}\n")},
     "program/ax_probe_p5.c ax_probe_p5 reaches a signature (through gz_sg_ch_penalties) and is not pinned"),
    ("P5-second-call", "a second call of gz_sg_partial inside its one caller (a new use of a listed row)",
     {"program/rsigner.c": (("\nstatic int rs_partial(", "\n{\n"), "    (void)gz_sg_partial(0, 0, 0, 0, 0, 0);\n")},
     "rs_partial references gz_sg_partial 2 times, tools/ax-signing-reach.txt pins 1"),
    ("P6-vectors", "a signing function in a new folder named vectors/ under signer/",
     {"signer/vectors/ax_probe_p6.c": (None, "int ax_probe_p6(secp256k1_context *c, %s)\n{\n"
                                             "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "signer/vectors/ax_probe_p6.c ax_probe_p6 signs"),
    ("P6-tests", "a signing function in a new folder named tests/ under core/",
     {"core/tests/ax_probe_p6.c": (None, "int ax_probe_p6t(secp256k1_context *c, %s)\n{\n"
                                         "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "core/tests/ax_probe_p6.c ax_probe_p6t signs"),
    ("P7", "the audit's control: a plain new function calling secp256k1_schnorrsig_sign32",
     {"signer/chan_sign.c": (None, "\nint ax_probe_p7(secp256k1_context *c, %s)\n{\n"
                                   "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "ax_probe_p7 signs (secp256k1_schnorrsig_sign32)"),
    ("X1-paste", "the signing call spelled by token pasting",
     {"signer/chan_sign.c": (None, "\n#define AX_PROBE_CAT(x) secp256k1_schnorrsig_##x\n"
                                   "int ax_probe_x1(secp256k1_context *c, %s)\n{\n"
                                   "    return AX_PROBE_CAT(sign32)(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "macro AX_PROBE_CAT pastes \"secp256k1_schnorrsig_\""),
    ("X1-paste-params", "a macro that pastes two parameters, which can spell the signing call",
     {"signer/chan_sign.c": (None, "\n#define AX_PROBE_CAT2(a, b) a##b\n"
                                   "int ax_probe_x1b(secp256k1_context *c, %s)\n{\n"
                                   "    return AX_PROBE_CAT2(secp256k1_schnorrsig_, sign32)(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "macro AX_PROBE_CAT2 pastes two of its parameters"),
    ("X2-asm-alias", "the signing call under another name, by an asm label",
     {"signer/chan_sign.c": (None, "\nextern int ax_probe_other_name(const secp256k1_context *, unsigned char *,\n"
                                   "    const unsigned char *, const secp256k1_keypair *, const unsigned char *)\n"
                                   "    __asm__(\"secp256k1_schnorrsig_sign32\");\n"
                                   "int ax_probe_x2(secp256k1_context *c, %s)\n{\n"
                                   "    return ax_probe_other_name(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "holds the name secp256k1_schnorrsig_sign32 in a string"),
    ("X3-inline-header", "a static inline helper in a new header that signs",
     {"signer/ax_probe_helper.h": (None, "static inline int ax_probe_x3(secp256k1_context *c, %s)\n{\n"
                                         "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "signer/ax_probe_helper.h ax_probe_x3 signs"),
    ("X4-wrapper-elsewhere", "a wrapper of a listed row in another folder, and its caller",
     {"ports/net/ax_probe_x4.c": (None, "int ax_probe_x4(void *sg, void *a, void *b)\n{\n"
                                        "    return gz_sg_sign_envelope(sg, a, b);\n}\n"
                                        "int ax_probe_x4_caller(void *sg) { return ax_probe_x4(sg, 0, 0); }\n")},
     "ports/net/ax_probe_x4.c ax_probe_x4_caller reaches a signature (through ax_probe_x4) and is not pinned"),
    ("X5-unclassified", "a call of a crypto-library function the classification does not hold",
     {"signer/chan_sign.c": (None, "\nint ax_probe_x5(secp256k1_context *c, unsigned char *sig)\n{\n"
                                   "    return secp256k1_frost_partial_sign(c, sig, 0, 0, 0, 0, 0);\n}\n")},
     "secp256k1_frost_partial_sign, which tools/ax-sign-primitives.txt does not classify"),
    ("X6-conditional", "a signing call in the #else arm of a conditional inside a function that reaches no signature",
     {"ports/net/ax_probe_x6.c": (None, "int ax_probe_x6(secp256k1_context *c, %s)\n{\n#ifdef AX_PROBE_NEVER\n"
                                        "    return 0;\n#else\n"
                                        "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n#endif\n}\n" % P_SIG)},
     "ports/net/ax_probe_x6.c ax_probe_x6 signs"),
    ("X7-nonce", "a new function that generates a MuSig2 signing nonce",
     {"core/tree/ax_probe_x7.c": (None, "int ax_probe_x7(secp256k1_context *c, void *a, void *b, unsigned char *s)\n{\n"
                                        "    return secp256k1_musig_nonce_gen(c, a, b, s, 0, 0, 0, 0);\n}\n")},
     "core/tree/ax_probe_x7.c ax_probe_x7 signs (secp256k1_musig_nonce_gen)"),
)


def run_probes(root, base):
    """[(name, what, refused, finding or why not)] for every probe, each over the scan of the real tree."""
    out = []
    for name, what, files, expect in PROBES:
        overlay = {}
        made = True
        for f, (anchor, text) in files.items():
            p = os.path.join(root, f)
            old = ""
            if os.path.isfile(p):
                with open(p, encoding="utf-8") as fh:
                    old = fh.read()
            at = 0
            for a in anchor or ():
                at = old.find(a, at)
                if at < 0:
                    break
                at += len(a)
            if anchor is None:
                overlay[f] = old + text
            elif at >= 0:
                overlay[f] = old[:at] + text + old[at:]
            else:
                made = False
        if not made:
            out.append((name, what, False, "the probe cannot be made (its anchor is gone)"))
            continue
        s = dict(base)
        s.pop("memo", None)
        s["scan"] = scan_tree(root, overlay, base["scan"])
        errs = check(s, root)
        hit = [e for e in errs if expect in e]
        if hit:
            out.append((name, what, True, hit[0]))
        elif errs:
            out.append((name, what, False, "refused, but not for the expected reason: " + errs[0]))
        else:
            out.append((name, what, False, "PASS (unseen)"))
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    root = os.path.abspath(args[0]) if args else os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    if "--write-reach" in sys.argv:
        # for the person whose change adds or removes a signing path: write the pins, then review the diff
        if not os.path.isfile(os.path.join(root, REACH)):
            with open(os.path.join(root, REACH), "w", encoding="utf-8") as f:
                f.write("")
        src = load(root)
        r = reach_of(src, parse_sites(src["spec"], []), [])
        with open(os.path.join(root, REACH), "w", encoding="utf-8", newline="\n") as f:
            f.write(format_reach(r["pins"]))
        print("wrote %s: %d nodes" % (REACH, len(r["pins"])))
        return 0
    if "--linked" in sys.argv:
        # check 10: ROOT BUILD_DIR [NM]
        if len(args) < 2:
            print("usage: check-ax-register.py ROOT BUILD_DIR [NM] --linked")
            return 2
        src = load(root)
        errs = check(src, root) or check_linked(root, os.path.abspath(args[1]), src, args[2] if len(args) > 2 else "nm")
        for e in errs:
            print("FAIL " + e)
        if errs:
            return 1
        print("PASS")
        return 0
    if "--probes" in sys.argv:
        # the table of the pull request: every probe and the finding that refuses it
        res = run_probes(root, load(root))
        for name, what, ok, why in res:
            print("%-18s %s\n    %s: %s" % (name, what, "FAIL, as required" if ok else "NOT REFUSED", why))
        return 0 if all(r[2] for r in res) else 1
    errs = selftest(root) if "--selftest" in sys.argv else check(load(root), root)
    for e in errs:
        print("FAIL " + e)
    if errs:
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
