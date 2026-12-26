#!/usr/bin/env python3
"""ax_register: the register of automatic pre-signed spends cannot drift.

    python3 -I tools/check-ax-register.py [ROOT] [--selftest]
    python3 -I tools/check-ax-register.py ROOT BUILD_DIR [NM] --linked     (check 10, after the build)
    python3 -I tools/check-ax-register.py [ROOT] --probes                   (each probe and the finding that refuses it)
    python3 -I tools/check-ax-register.py [ROOT] --write-reach              (rewrite tools/ax-signing-reach.txt)
    python3 -I tools/check-ax-register.py ROOT BUILD_DIR [NM] --write-objects  (rewrite the two files of check 10)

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
  9. the reach scan (see "9:" in the code): every name of the crypto libraries the tree uses is classified in
     tools/ax-sign-primitives.txt (sign, nonce, secret, other); every function, macro and file-scope object from
     which a sign or nonce primitive can be reached, through any chain of references, is pinned in
     tools/ax-signing-reach.txt with the count of its references to each callee, how each is made (a call, or a
     registered store into a port), the ports' consumers, the loops, and a hash of each signing site's body;
     aliases, pointers to primitives, names in strings, pasting, alias and weak attributes, pragmas, asm, symbol
     lookups and files the scan does not read are refused.
 10. the linked programs (--linked; ctest ax_register_linked; see "10:" in the code): every object of every pinned
     product program is read or the check fails; nothing check 9 did not read is compiled into one; every symbol
     needed from a crypto library is classified; and the references to signing symbols are counted in the machine
     code (relocations of each object compiled again without optimisation) and pinned in
     tools/ax-signing-objects.txt, with the global symbols of those objects in tools/ax-object-symbols.txt.
 11. 3b.2, what stands before each automatic signature (audit of #382, M-2): its
     rows are the automatic (site, family) pairs of 3b.1; in each function a row
     names, every content check named occurs before the target, the row's first
     target being its function's first signing step; a row that says "admit"
     names its admit and its family's constant; a row that says "none" has no
     admit of its family in the functions it names (see check_guards).
 (Number 8 is left for the journal sites of pull request #388, which adds it.)
--selftest runs the check, then the same sources with one fault at a time, each of
which must be refused, the probes of the audit (PROBES) among them. Exit 0 and "PASS",
or 1 with every finding. Standard library only (--linked also runs nm, ar, readelf and the compiler).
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
# 9: the reach scan (second-opinion audit of #382, M-1; fix round 1 of #422). Check 7 found signing functions by a
# fixed list of call names, line by line, in five named folders; a second call in a listed function, another
# spelling of the library call, a call on a comment-led line, a function pointer or macro alias, a new caller of a
# listed function and any folder called tests or vectors all passed it. This scan has no list of call names and no
# folder names:
#   - every .c, .h and .inc file of the tree is read, except the build output at the root, .git and the exact
#     folders of TEST_ONLY (check 10 proves, on the linked programs and their dependency files, that nothing of
#     those folders, and no file this scan does not read, is in a product program);
#   - comments are removed, lines spliced, and the text cut into C's tokens by the longest match, as the compiler
#     does ("n-->f()" is "n", "--", ">", "f"); digraphs are read as what they stand for, trigraphs are refused;
#     every function body, macro body and file-scope object with an initialiser is a node; every identifier token
#     in a node that is not a member name is a reference, and a member name after "." or "->" is a member reference;
#   - the signature primitives are not listed by this tool: tools/ax-sign-primitives.txt classifies EVERY name of
#     the crypto libraries the tree uses as sign, nonce, secret or other, and a name it does not classify fails;
#     the imported library's signing functions are derived (every function of IMPORTED that reaches a primitive);
#   - a node that references a sign or nonce primitive, or a node that reaches one, reaches one: the closure is
#     every caller, transitively. Every node of it is pinned in tools/ax-signing-reach.txt with the exact count of
#     its references to each callee, so a new call, a new caller or a new alias is a changed line of that file;
#   - a reference to anything of the closure must be a direct call (the name, then "("). The one other use that is
#     admitted is a store into a named struct member (x->m = f, .m = f, or a place in a file-scope table whose type
#     is read): it is pinned as "ptr:f>member:m", the member becomes a signing port, and EVERY reference to a member
#     of that name, in any file, is pinned as "member:m" in the function that makes it: those are the port's
#     consumers. Any other use (an argument, a cast, a return, a local pointer) is refused outright;
#   - PORT_MEMBERS are signing ports whatever is stored in them (the key hooks);
#   - inside a pinned function, the references that stand inside a loop (for, while, do, a backward goto) are pinned
#     as "loop:callee", a reference to itself as "self:name"; each 3b.1 site also pins "tokens:" and a hash of its
#     whole token sequence, so any edit of a function that signs is a changed line;
#   - references to a secret primitive (a secret key's arithmetic: what a signature can be made from by hand) are
#     pinned by count in whatever function makes them; they need no row;
#   - refused outright in product files: an alias of a primitive (macro or file-scope object), a name of the
#     closure in a string (adjacent literals joined), a use at file scope, token pasting that could spell a name of
#     the closure, the attributes alias, weak, weakref and ifunc, "[[" attributes, #pragma other than once,
#     _Pragma, asm outside ASM_SITES, dlsym, dlvsym and dlopen, __OPTIMIZE__ and its kin (check 10 compiles without
#     optimisation), and an #include of a file that is not .h, .inc or .c or that is named by a macro.
TEST_ONLY = ("tests/", "signer/tests/", "ports/chain/tests/", "ports/chain/electrum/tests/",
             "ports/storage/crypto/tests/", "wallet/tests/", "wallet/tx/tests/", "sim/")
# Files of a TEST_ONLY folder that a product program links or includes (the test builds of the programs): read
# like any other file. Check 10 fails on a linked or included file of those folders that is not here.
LINKED_TEST_FILES = ("signer/tests/standin_hold.c", "signer/tests/standin_hold.h", "tests/program/test_wrap.c",
                     "wallet/tests/tool_faults.c")
IMPORTED = ("core/superscalar/",)
PRIMS = "tools/ax-sign-primitives.txt"
REACH = "tools/ax-signing-reach.txt"
CLASSES = ("sign", "nonce", "secret", "other")
# The names of the crypto libraries, by their prefixes (check 10 holds the exact rule: every symbol a product
# object needs from a crypto library is classified). secp256k1; OpenSSL's libcrypto; libsodium.
LIB_NAME = re.compile(r"(?:secp256k1_|EVP_|ECDSA_|ECDH_|EC_|ED25519_|ED448_|X25519_|RSA_|DSA_|DH_|BN_|HMAC|CMAC_|"
                      r"RAND_|SHA\d+|OSSL_|OPENSSL_|CRYPTO_|PKCS\d+_|X509_|PEM_|SSL_|d2i_|i2d_|crypto_(?:sign|box|scalarmult|auth|"
                      r"aead|secretbox|secretstream|pwhash|generichash|kdf|kx|core|onetimeauth|stream|shorthash|"
                      r"hash|verify)|sodium_|randombytes)\w*\Z")
# Struct members that are signing ports whatever the scan sees stored in them: the key hooks' signing calls
# (tools/check-signer-boundary.sh counts the same members outside signer/).
PORT_MEMBERS = ("sign",)
# The asm statements of the tree: (file, node) and the count; each must have the empty template "".
# Functions outside the tree that a function reaching a signature may be handed to (a thread's start).
PTR_TAKERS = ("pthread_create",)
ASM_SITES = {("program/test_work.h", "macro:GZP_TEST_BARRIER_"): 1, ("ports/storage/crypto/sc_pass.c", "value_barrier"): 1}
C_COMMENT = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
# C's punctuators, the longest first (maximal munch), digraphs among them
C_TOKEN = re.compile(r'(?P<id>[A-Za-z_]\w*)|(?P<str>"(?:\\.|[^"\\\n])*")|(?P<chr>\'(?:\\.|[^\'\\\n])*\')'
                     r'|(?P<num>\.?\d(?:[eEpP][+-]|[\w.])*)'
                     r'|(?P<op>%:%:|\.\.\.|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|\#\#|<:|:>|<%|%>|%:'
                     r'|[^\s\w])')
C_DIGRAPH = {"<%": "{", "%>": "}", "<:": "[", ":>": "]", "%:": "#", "%:%:": "##"}
C_TRIGRAPH = re.compile(r"\?\?[=/'()!<>-]")
C_ATTR = re.compile(r"__attribute__|__attribute|__asm__|__asm|asm|__declspec|[A-Z][A-Z0-9_]*\Z")
C_KEYWORDS = frozenset("if for while switch return sizeof do else case default goto break continue".split())
C_BAD_ATTR = frozenset("alias __alias__ weak __weak__ weakref __weakref__ ifunc __ifunc__".split())
C_BAD_NAME = frozenset("dlsym dlvsym dlopen _Pragma __OPTIMIZE__ __OPTIMIZE_SIZE__ __NO_INLINE__".split())
C_ASM = frozenset(("asm", "__asm__", "__asm"))


def c_group_end(t, i):
    """The index of the bracket that closes the one at t[i] (any of ( [ {), or len(t) - 1."""
    d = 0
    while i < len(t):
        v = t[i][1]
        if v in ("(", "[", "{"):
            d += 1
        elif v in (")", "]", "}"):
            d -= 1
            if d <= 0:
                return i
        i += 1
    return len(t) - 1


def c_stmt_end(t, i):
    """The index of the last token of the statement that starts at t[i]."""
    if i >= len(t):
        return len(t) - 1
    v = t[i][1]
    if v == "{":
        return c_group_end(t, i)
    if v in ("if", "for", "while", "switch") and i + 1 < len(t) and t[i + 1][1] == "(":
        e = c_stmt_end(t, c_group_end(t, i + 1) + 1)
        if v == "if" and e + 1 < len(t) and t[e + 1][1] == "else":
            e = c_stmt_end(t, e + 2)
        return e
    if v == "do":
        e = c_stmt_end(t, i + 1)
        if e + 2 < len(t) and t[e + 1][1] == "while":
            e = c_group_end(t, e + 2)
        return min(e + 1, len(t) - 1)
    while i < len(t):
        v = t[i][1]
        if v in ("(", "[", "{"):
            i = c_group_end(t, i)
        elif v == ";":
            return i
        i += 1
    return len(t) - 1


class CNode(object):
    """A function body, a macro's replacement, a file-scope initialiser or a type: where references are counted."""
    __slots__ = ("file", "name", "kind", "static", "toks", "decl", "tag", "seq", "at", "mem", "strs", "pastes",
                 "loops", "params")

    def __init__(self, file, name, kind, static):
        self.file, self.name, self.kind, self.static = file, name, kind, static
        self.toks = []      # its tokens
        self.decl = []      # an object: the tokens of its declaration, before "="
        self.tag = None     # a type: its struct tag
        self.pastes = []    # a macro: per chain of ##, (the fixed operands in place, None for a parameter)
        self.params = set()

    def key(self):
        return self.name if self.kind == "func" else "%s:%s" % (self.kind, self.name)

    def add(self, toks):
        if self.toks:
            self.toks.append(("op", ";"))
        self.toks.extend(toks)

    def finish(self):
        """seq/at: the identifiers referenced and where; mem: (member name, index) after . and ->; strs: the
        string literals, adjacent ones joined; loops: the token ranges that stand inside a loop."""
        t = self.toks
        self.seq, self.at, self.mem, self.strs, self.loops = [], [], [], [], []
        i = 0
        while i < len(t):
            k, v = t[i]
            if k == "id":
                if i and t[i - 1][1] in (".", "->"):
                    self.mem.append((v, i))
                else:
                    self.seq.append(v)
                    self.at.append(i)
            elif k == "str":
                s = v[1:-1]
                while i + 1 < len(t) and t[i + 1][0] == "str":
                    i += 1
                    s += t[i][1][1:-1]
                self.strs.append(s)
            i += 1
        if self.kind not in ("func", "macro"):
            return
        labels = {}
        for i, (k, v) in enumerate(t):
            if v in ("for", "while") and k == "id":
                self.loops.append((i, c_stmt_end(t, i)))
            elif v == "do" and k == "id":
                self.loops.append((i, c_stmt_end(t, i)))
            elif k == "id" and i + 1 < len(t) and t[i + 1][1] == ":" and (i == 0 or t[i - 1][1] in (";", "{", "}", ":")) \
                    and v not in C_KEYWORDS:
                labels.setdefault(v, i)
            elif v == "goto" and k == "id" and i + 1 < len(t) and t[i + 1][1] in labels:
                self.loops.append((labels[t[i + 1][1]], i))

    def in_loop(self, i):
        return any(a <= i <= b for a, b in self.loops)

    def members(self):
        """A struct type: its members' names in order, or None when a member is itself a struct with braces."""
        out = []
        decl = []
        d = 0
        for k, v in self.toks:
            if v in ("(", "["):
                d += 1
            elif v in (")", "]"):
                d -= 1
            elif v in ("{", "}"):
                return None
            if d == 0 and v in (";", ","):
                name = c_declared(decl)
                if name is None:
                    return None
                out.append(name)
                decl = [("op", "(")] if v == "," else []     # a later declarator of one declaration: its own name
                if v == ",":
                    decl = []
                continue
            decl.append((k, v))
        return out


def c_lines(text):
    """The file as logical lines of tokens: comments out, backslash-newlines spliced, digraphs as what they are."""
    text = text.replace("\\\r\n", "").replace("\\\n", "")
    text = C_COMMENT.sub(lambda m: " " if m.group()[0] == "/" else m.group(), text)
    out = []
    for ln in text.split("\n"):
        toks = [(m.lastgroup, C_DIGRAPH.get(m.group(), m.group()) if m.lastgroup == "op" else m.group())
                for m in C_TOKEN.finditer(ln)]
        if toks:
            out.append(toks)
    return out


def c_declared(decl):
    """The name a declarator declares: in `(*name` for a pointer to function, else the last identifier outside
    brackets and parameter lists (a bit-field's width and an attribute after the name stepped over)."""
    words = [t[1] for t in decl]
    for i in range(len(decl) - 2):
        if words[i] == "(" and words[i + 1] == "*":
            return next((t[1] for t in decl[i + 2:] if t[0] == "id" and t[1] not in ("const", "volatile", "restrict")),
                        None)
    if ":" in words:
        decl = decl[:words.index(":")]
    d = 0
    for k, v in reversed(decl):
        if v in ("]", ")"):
            d += 1
        elif v in ("[", "("):
            d -= 1
        elif k == "id" and d == 0 and v not in ("__attribute__", "__attribute", "__asm__", "__asm", "asm"):
            return v
    return None


def c_refusals(path, lines, raw):
    """What no product file may hold, whatever it is used for (see the list above check 9)."""
    errs = []
    if C_TRIGRAPH.search(raw):
        errs.append("%s: a trigraph (??x): the scan does not read them; write the character" % path)
    flat = []
    for toks in lines:
        if toks[0][1] == "#":
            w = toks[1][1] if len(toks) > 1 else ""
            if w == "pragma" and [t[1] for t in toks[2:]] != ["once"]:
                errs.append("%s: #pragma %s: a pragma can rename, weaken or alias a symbol; only \"once\" is admitted"
                            % (path, " ".join(t[1] for t in toks[2:])))
            if w in ("include", "include_next", "import"):
                rest = toks[2:]
                name = None
                if rest and rest[0][0] == "str":
                    name = rest[0][1][1:-1]
                elif rest and rest[0][1] == "<":
                    name = "".join(t[1] for t in rest[1:-1])
                if name is None or not name.endswith((".h", ".inc", ".c")):
                    errs.append("%s: #include %s: only .h, .inc and .c files, named in the directive itself, are read "
                                "by the scan" % (path, " ".join(t[1] for t in rest)))
        flat.extend(toks)
        flat.append(("op", "\n"))
    i = 0
    while i < len(flat):
        k, v = flat[i]
        if k == "id" and v in ("__attribute__", "__attribute") and i + 1 < len(flat) and flat[i + 1][1] == "(":
            e = c_group_end(flat, i + 1)
            for k2, v2 in flat[i + 1:e]:
                if k2 == "id" and v2 in C_BAD_ATTR:
                    errs.append("%s: the attribute %s gives a symbol another name or another body: refused"
                                % (path, v2))
        elif k == "id" and v in C_BAD_NAME:
            errs.append("%s: %s: refused (a symbol looked up by name, a pragma in a macro, or code that differs with "
                        "the optimisation level)" % (path, v))
        elif v == "[" and i + 1 < len(flat) and flat[i + 1][1] == "[":
            errs.append("%s: \"[[\": attributes in this form are not read by the scan" % path)
        i += 1
    return errs


def c_scan(path, text):
    """(nodes, loose, errors) of one file. loose: the tokens of file-scope statements that are in no node
    (prototypes, typedefs, declarations), as a node of kind "file"."""
    nodes, errs = [], []
    loose = CNode(path, "<file scope>", "file", False)
    depth = 0
    cur = None
    stmt = []
    conds = []
    last_type = None
    lines = c_lines(text)
    if not path.startswith(IMPORTED):
        errs.extend(c_refusals(path, lines, text))
    for toks in lines:
        if toks[0][1] == "#":
            if len(toks) >= 3 and toks[1][1] == "define" and toks[2][0] == "id":
                m = CNode(path, toks[2][1], "macro", False)
                body = toks[3:]
                if body and body[0][1] == "(":
                    # a function-like macro only when "(" follows the name at once; the tokens do not keep spacing,
                    # so an object-like macro whose replacement begins with "(" loses nothing but a parameter guess
                    j = 1
                    while j < len(body) and body[j][1] != ")":
                        if body[j][0] == "id":
                            m.params.add(body[j][1])
                        j += 1
                m.add(body)
                j = 0
                while j < len(body):
                    if body[j][1] == "##":
                        # a chain a ## b ## c ...: its operands in place
                        a = j - 1
                        chain = [body[a]] if a >= 0 else [("op", "")]
                        while j < len(body) and body[j][1] == "##":
                            chain.append(body[j + 1] if j + 1 < len(body) else ("op", ""))
                            j += 2
                        m.pastes.append([t[1] if t[0] in ("id", "num") and t[1] not in m.params else None
                                         for t in chain])
                    else:
                        j += 1
                nodes.append(m)
            elif len(toks) >= 2 and toks[1][1] in ("include", "include_next", "import"):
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
                            last_type = cur
                        else:
                            stmt = []
                        cur = None
                        continue
                elif v == ";" and depth == 0:
                    cur = None           # the end of a braced initialiser
                    stmt = []
                    continue
                cur.toks.append((k, v))
                continue
            if v == "{":
                words = [t[1] for t in stmt]
                if len(words) >= 2 and words[0] == "extern" and stmt[-1][0] == "str":
                    stmt = []            # extern "C" {  : its closing brace is skipped below
                    continue
                if "=" in words:
                    j = words.index("=")
                    name = c_declared(stmt[:j])
                    cur = CNode(path, name or "?", "object", "static" in words)
                    cur.decl = stmt[:j]
                    cur.toks.extend(stmt[j:])
                    cur.toks.append((k, v))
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
                    cur.decl = list(stmt)
                    nodes.append(cur)
                    loose.add(stmt)      # its declarator is file scope: a name there is a use at file scope
                elif any(w in ("struct", "union", "enum") for w in words) and "(" not in words:
                    cur = CNode(path, "<type>", "type", False)
                    if "struct" in words and words.index("struct") + 1 < len(words) and \
                            stmt[words.index("struct") + 1][0] == "id":
                        cur.tag = words[words.index("struct") + 1]
                        cur.name = "struct " + cur.tag
                    nodes.append(cur)
                else:
                    errs.append("%s: a \"{\" at file scope after \"%s\" is neither a function, a type nor an "
                                "initialiser" % (path, " ".join(words[-6:])))
                    cur = CNode(path, "?", "func", False)
                    nodes.append(cur)
                depth = 1
                continue
            if v == "}":
                stmt = []                # the end of extern "C"
            elif v == ";":
                words = [t[1] for t in stmt]
                if last_type is not None and "}" in words:
                    if "typedef" in words:
                        last_type.name = c_declared(stmt[words.index("}") + 1:]) or last_type.name
                    last_type = None
                if "=" in words and "typedef" not in words:
                    j = words.index("=")
                    name = c_declared(stmt[:j])
                    o = CNode(path, name or "?", "object", "static" in words)
                    o.decl = stmt[:j]
                    o.add(stmt[j:])
                    nodes.append(o)
                    loose.add(stmt[:j])
                else:
                    loose.add(stmt)
                stmt = []
            else:
                stmt.append((k, v))
    if cur is not None or depth != 0:
        errs.append("%s: the braces do not balance, so its functions cannot be told apart" % path)
    loose.add(stmt)
    for n in nodes:
        n.finish()
    loose.finish()
    return nodes, loose, errs


def scanned_path(f):
    """Whether check 9 reads a file with this path from the root: C code outside the build output at the root, the
    dot folders at the root and the TEST_ONLY folders."""
    if f in LINKED_TEST_FILES:
        return True
    return f.endswith((".c", ".h", ".inc")) and not f.startswith(("build", ".")) and not f.startswith(TEST_ONLY)


def tree_files(root):
    """Every file of the tree that scanned_path admits."""
    out = []
    for dp, dn, fn in os.walk(root):
        rel = os.path.relpath(dp, root).replace(os.sep, "/")
        rel = "" if rel == "." else rel + "/"
        dn[:] = sorted(x for x in dn if not (rel == "" and x.startswith((".", "build")))
                       and not (rel + x + "/").startswith(TEST_ONLY))
        for f in sorted(fn):
            if scanned_path(rel + f):
                out.append(rel + f)
    return sorted(set(out + [f for f in LINKED_TEST_FILES if os.path.isfile(os.path.join(root, f))]))


def scan_tree(root, overlay=None, base=None):
    """{file: (nodes, loose, errors)}. overlay: {file: text or None} replaces, adds or removes files over `base`
    (an earlier result), so a probe rescans only what it changed; a file is scanned exactly when the walk of the
    tree would read it (scanned_path)."""
    out = dict(base) if base is not None else {}
    if base is None:
        for f in tree_files(root):
            with open(os.path.join(root, f), encoding="utf-8", errors="replace") as fh:
                out[f] = c_scan(f, fh.read())
    for f, text in (overlay or {}).items():
        if text is None:
            out.pop(f, None)
        elif scanned_path(f):
            out[f] = c_scan(f, text)
    return out


def parse_prims(text, errs):
    """tools/ax-sign-primitives.txt: {name: sign | nonce | other}."""
    out = {}
    for n, line in enumerate(text.splitlines(), 1):
        line = line.split("#", 1)[0].split()
        if not line:
            continue
        if len(line) != 2 or line[0] not in CLASSES or not re.match(r"[A-Za-z_]\w*\Z", line[1]):
            errs.append("%s:%d: not \"sign|nonce|secret|other NAME\"" % (PRIMS, n))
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
        if len(c) != 4 or not c[3].isdigit() or int(c[3]) < 1 or c[3] != str(int(c[3])):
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


def c_store_member(t, i):
    """t[i] is a name used other than as a call: the struct member it is stored into (x.m = name, x->m = name,
    .m = name; casts and & between), or None."""
    j = i - 1
    while j >= 0:
        v = t[j][1]
        if v == "&":
            j -= 1
        elif v == ")":
            d = 0
            while j >= 0:
                if t[j][1] == ")":
                    d += 1
                elif t[j][1] == "(":
                    d -= 1
                    if d == 0:
                        break
                j -= 1
            j -= 1
        else:
            break
    if j >= 2 and t[j][1] == "=" and t[j - 1][0] == "id" and t[j - 2][1] in (".", "->"):
        return t[j - 1][1]
    return None


def c_table_member(n, i, types):
    """n.toks[i] is a name in a braced initialiser, without a designator (TYPE x = { a, name, ... }, at file scope
    or in a function): the member of the struct type at that place, or None when the type or the place cannot be
    read (an array, a nested brace, a designator before it, a type the scan has not seen)."""
    t = n.toks
    place = 0
    j = i - 1
    while j >= 0 and t[j][1] != "{":
        if t[j][1] in ("}", "[", "]", ".", "(", ")", ";"):
            return None
        if t[j][1] == ",":
            place += 1
        j -= 1
    if j < 1 or t[j - 1][1] != "=":
        return None
    decl = []
    j -= 2
    while j >= 0 and t[j][1] not in (";", "{", "}"):
        decl.append(t[j])
        j -= 1
    decl = decl[::-1] if decl else list(n.decl)
    if any(v in ("[", "(") for k, v in decl):
        return None
    words = [v for k, v in decl if k == "id" and v not in ("static", "const", "volatile", "extern", "struct")]
    if len(words) < 2:
        return None
    ty = types.get(words[-2]) or types.get("struct " + words[-2])
    names = ty.members() if ty is not None else None
    return names[place] if names and place < len(names) else None


def c_arg_of(t, i):
    """t[i] is a name inside the argument list of a call: the name of the function called (the nearest enclosing
    "(" that an identifier stands before), or None."""
    j = i - 1
    d = 0
    while j >= 0:
        v = t[j][1]
        if v in (")", "]", "}"):
            d += 1
        elif v in ("(", "[", "{"):
            if d == 0:
                if v == "(" and j >= 1 and t[j - 1][0] == "id" and t[j - 1][1] not in C_KEYWORDS:
                    return t[j - 1][1]
                if v != "(":
                    return None
            else:
                d -= 1
        elif v == ";" and d == 0:
            return None
        j -= 1
    return None


def reach(scan, prims, wrappers):
    """The closure of everything that reaches a signature primitive. Returns a dict:
    errs; pins {(file, node key): {callee: count}} for every node of the closure outside IMPORTED; allpins, the
    same with the pointer stores, the port members' references, the loops, the secret primitives and the sites'
    token hashes (what tools/ax-signing-reach.txt holds); sites, the (file, function) that reference a primitive
    or a wrapper directly; funcs {(file, function): [identifiers in order]} for the pinned functions; marks
    {(file, function): set of callees that sign}; names, every name of the closure; ports, the member names that
    are signing ports."""
    import hashlib
    errs = []
    nodes = []
    looses = []
    types = {}
    for f in sorted(scan):
        n, loose, e = scan[f]
        errs.extend(e)
        for x in n:
            if x.kind == "type":
                types.setdefault(x.name, x)
            else:
                nodes.append(x)
        looses.append(loose)
    imported = [n.file.startswith(IMPORTED) for n in nodes]
    # every name of the crypto libraries is classified: nothing new is "not a signature" by default
    seen = {}
    for n in nodes + looses:
        for v in n.seq:
            if v not in prims and v not in seen and LIB_NAME.match(v):
                seen[v] = n.file
    for v in sorted(seen):
        errs.append("%s uses %s, which %s does not classify (sign, nonce, secret or other): a new call of a crypto "
                    "library must be classified before it builds" % (seen[v], v, PRIMS))
    signs = set(k for k, v in prims.items() if v in ("sign", "nonce"))
    secrets = set(k for k, v in prims.items() if v == "secret")
    byname = {}
    refs = {}
    counts = []
    selfc = []
    for i, n in enumerate(nodes):
        byname.setdefault(n.name, []).append(i)
        c = {}
        for v in n.seq:
            c[v] = c.get(v, 0) + 1
        selfc.append(c.pop(n.name, 0) if n.kind == "func" else 0)
        counts.append(c)
        for v in c:
            refs.setdefault(v, []).append(i)

    def targets(i, name):
        cand = byname.get(name, ())
        if nodes[i].kind == "macro" and name == nodes[i].name:
            cand = [j for j in cand if j != i]   # a macro that names itself names what it hides, not itself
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
    out = {"errs": errs, "pins": {}, "allpins": {}, "sites": set(), "funcs": {}, "marks": {},
           "names": set(lib), "ports": set(PORT_MEMBERS), "lib": lib,
           "globals": set(nodes[j].name for j in tainted if not imported[j] and nodes[j].kind == "func"
                          and not nodes[j].static),
           "nodes": set((nodes[j].file, nodes[j].name) for j in tainted if not imported[j] and nodes[j].kind == "func")}
    allp = out["allpins"]

    def pin(key, callee, k):
        d = allp.setdefault(key, {})
        d[callee] = d.get(callee, 0) + k

    edge = {}
    takers = []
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
        d = out["pins"].setdefault(key, {})
        for v, k in e.items():
            # two bodies of one name in a file (the arms of a conditional): one pinned node, the counts added
            d[v] = d.get(v, 0) + k
            pin(key, v, k)
        if selfc[i]:
            pin(key, "self:" + n.name, selfc[i])
        # every reference is a direct call, or a store into a named member (a port), or refused
        for v, ti in zip(n.seq, n.at):
            if v not in e:
                continue
            if n.in_loop(ti):
                pin(key, "loop:" + v, 1)
            if ti + 1 < len(n.toks) and n.toks[ti + 1][1] == "(":
                continue
            if v in lib:
                if n.kind == "func":
                    errs.append("%s: %s uses %s, a signature primitive, other than as a direct call (assigned, "
                                "passed, returned, cast or stored): refused outright" % (n.file, n.key(), v))
                continue                 # a macro or an object: an alias, refused below
            if all(nodes[j].kind == "object" for j in targets(i, v) if j in tainted):
                continue                 # a table: read where it is used; its own places are pinned in it
            m = c_store_member(n.toks, ti) or c_table_member(n, ti, types)
            g = c_arg_of(n.toks, ti) if m is None else None
            if m is not None:
                out["ports"].add(m)
                pin(key, "ptr:%s>member:%s" % (v, m), 1)
            elif g is not None and (g in PTR_TAKERS or [j for j in targets(i, g) if not imported[j]]):
                pin(key, "ptr:%s>arg:%s" % (v, g), 1)
                for j in targets(i, g):
                    if not imported[j]:
                        takers.append(((nodes[j].file, nodes[j].key()), "takes:" + v))
            else:
                errs.append("%s: %s uses %s other than as a direct call (assigned, returned, cast, or kept in a "
                            "table whose member the scan cannot read): refused; a function that reaches a "
                            "signature is called by name, stored in a named struct member (every use of that "
                            "member is then pinned) or handed to a function of the tree, which is pinned as "
                            "taking it" % (n.file, n.key(), v))
        if n.kind == "func":
            out["funcs"].setdefault((n.file, n.name), []).extend(n.seq)
            if direct:
                out["sites"].add((n.file, n.name))
                out["marks"].setdefault((n.file, n.name), set()).update(direct)
        elif direct & lib:
            errs.append("%s: the %s %s names %s: an alias of a signature primitive is refused (call it in a "
                        "function, which is then a signing site of 3b.1)"
                        % (n.file, n.kind, n.name, ", ".join(sorted(direct & lib))))
    for key, what in sorted(set(takers)):
        pin(key, what, 1)
    # the ports' consumers, the secret primitives, asm: in every product node, of the closure or not
    for i, n in enumerate(nodes):
        if imported[i]:
            continue
        key = (n.file, n.key())
        for m, ti in n.mem:
            if m in out["ports"]:
                pin(key, "member:" + m, 1)
                if n.kind == "macro":
                    errs.append("%s: the macro %s uses the signing port member %s: every function that uses the "
                                "macro would be a consumer of the port unseen; call the port in a function"
                                % (n.file, n.name, m))
                if n.in_loop(ti) and i in tainted:
                    pin(key, "loop:member:" + m, 1)
        for v, k in counts[i].items():
            if v in secrets:
                pin(key, v, k)
        if n.kind == "func":
            for k, v in n.decl:          # a secret type among its parameters or its result
                if k == "id" and v in secrets:
                    pin(key, v, 1)
    for n in [x for i, x in enumerate(nodes) if not imported[i]] + [x for x in looses if not x.file.startswith(IMPORTED)]:
        at = [i for i, (k, v) in enumerate(n.toks) if k == "id" and v in C_ASM]
        if not at:
            continue
        key = (n.file, n.key() if n.kind != "file" else "<file scope>")
        empty = all(next((t[1] for t in n.toks[i + 1:i + 4] if t[0] == "str"), None) == '""' for i in at)
        if ASM_SITES.get(key) != len(at) or not empty:
            errs.append("%s: %s holds asm (%d): assembly can call, name or alias anything unseen; only the empty "
                        "barriers of ASM_SITES are admitted" % (n.file, key[1], len(at)))
    # each 3b.1 site: a hash of its whole body, so that any edit of a function that signs is a changed pin
    bodies = {}
    for i in sorted(tainted):
        n = nodes[i]
        if n.kind == "func" and (n.file, n.name) in out["sites"]:
            bodies.setdefault((n.file, n.name), []).append(" ".join(v for k, v in n.toks))
    for key, parts in bodies.items():
        pin(key, "tokens:" + hashlib.sha256("\n".join(parts).encode("utf-8")).hexdigest()[:16], 1)
    # what is refused outright in product files
    closure = out["names"] | secrets | set(k for k, v in prims.items() if v != "other")
    # in a string only a name the linker knows can do harm (an asm label or a lookup; alias attributes and asm are
    # refused whatever they name): the libraries' names and the tree's functions that are not static
    linkable = (closure - out["names"]) | lib | set(nodes[j].name for j in tainted
                                                    if nodes[j].kind == "func" and not nodes[j].static)
    for n in [x for i, x in enumerate(nodes) if not imported[i]] + [x for x in looses if not x.file.startswith(IMPORTED)]:
        who = n.key() if n.kind != "file" else "file scope"
        for s in n.strs:
            for w in re.findall(r"[A-Za-z_]\w*", s):
                if w in linkable:
                    errs.append("%s: %s holds the name %s in a string (an asm label, an alias attribute or a symbol "
                                "lookup would reach it unseen)" % (n.file, who, w))
        for chain in n.pastes:
            if [x for x in chain if x != ","] == ["__VA_ARGS__"] and len(chain) == 2:
                continue                 # ", ## __VA_ARGS__": the comma, not a name
            free = [j for j, x in enumerate(chain) if x is None or x == "__VA_ARGS__"]
            if len(free) >= 2:
                errs.append("%s: the macro %s pastes two of its parameters (##): it can spell any name, a signing "
                            "function's included" % (n.file, n.name))
                continue
            pre = "".join(chain[:free[0]]) if free else "".join(chain)
            suf = "".join(chain[free[0] + 1:]) if free else ""
            hit = next((x for x in sorted(closure) if (x == pre if not free else x.startswith(pre) and x.endswith(suf)
                                                       and len(x) >= len(pre) + len(suf))), None)
            if hit:
                errs.append("%s: the macro %s pastes \"%s\" (##), which can spell %s, a name that reaches a "
                            "signature" % (n.file, n.name, pre + ("..." + suf if free else ""), hit))
    for loose in looses:
        if loose.file.startswith(IMPORTED):
            continue
        for v in sorted(set(loose.seq)):
            if v in signs:
                errs.append("%s: %s is named at file scope, outside any function (a declaration or an alias of a "
                            "signature primitive)" % (loose.file, v))
            elif any(j in tainted and nodes[j].kind == "macro" and
                     (nodes[j].file == loose.file or not nodes[j].file.endswith(".c")) for j in byname.get(v, ())):
                errs.append("%s: the macro %s, which reaches a signature, is used at file scope, outside any "
                            "function" % (loose.file, v))
    out["allnodes"] = set(k for k in allp if ":" not in k[1])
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
    for key in sorted(set(r["allpins"]) | set(pinned)):
        have, want = r["allpins"].get(key, {}), pinned.get(key, {})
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
    opt = lambda p: rd(p) if os.path.isfile(os.path.join(root, p)) else ""
    src = {"header": rd(HEADER), "spec": rd(SPEC), "map": rd(MAP), "uses": code_labels(root), "files": {},
           "scan": scan_tree(root), "prims": rd(PRIMS), "reach": rd(REACH), "sitefiles": {}, "root": root,
           "objpins": opt(OBJPINS), "objsyms": opt(OBJSYMS)}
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
# source; this reads what the linker was given and the machine code itself, and it fails closed: whatever it
# cannot read is a failure, never a pass (fix round 1 of #422: at 623b37f3 it dropped every quoted object).
#   - every link.txt is cut as a shell cuts it (quotes, response files); every token of a program's link line is an
#     object, an archive, a shared library, the output or an option, or the check fails;
#   - the product programs are pinned by name (PRODUCT_PROGRAMS): one missing fails; any other program must hold an
#     own object built from a TEST_ONLY folder (a test program), or the check fails until it is pinned;
#   - a product program's objects are its own and the members of the archives it links; an archive this build made
#     must hold exactly the members its ar line names (ar t); every object must exist, be built from a file check 9
#     read, and give symbols to nm; the counts of objects named and objects read are printed and must be equal;
#   - every header an object was compiled from (its dependency file) is a file check 9 read, a header of the
#     system, or a header of a library of THIRD_PARTY: code check 9 did not read is in no product object;
#   - the libraries linked are the crypto libraries of CRYPTO_LIBS, read for what they export; every symbol a
#     product object needs from one is classified in tools/ax-sign-primitives.txt; any other library fails;
#   - no product object needs dlsym, dlvsym or dlopen; no product link line holds --defsym, or --wrap of a signing
#     symbol;
#   - THE COUNT FROM THE MACHINE CODE: every product object that names anything of check 9's closure is compiled
#     again from its own compile command, without optimisation and with one section per function, and its
#     relocations are read (readelf -rW): which function refers to which signing symbol, how many times, and
#     whether as a call or as an address. That table is pinned in tools/ax-signing-objects.txt and must be equal,
#     and every function in it must be a node check 9 pinned: a call the source scan cannot read (a spelling, a
#     build flag, generated code, assembly) is a count that differs;
#   - in such an object: two function symbols at one address (an alias), a weak or indirect (ifunc) symbol, or a
#     global symbol that is neither a node of the closure nor a line of tools/ax-object-symbols.txt, fails.
PRODUCT_PROGRAMS = ("gazpacho", "gazpacho-test", "gazpacho-test-diagout", "gazpacho-test-diagout-layout1",
                    "gazpacho-test-diagout-layout2", "gazpacho-test-diagout-layout3", "gazpacho-test-layout1",
                    "gazpacho-test-layout2", "gazpacho-test-layout3", "gazpacho-test-off28", "gazpacho-tower",
                    "gazpacho-tower-test", "gz-api-fake", "gz-chain", "gz-chain-test", "gz-journal", "gz-net",
                    "gz-tower-client", "gz-wallet-keys", "gz-wallet-keys-faults", "gz-wallet-tx")
OBJPINS = "tools/ax-signing-objects.txt"
OBJSYMS = "tools/ax-object-symbols.txt"
# Libraries whose code is not the tree's: by the file name of the archive or shared object. Each is read for the
# symbols it exports, and each of those a product object needs is classified. A library not here fails.
CRYPTO_LIBS = re.compile(r"lib(secp256k1|crypto|sodium)\.(a|so)(\.[0-9.]+)?\Z")
# Libraries that are linked and hold no key of the wallet's: the HTTP client of the chain sources (its TLS is
# inside it; a TLS handshake is signed by the SERVER's key, and the tree hands libcurl no key or certificate of its
# own) and the Unicode tables for passphrases. A product object can reach no signature of the wallet's through them.
OTHER_LIBS = re.compile(r"lib(curl|utf8proc)\.(a|so)(\.[0-9.]+)?\Z")
SYSTEM_LIBS = ("m", "pthread", "dl", "rt", "c", "gcc", "gcc_s", "atomic")
# Folders of the build that hold third-party code and headers (their objects are not read as the tree's)
THIRD_PARTY = ("_deps/", "libsodium/")
REFUSED_SYMBOLS = ("dlsym", "dlvsym", "dlopen", "dlmopen")
CALL_RELOCS = ("R_X86_64_PLT32", "R_AARCH64_CALL26", "R_AARCH64_JUMP26")
DATA_SECTION = re.compile(r"\.(?:data\.rel\.ro\.local|data\.rel\.ro|data\.rel\.local|data\.rel|data|rodata|bss|"
                          r"tdata|tbss|init_array|fini_array)\.?(.*)\Z")


def run_tool(argv, cwd=None):
    """The output of a tool, or raises OSError (not found, a non-zero exit)."""
    import subprocess
    try:
        p = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True, cwd=cwd,
                           errors="replace")
    except OSError as e:
        raise OSError("%s cannot be run: %s" % (argv[0], e))
    if p.returncode != 0:
        raise OSError("%s failed: %s" % (os.path.basename(argv[0]), p.stderr.strip()[:300]))
    return p.stdout


def run_nm(nm, objs):
    """{object: (undefined names, {defined name: letter})} for object files; raises OSError when nm fails or
    gives nothing for one of them."""
    out = dict((o, (set(), {})) for o in objs)
    objs = sorted(objs)
    for i in range(0, len(objs), 200):
        part = objs[i:i + 200]
        for line in run_tool([nm, "-A", "--"] + part).splitlines():
            o = next((x for x in (line[:j] for j in range(len(line)) if line[j] == ":") if x in out), None)
            if o is None:
                continue
            f = line[len(o) + 1:].split()
            if len(f) >= 2 and f[-2] in ("U", "w", "v"):
                out[o][0].add(f[-1].split("@")[0])
            elif len(f) >= 3:
                out[o][1][f[-1].split("@")[0]] = f[-2]
    if objs and not any(out[o][0] or out[o][1] for o in objs):
        raise OSError("nm gives no symbol for any of %d objects" % len(objs))
    return out


def archive_fault(ar, archive, members):
    """Why an archive is not what its ar line made (ar t names another count of members), or None."""
    listed = run_tool([ar, "t", archive]).split()
    if len(listed) != len(members):
        return ("holds %d members and its ar line names %d: the archive is not what this build's link line made"
                % (len(listed), len(members)))
    return None


def shell_words(text, where, depth=0):
    """The words of one command line as a shell cuts it; @file is replaced by the words of that file."""
    import shlex
    out = []
    for w in shlex.split(text):
        if w.startswith("@") and len(w) > 1:
            p = os.path.normpath(os.path.join(where, w[1:]))
            if depth > 4 or not os.path.isfile(p):
                raise OSError("the response file %s cannot be read" % w)
            with open(p, encoding="utf-8", errors="replace") as f:
                out.extend(shell_words(f.read(), where, depth + 1))
        else:
            out.append(w)
    return out


def parse_link(lines, where):
    """One link.txt: ("archive", path, [objects]) or ("program", path, own objects, archives, shared, -l names,
    options), or None for a file with no command; raises OSError on a word it cannot place."""
    path = lambda x: os.path.normpath(os.path.join(where, x))
    kind, out, objs, libs, shared, names, opts = None, None, [], [], [], [], []
    for ln in lines:
        w = shell_words(ln, where)
        if not w:
            continue
        tool = os.path.basename(w[0])
        if tool.endswith("ranlib"):
            continue
        if tool.endswith("ar") and len(w) >= 3 and "-o" not in w:
            # ar qc lib.a objects...; a long list comes as several ar lines for one archive
            if kind not in (None, "archive") or (out is not None and out != path(w[2])):
                raise OSError("two outputs in one link.txt")
            kind, out = "archive", path(w[2])
            for x in w[3:]:
                if not x.endswith((".o", ".obj")):
                    raise OSError("\"%s\" on an ar line is not an object" % x)
                objs.append(path(x))
            continue
        if "-o" not in w or kind is not None:
            raise OSError("a line that is neither an ar line nor one link line with -o")
        kind = "program"
        i = 1
        while i < len(w):
            x = w[i]
            if x == "-o":
                out = path(w[i + 1]) if i + 1 < len(w) else None
                i += 1
            elif x.startswith("-l") and len(x) > 2:
                names.append(x[2:])
            elif x in ("-L", "-Xlinker", "-u", "-z", "-T") and i + 1 < len(w):
                opts.append(x + " " + w[i + 1])
                i += 1
            elif x.startswith("-"):
                opts.append(x)
            elif x.endswith((".o", ".obj")):
                objs.append(path(x))
            elif x.endswith(".a"):
                libs.append(path(x))
            elif re.search(r"\.so(\.[0-9.]+)?\Z", x):
                shared.append(path(x))
            else:
                raise OSError("\"%s\" on the link line is neither an object, an archive, a library nor an option" % x)
            i += 1
        if out is None:
            raise OSError("-o names no output")
    if kind == "archive":
        return ("archive", out, objs)
    if kind == "program":
        return ("program", out, objs, libs, shared, names, opts)
    return None


def read_links(build):
    """(errors, programs {output: (own objects, archives, shared, -l names, options)}, archives {archive: (members,
    the ar that made it)}) from every link.txt of the build."""
    errs, programs, archives = [], {}, {}
    for dp, dn, fn in os.walk(build):
        # a folder below the build with its own CMakeCache.txt is another build, made by a test while it runs
        # (the oracle's bypass check builds one from copied sources): its programs are not this build's, and
        # reading them would make the result depend on which tests ran before this one
        dn[:] = sorted(d for d in dn if not os.path.isfile(os.path.join(dp, d, "CMakeCache.txt")))
        if "link.txt" not in fn or os.path.basename(os.path.dirname(dp)) != "CMakeFiles":
            continue
        where = os.path.dirname(os.path.dirname(dp))
        p = os.path.join(dp, "link.txt")
        try:
            with open(p, encoding="utf-8", errors="replace") as f:
                got = parse_link(f.read().splitlines(), where)
                first = f.seek(0) or f.readline()
        except (OSError, ValueError) as e:
            errs.append("%s: %s" % (os.path.relpath(p, build), e))
            continue
        if got is None:
            errs.append("%s: no command" % os.path.relpath(p, build))
        elif got[0] == "archive":
            archives[got[1]] = (got[2], first.split()[0])
        else:
            programs[got[1]] = got[2:]
    return errs, programs, archives


def read_deps(path):
    """The files a dependency file names after its target (make's form), or None when it cannot be read."""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read().replace("\\\n", " ")
    except OSError:
        return None
    out = []
    for line in text.splitlines():
        if ":" not in line:
            continue
        rest = line.split(":", 1)[1]
        out.extend(w.replace("\\ ", " ") for w in re.findall(r"(?:\\ |\S)+", rest))
    return out or None


def o0_command(entry, out, deps):
    """The compile command of one object, changed to: no optimisation, no inlining, one section per function and
    per object, no sanitizer or coverage, no debug data, warnings off; output `out`, dependencies to `deps`."""
    import shlex
    w = list(entry["arguments"]) if entry.get("arguments") else shlex.split(entry["command"])
    keep = [w[0]]
    i = 1
    while i < len(w):
        x = w[i]
        if x in ("-o", "-MF", "-MT", "-MQ"):
            i += 2
            continue
        if x in ("-MD", "-MMD", "-MP", "--coverage", "-pedantic", "-pedantic-errors") or \
                re.match(r"-(O|g|W|flto|fsanitize|fno-sanitize|fprofile|ftest-coverage|fno-omit-frame|finline|"
                         r"fno-inline|ffunction-sections|fdata-sections|fno-function-sections|fno-data-sections)", x):
            i += 1
            continue
        keep.append(x)
        i += 1
    return keep + ["-O0", "-fno-inline", "-ffunction-sections", "-fdata-sections", "-fno-lto", "-w",
                   "-MD", "-MF", deps, "-o", out]


def read_object(readelf, obj):
    """The machine code's own account of one object compiled by o0_command:
    relocs {(container, target, "call" or "addr"): count}: container is the function ("name") or the data object
    ("data:name") whose section holds the relocation, target the symbol it is against (a static function shows as
    its section .text.name); symbols [(name, type, bind, section index, value)]. Raises OSError."""
    relocs = {}
    container = None
    for line in run_tool([readelf, "-rW", obj]).splitlines():
        m = re.match(r"Relocation section '\.rela?(\S+)'", line)
        if m:
            sec = m.group(1)
            d = DATA_SECTION.match(sec)
            if sec.startswith(".text."):
                container = sec[len(".text."):]
            elif sec == ".text":
                container = "?"          # code outside any function's section (assembly at file scope)
            elif d:
                container = "data:" + re.sub(r"\.\d+\Z", "", d.group(1))
            else:
                container = None         # debug data, unwind tables, notes
            continue
        f = line.split()
        if container is None or len(f) < 5 or not f[2].startswith("R_"):
            continue
        target = f[4]
        if target.startswith(".text."):
            target = target[len(".text."):]
        key = (container, target, "call" if f[2] in CALL_RELOCS else "addr")
        relocs[key] = relocs.get(key, 0) + 1
    symbols = []
    for line in run_tool([readelf, "-sW", obj]).splitlines():
        f = line.split()
        if len(f) >= 8 and f[0].endswith(":") and f[0][:-1].isdigit():
            symbols.append((f[7], f[3], f[4], f[6], f[1]))
    if not symbols:
        raise OSError("readelf reads no symbol in %s" % obj)
    return relocs, symbols


def parse_objpins(text, errs):
    """tools/ax-signing-objects.txt: {source: [(container, target, count, targets or None for every object)]}."""
    out = {}
    for n, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        c = line.split("\t")
        if len(c) != 5 or not c[3].isdigit() or int(c[3]) < 1 or not c[4]:
            errs.append("%s:%d: not SOURCE<TAB>FUNCTION<TAB>SYMBOL<TAB>COUNT<TAB>TARGETS" % (OBJPINS, n))
            continue
        out.setdefault(c[0], []).append((c[1], c[2], int(c[3]), None if c[4] == "*" else frozenset(c[4].split(","))))
    return out


def format_objpins(tables):
    """tables: {source: {cmake target: {(container, target, kind): count}}}."""
    head = ("# From the machine code (tools/check-ax-register.py, check 10; spec/safety-rule.md 3b.1): in every object of\n"
            "# a product program that names anything from which a signature can be reached, compiled without optimisation,\n"
            "# which function refers to which signing symbol, and how many times. SOURCE<TAB>FUNCTION<TAB>SYMBOL<TAB>COUNT<TAB>\n"
            "# TARGETS. \"&\" before a symbol: its address is taken (not a call). \"data:\" before a function: a data object.\n"
            "# TARGETS is \"*\" (every object built from the source) or the CMake targets whose object has that count.\n"
            "# Written by: python3 -I tools/check-ax-register.py ROOT BUILD_DIR --write-objects\n"
            "# A changed line here is a call of signing code that was added, removed or hidden: review it as one.\n")
    rows = []
    for s in sorted(tables):
        per = tables[s]
        keys = set(k for t in per.values() for k in t)
        for k in sorted(keys):
            by = {}
            for t in sorted(per):
                if per[t].get(k):
                    by.setdefault(per[t][k], []).append(t)
            for cnt, ts in sorted(by.items()):
                rows.append("%s\t%s\t%s%s\t%d\t%s\n" % (s, k[0], "&" if k[2] == "addr" else "", k[1], cnt,
                                                      "*" if len(ts) == len(per) else ",".join(ts)))
    return head + "".join(rows)


def parse_objsyms(text, errs):
    out = set()
    for n, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        c = line.split("\t")
        if len(c) != 2:
            errs.append("%s:%d: not SOURCE<TAB>SYMBOL" % (OBJSYMS, n))
            continue
        out.add((c[0], c[1]))
    return out


def link_names(r, prims):
    """What a relocation is counted against: the primitives (sign, nonce, secret), the imported library's signing
    functions and the names of the closure's functions and macros; and the same without the static ones."""
    signs = set(k for k, v in prims.items() if v != "other")
    return signs | r["names"]


def gather_linked(root, build, src, nm="nm", workdir=None):
    """What the build links, read with nm, ar and readelf and by compiling again: (errors, data). Third-party
    objects (THIRD_PARTY) are not read as the tree's."""
    import json
    import shlex
    import tempfile
    from concurrent.futures import ThreadPoolExecutor
    cc = os.path.join(build, "compile_commands.json")
    if not os.path.isfile(cc):
        return ["%s: no compile_commands.json: not a configured build" % build], None
    with open(cc, encoding="utf-8") as f:
        entries = json.load(f)
    source, entry = {}, {}
    rroot = os.path.realpath(root)
    for e in entries:
        rel = os.path.relpath(os.path.realpath(e["file"]), rroot).replace(os.sep, "/")
        rel = None if rel.startswith("../") else rel
        w = list(e["arguments"]) if e.get("arguments") else shlex.split(e.get("command", ""))
        outs = [os.path.normpath(os.path.join(e["directory"], w[i + 1])) for i, x in enumerate(w[:-1]) if x == "-o"]
        if e.get("output"):
            outs.append(os.path.normpath(os.path.join(build, e["output"])))
        for o in outs:
            source[o], entry[o] = rel, e
    errs, programs, archives = read_links(build)
    if errs:
        return errs, None
    if not programs:
        return ["%s: no link.txt of any program (the check reads the Makefile generator's link lines)" % build], None
    rbuild = os.path.realpath(build)
    third = lambda o: os.path.relpath(os.path.realpath(o), rbuild).replace(os.sep, "/").startswith(THIRD_PARTY)
    tool = lambda name: os.path.join(os.path.dirname(nm), name) if os.path.dirname(nm) and \
        os.path.isfile(os.path.join(os.path.dirname(nm), name)) else name
    data = {"build": build, "programs": {}, "others": {}, "source": {}, "named": 0, "members": set(), "libs": {},
            "syms": {}, "deps": {}, "o0": {}, "empty": 0}
    product = {}
    try:
        for prog in sorted(programs):
            own, libs, shared, names, opts = programs[prog]
            name = os.path.basename(prog)
            if own and all(third(o) for o in own) or third(prog):
                continue                    # a third-party library's own tool or test
            if name not in PRODUCT_PROGRAMS:
                data["others"][name] = [source.get(o) for o in own]
                continue
            objs = list(own)
            for a in libs + shared:
                base = os.path.basename(a)
                if a in archives and not third(a):
                    members, ar = archives[a]
                    bad = archive_fault(ar, a, members)
                    if bad:
                        errs.append("%s %s" % (os.path.relpath(a, build), bad))
                    data["members"].update(members)
                    objs.extend(members)
                elif CRYPTO_LIBS.match(base):
                    if a not in data["libs"]:
                        out = run_tool([nm, "-g", "--defined-only"] + (["-D"] if ".so" in base else []) + [a])
                        exp = set(l.split()[-1].split("@")[0] for l in out.splitlines() if len(l.split()) >= 3)
                        if not exp:
                            raise OSError("nm reads no exported symbol in %s" % a)
                        data["libs"][a] = exp
                elif not OTHER_LIBS.match(base):
                    errs.append("%s links %s, which is neither an archive this build made nor a library the check "
                                "knows (CRYPTO_LIBS, OTHER_LIBS): say what it is, so that what it exports is read"
                                % (name, os.path.relpath(a, build)))
            for n in names:
                if n not in SYSTEM_LIBS:
                    errs.append("%s links -l%s, which the check does not know: name the library's file on the link "
                                "line, so that what it exports is read" % (name, n))
            data["named"] += len(own)
            data["programs"][name] = {"own": own, "objects": objs, "opts": opts}
            for o in objs:
                if not third(o):
                    product.setdefault(o, name)
        missing = sorted(o for o in product if not os.path.isfile(o))
        for o in missing[:5]:
            errs.append("%s is on the link line of %s and is not built: build every target first"
                        % (os.path.relpath(o, build), product[o]))
        if errs:
            return errs, None
        data["product"] = product
        data["source"] = dict((o, source.get(o)) for o in product)
        data["syms"] = run_nm(nm, product)
        readelf = tool("readelf")
        for o in sorted(product):
            if not data["syms"][o][0] and not data["syms"][o][1]:
                # nm names nothing in it: an empty translation unit, if a second tool agrees; else nm is not read
                rows = [l.split() for l in run_tool([readelf, "-sW", o]).splitlines()]
                if any(len(f) >= 7 and (f[3] in ("FUNC", "OBJECT", "IFUNC") or f[4] in ("GLOBAL", "WEAK")) for f in rows):
                    raise OSError("nm gives no symbol for %s, and readelf reads some" % os.path.relpath(o, build))
                data["empty"] += 1
        for o in sorted(product):
            data["deps"][o] = read_deps(o + ".d")
        # the objects that name anything of the closure: compiled again, their relocations read
        r = reach_of(src, parse_sites(src["spec"], []), [])
        prims = parse_prims(src["prims"], [])
        names = link_names(r, prims)
        again = sorted(o for o in product if (data["syms"][o][0] | set(data["syms"][o][1])) & names
                       and not (data["source"][o] or "").startswith(IMPORTED))
        with tempfile.TemporaryDirectory(dir=workdir) as tmp:
            def one(job):
                i, o = job
                if o not in entry:
                    raise OSError("%s has no compile command" % os.path.relpath(o, build))
                out = os.path.join(tmp, "%d.o" % i)
                run_tool(o0_command(entry[o], out, out + ".d"), cwd=entry[o]["directory"])
                return o, read_object(readelf, out), read_deps(out + ".d")
            with ThreadPoolExecutor(max_workers=4) as pool:
                for o, obj, deps in pool.map(one, list(enumerate(again))):
                    data["o0"][o] = obj
                    data["deps"][o] = deps
    except OSError as e:
        return ["the build cannot be read: %s" % e], None
    data["entry"] = dict((o, entry.get(o)) for o in product)
    data["tools"] = (nm, readelf)
    return errs, data


def cmake_target(o):
    """The CMake target an object belongs to: X of .../CMakeFiles/X.dir/..."""
    m = re.search(r"/CMakeFiles/([^/]+)\.dir/", o.replace(os.sep, "/"))
    return m.group(1) if m else os.path.basename(o)


def object_table(data, o, r, prims):
    """One recompiled object's signing references: {(container, target, kind): count}, with the errors of its
    symbol table (aliases, weak and indirect symbols)."""
    errs = []
    s = data["source"].get(o)
    relocs, symbols = data["o0"][o]
    glob = set(k for k, v in prims.items() if v != "other") | r["lib"] | r["globals"]
    local = set(name for (f, name) in r["nodes"] if f == s or not f.endswith(".c"))
    table = {}
    for (container, target, kind), n in relocs.items():
        if (target in glob or target in local) and container != target and container != "data:" + target:
            table[(container, target, kind)] = n
    funcs = {}
    for name, typ, bind, ndx, value in symbols:
        if typ == "IFUNC":
            errs.append("the symbol %s is an indirect function (ifunc): its body is chosen at load time" % name)
        if bind == "WEAK" and ndx != "UND":
            errs.append("the symbol %s is weak: another definition can take its place at link time" % name)
        if typ == "FUNC" and ndx != "UND":
            funcs.setdefault((ndx, value), []).append(name)
    for names in funcs.values():
        if len(names) > 1:
            errs.append("the symbols %s are one function under %d names (an alias)" % (", ".join(sorted(names)), len(names)))
    return table, errs


def generated_plain(path, names, prims):
    """Whether a header the build made holds plain constants only: no brace (no function, no table), no pasting,
    no name of the closure or of a crypto library, nothing check 9 refuses."""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        return False
    lines = c_lines(text)
    if c_refusals(path, lines, text):
        return False
    for toks in lines:
        for k, v in toks:
            if v in ("{", "##") or (k == "id" and (v in names or v in prims or LIB_NAME.match(v))):
                return False
    return True


def judge_linked(data, src):
    """10's judgement of what gather_linked read. Returns (errors, tables {source: {target: table}})."""
    errs = []
    build = data["build"]
    r = reach_of(src, parse_sites(src["spec"], []), [])
    prims = parse_prims(src["prims"], [])
    scanned = src["scan"]
    names = link_names(r, prims)
    for name in PRODUCT_PROGRAMS:
        if name not in data["programs"]:
            errs.append("the product program %s is not in the build: build every target, or take it from "
                        "PRODUCT_PROGRAMS in the change that removes it" % name)
    for name, own in sorted(data["others"].items()):
        if not any(s is not None and s.startswith(TEST_ONLY) for s in own):
            errs.append("the program %s is not pinned as a product program and none of its own objects is built "
                        "from a test-only folder: pin it in PRODUCT_PROGRAMS (it is then read), or build it from "
                        "a test folder" % name)
    for name, p in sorted(data["programs"].items()):
        if not p["own"]:
            errs.append("the product program %s has no object of its own on its link line" % name)
        for opt in p["opts"]:
            for part in opt.replace(" ", ",").split(","):
                if part.startswith(("--defsym", "--just-symbols", "--script", "--default-script", "-dT")) or \
                        re.match(r"-T\b(?!text|data|bss)", part) or opt.startswith("-T "):
                    errs.append("%s is linked with %s: a symbol defined on the link line, or a linker script"
                                % (name, part))
                if part.startswith("--wrap=") and part[len("--wrap="):] in names:
                    errs.append("%s is linked with %s: a signing symbol bound to other code at link time"
                                % (name, part))
    exports = set()
    for e in data["libs"].values():
        exports |= e
    pinned = parse_objpins(src["objpins"], errs)
    listed = parse_objsyms(src["objsyms"], errs)
    rbuild = os.path.realpath(build)
    rroot = os.path.realpath(src["root"])
    tables = {}
    seen = set()
    made = data.setdefault("made", {})

    def once(key, text):
        if key not in seen:
            seen.add(key)
            errs.append(text)

    for o in sorted(data["product"]):
        s = data["source"].get(o)
        where = "%s (in %s)" % (s or os.path.relpath(o, build), data["product"][o])
        und, defined = data["syms"][o]
        if s is not None and s not in scanned:
            if s.startswith(TEST_ONLY):
                once(s, "%s: a file of a test-only folder is linked into a product program, and check 9 does not "
                        "read those folders (move it, or name it in LINKED_TEST_FILES so that it is read)" % where)
            else:
                once(s, "%s: linked into a product program and not a file check 9 reads" % where)
            continue
        imported = s is not None and s.startswith(IMPORTED)
        # what it was compiled from
        deps = data["deps"].get(o)
        if deps is None:
            once(("d", o), "%s: its dependency file cannot be read, so the headers it was compiled from are unknown"
                 % where)
        for d in deps or ():
            p = os.path.realpath(d if os.path.isabs(d) else os.path.join(os.path.dirname(o), d))
            if p.startswith(rroot + os.sep):
                rel = os.path.relpath(p, rroot).replace(os.sep, "/")
                if rel not in scanned and not p.startswith(rbuild + os.sep):
                    once(("h", s, rel), "%s is compiled from %s, which check 9 does not read (a test-only folder, "
                                        "another extension): code there is in a product program unseen" % (where, rel))
                    continue
                if rel in scanned:
                    continue
            if p.startswith(rbuild + os.sep):
                rel = os.path.relpath(p, rbuild).replace(os.sep, "/")
                e = data["entry"].get(o) if data.get("entry") else None
                if rel.startswith(THIRD_PARTY) or (e and p == os.path.realpath(e["file"])):
                    continue
                if p not in made:
                    made[p] = generated_plain(p, names, prims)
                if not made[p]:
                    once(("g", s, rel), "%s is compiled from %s, a file made by the build: check 9 does not read "
                                        "it, and it holds more than plain constants" % (where, rel))
            elif not p.startswith("/usr/"):
                once(("x", s, p), "%s is compiled from a file outside the tree, the build and the system's headers"
                     % where)
        # what it needs
        for sym in sorted(und):
            base = re.sub(r"\A__(wrap|real)_", "", sym)
            if sym in REFUSED_SYMBOLS:
                once((s, sym), "%s needs %s: a symbol looked up by name at run time can be any signing function"
                     % (where, sym))
            if (base in exports or LIB_NAME.match(base)) and base not in prims:
                once((s, sym), "%s needs %s, which %s does not classify" % (where, sym, PRIMS))
        if imported:
            continue
        if s is None and o not in data["o0"]:
            continue                       # generated code that names nothing of the closure
        if o not in data["o0"]:
            if (und | set(defined)) & names:
                once(("n", o), "%s names a signing symbol and was not compiled again: its calls are not counted"
                     % where)
            continue
        if s is None:
            once(("gen", o), "%s names a signing symbol and is built from no file check 9 reads" % where)
            continue
        table, serrs = object_table(data, o, r, prims)
        # an object holds signing code when its machine code refers to a signing symbol (which objects are
        # compiled again depends on the build's optimisation; which of them hold signing code does not)
        for e in serrs if table else ():
            once((s, e), "%s: %s" % (where, e))
        for sym in sorted(set(x[0] for x in data["o0"][o][1] if x[2] == "GLOBAL" and x[3] != "UND")) if table else ():
            if sym not in r["globals"] and (s, sym) not in listed and (s, sym) not in r["allnodes"]:
                once((s, sym), "%s defines the global symbol %s in an object that holds signing code, and it is "
                               "neither a node of the closure nor a line of %s" % (where, sym, OBJSYMS))
        if table:
            tables.setdefault(s, {})[cmake_target(o)] = table
        want = {}
        for container, target, cnt, targets in pinned.get(s, ()):
            if targets is None or cmake_target(o) in targets:
                kind = "addr" if target.startswith("&") else "call"
                want[(container, target.lstrip("&"), kind)] = cnt
        for key in sorted(set(table) | set(want)):
            have, pin = table.get(key, 0), want.get(key, 0)
            if have != pin:
                once((s, cmake_target(o), key),
                     "%s: in the machine code %s %s %s %d times, %s pins %d: a signing call the source scan does "
                     "not show, or one removed" % (where, key[0], "takes the address of" if key[2] == "addr"
                                                  else "calls", key[1], have, OBJPINS, pin))
            if have and not key[0].startswith("data:") and \
                    not any((f, key[0]) in r["allnodes"] for f in scanned if f == s or not f.endswith(".c")):
                once((s, key[0], "node"), "%s: the machine code holds the function %s, which refers to %s, and "
                                          "check 9 pinned no such function in its source" % (where, key[0], key[1]))
    return errs, tables


# The reviewers' probes that only the compiled objects can refuse, or that check 10 must refuse on its own when the
# source scan is fooled: each is compiled with the real compile command of a product object and judged against
# the pins of the unchanged tree. (name, what, the source whose object's command is used, the path the probe's
# source is given, {file: as in PROBES}, extra compiler words, a piece of the finding it must raise).
LINKED_PROBES = (
    ("L-B-H2-munch", "n-->secp256k1_schnorrsig_sign32(...) in gz_sg_ch_sign_other: two calls in the machine code",
     "signer/chan_sign.c", "signer/chan_sign.c",
     {"signer/chan_sign.c": (("\ngz_sg_err_t gz_sg_ch_sign_other(", "\n{\n"),
                             "    { unsigned char ax_sig[64], ax_msg[32] = {0}; secp256k1_keypair ax_kp; int ax_n = 1;\n"
                             "      if (ax_n-->secp256k1_schnorrsig_sign32(sg->cfg.secp, ax_sig, ax_msg, &ax_kp, NULL)) ax_n = 0; }\n")},
     (), "gz_sg_ch_sign_other calls secp256k1_schnorrsig_sign32 2 times, tools/ax-signing-objects.txt pins 1"),
    ("L-B-H3-pointer", "the pinned primitive of gz_sg_tw_sign handed on as a pointer: an address, not a call",
     "signer/tower.c", "signer/tower.c",
     {"signer/tower.c": ("replace", "    ok = secp256k1_schnorrsig_sign32(k->ctx, sig, digest, &k->kp, aux);",
                         "    ok = ((int (*)())ax_call5)((void *)secp256k1_schnorrsig_sign32, k->ctx, sig, digest, &k->kp, aux);"),
      "signer/ax_call5.h": (None, "int ax_call5();\n")},
     ("-include", "ax_call5.h"), "gz_sg_tw_sign takes the address of secp256k1_schnorrsig_sign32 1 times"),
    ("L-B-H4-alias", "__attribute__((alias(\"gz_sg_partial\"))) in signer/round.c",
     "signer/round.c", "signer/round.c",
     {"signer/round.c": (None, "\ngz_sg_err_t ax_partial2() __attribute__((alias(\"gz_sg_partial\")));\n")},
     (), "are one function under 2 names (an alias)"),
    ("L-B-H4-alias-global", "the same alias: a global symbol that is no node of the closure",
     "signer/round.c", "signer/round.c",
     {"signer/round.c": (None, "\ngz_sg_err_t ax_partial2() __attribute__((alias(\"gz_sg_partial\")));\n")},
     (), "defines the global symbol ax_partial2"),
    ("L-B-H4-weak", "a weak definition in an object that holds signing code",
     "signer/round.c", "signer/round.c",
     {"signer/round.c": (None, "\n__attribute__((weak)) int ax_weak(void) { return 0; }\n")},
     (), "the symbol ax_weak is weak"),
    ("L-B-H4-digraph", "a digraph body exporting the signer's raw wrapper sign32",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\ngz_sg_err_t ax_probe_digraph(const gz_signer_t *sg, const secp256k1_keypair *kp,\n"
                                "    const uint8_t xonly[32], const uint8_t msg[32], uint8_t sig[64])\n"
                                "<% return sign32(sg, kp, xonly, msg, sig); %>\n")},
     (), "the machine code holds the function ax_probe_digraph, which refers to sign32"),
    ("L-B-H4-define-flag", "a -D macro on the command line that names the primitive",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nint ax_probe_flag(void *c, unsigned char *s) { return AX_F(c, s, s, 0, 0); }\n")},
     ("-DAX_F=secp256k1_schnorrsig_sign32",), "the machine code holds the function ax_probe_flag"),
    ("L-A-R4-dlsym", "dlsym with a name built at run time",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nextern void *dlsym(void *, const char *);\n"
                                "void *ax_probe_dl(void *h, const char *n) { return dlsym(h, n); }\n")},
     (), "needs dlsym"),
    ("L-A-R5-asm-label", "the primitive under another name by a split asm label, and a new caller",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nextern int ax_other(void *, void *, void *, void *, void *)\n"
                                "    __asm__(\"secp256k1_schnorrsig_\" \"sign32\");\n"
                                "int ax_probe_r5(void *c, unsigned char *s) { return ax_other(c, s, s, 0, 0); }\n")},
     (), "the machine code holds the function ax_probe_r5, which refers to secp256k1_schnorrsig_sign32"),
    ("L-A-R6-static-alias", "a static alias of sign32 and a new exported caller",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nstatic gz_sg_err_t ax_alias6() __attribute__((alias(\"sign32\")));\n"
                                "gz_sg_err_t ax_probe_r6(void *a) { return ax_alias6(a, a, a, a, a); }\n")},
     (), "ax_alias6, sign32 are one function under 2 names"),
    ("L-A-R7-asm-row", "an asm label naming gz_sg_partial and a new caller, in program/rsigner.c",
     "program/rsigner.c", "program/rsigner.c",
     {"program/rsigner.c": (None, "\nextern int ax_asm7() __asm__(\"gz_sg_partial\");\n"
                                  "int ax_probe_r7(void) { return ax_asm7(); }\n")},
     (), "the machine code holds the function ax_probe_r7, which refers to gz_sg_partial"),
    ("L-A-R8-test-header", "a static inline signer in a header under signer/tests/, called from a new signer function",
     "signer/signer.c", "signer/signer.c",
     {"signer/tests/ax_inline.h": (None, "static inline int ax_inline_sign(void *c, unsigned char *s)\n"
                                         "{ return secp256k1_schnorrsig_sign32(c, s, s, 0, 0); }\n"),
      "signer/signer.c": (None, "\n#include \"tests/ax_inline.h\"\n"
                                "int ax_probe_r8(void *c, unsigned char *s) { return ax_inline_sign(c, s); }\n")},
     (), "is compiled from signer/tests/ax_inline.h, which check 9 does not read"),
    ("L-A-R8-test-header-code", "the same: the header's function is in the machine code and in no pin",
     "signer/signer.c", "signer/signer.c",
     {"signer/tests/ax_inline.h": (None, "static inline int ax_inline_sign(void *c, unsigned char *s)\n"
                                         "{ return secp256k1_schnorrsig_sign32(c, s, s, 0, 0); }\n"),
      "signer/signer.c": (None, "\n#include \"tests/ax_inline.h\"\n"
                                "int ax_probe_r8(void *c, unsigned char *s) { return ax_inline_sign(c, s); }\n")},
     (), "the machine code holds the function ax_inline_sign, which refers to secp256k1_schnorrsig_sign32"),
    ("L-A-R9b-generated-header", "a signing macro in a header made by the build, used in the signer",
     "signer/signer.c", "signer/signer.c",
     {"BUILD/ax_gen/ax_gen.h": (None, "#define AX_GEN(c, s) secp256k1_schnorrsig_sign32(c, s, s, 0, 0)\n"),
      "signer/signer.c": (None, "\n#include \"ax_gen.h\"\nint ax_probe_r9b(void *c, unsigned char *s) { return AX_GEN(c, s); }\n")},
     ("-IBUILD/ax_gen",), "a file made by the build: check 9 does not read it"),
    ("L-A-R10-def", "a signing function in a .def file included into the signer",
     "signer/signer.c", "signer/signer.c",
     {"signer/rv_body.def": (None, "int ax_probe_r10(void *c, unsigned char *s) { return secp256k1_schnorrsig_sign32(c, s, s, 0, 0); }\n"),
      "signer/signer.c": (None, "\n#include \"rv_body.def\"\n")},
     (), "is compiled from signer/rv_body.def, which check 9 does not read"),
    ("L-A-R11-loop", "the wrapper's one call in a loop: the same count, the body changed (refused by check 9's hash; "
                     "here the control that a loop alone does not change the machine code's count)",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nint ax_probe_r11(void *c, unsigned char *s)\n{\n    int i, k = 0;\n"
                                "    for (i = 0; i < 4; i++) k += secp256k1_schnorrsig_sign32(c, s + 64 * i, s, 0, 0);\n"
                                "    return k;\n}\n")},
     (), "the machine code holds the function ax_probe_r11"),
    ("L-A-R12b-paste", "a##_##b spelling the signing call",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\n#define RV_K(a, b) a##_##b\n"
                                "int ax_probe_r12b(void *c) { return RV_K(secp256k1, schnorrsig_sign32)(c, 0, 0, 0, 0); }\n")},
     (), "the machine code holds the function ax_probe_r12b, which refers to secp256k1_schnorrsig_sign32"),
    ("L-A-R13-digraph", "a second caller of gz_sg_partial whose body is in digraphs",
     "program/rsigner.c", "program/rsigner.c",
     {"program/rsigner.c": (None, "\nint ax_probe_r13(void) <% return gz_sg_partial(0, 0, 0, 0, 0, 0); %>\n")},
     (), "the machine code holds the function ax_probe_r13, which refers to gz_sg_partial"),
    ("L-A-R13b-digraph-define", "%:define RV_D gz_sg_partial and a new caller",
     "program/rsigner.c", "program/rsigner.c",
     {"program/rsigner.c": (None, "\n%:define RV_D gz_sg_partial\nint ax_probe_r13b(void) { return RV_D(0, 0, 0, 0, 0, 0); }\n")},
     (), "the machine code holds the function ax_probe_r13b"),
    ("L-A-R15-inline-asm", "inline assembly that calls the primitive",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nvoid ax_probe_r15(void)\n{\n"
                                "    __asm__(\"call secp256k1_schnorrsig\" \"_sign32@PLT\");\n}\n")},
     (), "the machine code holds the function ax_probe_r15, which refers to secp256k1_schnorrsig_sign32"),
    ("L-A-R16-openssl", "ECDSA_do_sign of libcrypto in a new function of program/net.c",
     "program/net.c", "program/net.c",
     {"program/net.c": (None, "\nextern void *ECDSA_do_sign(const unsigned char *, int, void *);\n"
                              "void *ax_probe_ossl(const unsigned char *d, void *k) { return ECDSA_do_sign(d, 32, k); }\n")},
     (), "the machine code holds the function ax_probe_ossl, which refers to ECDSA_do_sign"),
    ("L-B-M3-openssl-export", "a libcrypto function the classification does not hold and no prefix names",
     "program/net.c", "program/net.c",
     {"program/net.c": (None, "\nextern int o2i_ECPublicKey();\nint ax_probe_o2i(void) { return o2i_ECPublicKey(); }\n")},
     (), "needs o2i_ECPublicKey, which tools/ax-sign-primitives.txt does not classify"),
    ("L-A-R17-shadow-macro", "a new file whose local macro of the same name hid gz_sg_ch_penalties",
     "program/net.c", "program/ax_probe_r17.c",
     {"program/ax_probe_r17.c": (None, "extern int gz_sg_ch_penalties();\n"
                                       "#define gz_sg_ch_penalties(a, b, c) (gz_sg_ch_penalties)(a, b, c)\n"
                                       "int ax_probe_r17(void *a) { return gz_sg_ch_penalties(a, a, a); }\n")},
     (), "linked into a product program and not a file check 9 reads"),
    ("L-A-R24-handmade", "a signature made by hand from secret-key arithmetic",
     "signer/signer.c", "signer/signer.c",
     {"signer/signer.c": (None, "\nint ax_probe_bip340(const secp256k1_context *c, unsigned char *s, const unsigned char *e,\n"
                                "    const unsigned char *k)\n{\n"
                                "    return secp256k1_ec_seckey_tweak_mul(c, s, e) && secp256k1_ec_seckey_tweak_add(c, s, k);\n}\n")},
     (), "the machine code holds the function ax_probe_bip340"),
)


def probe_overlay(root, files):
    """{file: text} for a probe's {file: (anchor or None, text) | ("replace", old, new)}, or None when it cannot
    be made."""
    overlay = {}
    for f, spec in files.items():
        p = os.path.join(root, f)
        old = ""
        if os.path.isfile(p):
            with open(p, encoding="utf-8") as fh:
                old = fh.read()
        if spec[0] == "replace":
            if spec[1] not in old:
                return None
            overlay[f] = old.replace(spec[1], spec[2], 1)
            continue
        anchor, text = spec
        at = 0
        for a in anchor or ():
            at = old.find(a, at)
            if at < 0:
                return None
            at += len(a)
        overlay[f] = old + text if anchor is None else old[:at] + text + old[at:]
    return overlay


def run_linked_probes(root, data, src):
    """[(name, what, refused, finding or why not)]: each LINKED_PROBE compiled and judged alone."""
    import tempfile
    nm, readelf = data["tools"]
    out = []
    for name, what, base, as_source, files, flags, expect in LINKED_PROBES:
        o = next((x for x in sorted(data["product"]) if data["source"].get(x) == base and data["entry"].get(x)), None)
        overlay = probe_overlay(root, files)
        if o is None or overlay is None:
            out.append((name, what, False, "the probe cannot be made"))
            continue
        e = dict(data["entry"][o])
        with tempfile.TemporaryDirectory() as tmp:
            for f, text in overlay.items():
                p = os.path.join(tmp, f)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "w", encoding="utf-8") as fh:
                    fh.write(text)
            obj = os.path.join(tmp, "probe.o")
            cmd = o0_command(e, obj, obj + ".d")
            real = e["file"]
            cmd = [os.path.join(tmp, as_source) if x == real else x for x in cmd]
            cmd += ["-iquote", os.path.dirname(real)]
            cmd += [x.replace("BUILD/", os.path.join(tmp, "BUILD") + "/") if x.startswith("-IBUILD/") else x for x in flags]
            if "-include" in flags:
                cmd[cmd.index("-include") + 1] = os.path.join(tmp, os.path.dirname(as_source), flags[flags.index("-include") + 1])
            try:
                run_tool(cmd, cwd=e["directory"])
                o0 = read_object(readelf, obj)
                syms = run_nm(nm, [obj])[obj]
                deps = read_deps(obj + ".d")
            except OSError as err:
                out.append((name, what, False, "the probe does not compile: %s" % err))
                continue
            # the probe's files stand where they would in the tree, or in the build
            mapped = []
            for d in deps or ():
                p = os.path.realpath(d if os.path.isabs(d) else os.path.join(e["directory"], d))
                t = os.path.realpath(tmp) + os.sep
                if p.startswith(t + "BUILD" + os.sep):
                    p = os.path.join(os.path.realpath(data["build"]), p[len(t) + 6:])
                elif p.startswith(t):
                    p = os.path.join(os.path.realpath(root), p[len(t):])
                mapped.append(p)
        d = dict(data)
        prog = data["product"][o]
        d["product"] = {o: prog}
        d["programs"] = {prog: data["programs"][prog]}
        d["others"] = {}
        d["source"] = {o: as_source}
        d["syms"] = {o: syms}
        d["deps"] = {o: mapped}
        d["o0"] = {o: o0}
        errs = [x for x in judge_linked(d, src)[0] if not x.startswith("the product program ")]
        hit = [x for x in errs if expect in x]
        if hit:
            out.append((name, what, True, hit[0]))
        elif errs:
            out.append((name, what, False, "refused, but not for the expected reason: " + errs[0]))
        else:
            out.append((name, what, False, "PASS (unseen)"))
    return out


def link_line_faults():
    """Check 10's reading of link lines, on lines as CMake writes them and on lines it must refuse."""
    import tempfile
    bad = []
    with tempfile.TemporaryDirectory() as tmp:
        def got(lines):
            try:
                return parse_link(lines, tmp)
            except OSError as e:
                return e
        # rev b H-1: CMake quotes the objects of a target whose name holds a dash
        g = got(['/usr/bin/cc -O3 -DNDEBUG "CMakeFiles/gazpacho-tower.dir/main.c.o" "CMakeFiles/gazpacho-tower.dir/twrpc.c.o" '
                 '-o gazpacho-tower  libx.a /usr/lib/x86_64-linux-gnu/libcrypto.so'])
        if isinstance(g, OSError) or len(g[2]) != 2 or len(g[3]) != 1 or len(g[4]) != 1:
            bad.append("quoted objects on a link line are not read")
        with open(os.path.join(tmp, "objs.rsp"), "w") as f:
            f.write('"a b.o" c.o\nlibx.a\n')
        g = got(["cc @objs.rsp -o x"])
        if isinstance(g, OSError) or len(g[2]) != 2 or len(g[3]) != 1:
            bad.append("objects in a response file are not read")
        if not isinstance(got(["cc @missing.rsp -o x"]), OSError):
            bad.append("a response file that cannot be read was not refused")
        if not isinstance(got(["cc a.o strange.token -o x"]), OSError):
            bad.append("a word on a link line that is no object, archive, library or option was not refused")
        if not isinstance(got(["cc a.o -o x", "cc b.o -o y"]), OSError):
            bad.append("two link lines in one link.txt were not refused")
        g = got(["/usr/bin/ar qc libx.a a.o", "/usr/bin/ar q libx.a b.o", "/usr/bin/ranlib libx.a"])
        if isinstance(g, OSError) or len(g[2]) != 2:
            bad.append("an archive made by two ar lines is not read whole")
        # rev b M-6: tools that say nothing, and an archive that holds more than its ar line names
        def script(name, body):
            p = os.path.join(tmp, name)
            with open(p, "w") as f:
                f.write("#!/bin/sh\n" + body + "\n")
            os.chmod(p, 0o755)
            return p
        try:
            run_nm(script("nm-silent", "exit 0"), [os.path.join(tmp, "a.o"), os.path.join(tmp, "b.o")])
            bad.append("an nm that prints nothing was not refused")
        except OSError:
            pass
        try:
            run_nm(script("nm-fails", "exit 1"), [os.path.join(tmp, "a.o")])
            bad.append("an nm that fails was not refused")
        except OSError:
            pass
        try:
            if archive_fault(script("ar-three", "echo a.o; echo b.o; echo hidden.o"), "libx.a", ["a.o", "b.o"]) is None:
                bad.append("an archive with a member its ar line does not name was not refused")
            if archive_fault(script("ar-two", "echo a.o; echo b.o"), "libx.a", ["a.o", "b.o"]) is not None:
                bad.append("an archive that is what its ar line names was refused")
        except OSError as e:
            bad.append("the archive check cannot run: %s" % e)
    return bad


def check_linked(root, build, src, nm="nm"):
    """10, then the same build's facts with one fault at a time and every LINKED_PROBE, each of which must be
    refused."""
    errs, data = gather_linked(root, build, src, nm)
    if errs:
        return errs
    errs, tables = judge_linked(data, src)
    if errs:
        return errs
    own = sum(len(p["own"]) for p in data["programs"].values())
    named = set(o for p in data["programs"].values() for o in p["objects"] if o in data["product"])
    read = set(o for o in data["syms"] if o in data["deps"] and data["deps"][o])
    if named != read or own != data["named"] or not data["o0"]:
        return ["the objects read (%d) are not the objects named on the link lines and in the archives (%d)"
                % (len(read), len(named))]
    for bad in link_line_faults():
        errs.append("selftest: " + bad)

    def fault(name, expect, **change):
        d = dict(data)
        for k, v in change.items():
            d[k] = dict(data[k])
            d[k].update(v)
        if not [e for e in judge_linked(d, src)[0] if expect in e]:
            errs.append("selftest: linked fault %s was not refused" % name)

    obj = lambda f, prog=None: next((o for o in sorted(data["product"]) if data["source"].get(o) == f
                                     and (prog is None or data["product"][o] == prog)), None)
    lobby, signer, tower = obj("core/tree/model.c"), obj("signer/chan_sign.c"), obj("program/tower/main.c")
    if not lobby or not signer or not tower:
        return ["selftest: the objects of core/tree/model.c, signer/chan_sign.c and program/tower/main.c are not "
                "in a product program"]
    und = lambda o, more: {o: (data["syms"][o][0] | set(more), data["syms"][o][1])}
    fault("test-folder-linked", "a file of a test-only folder is linked into a product program",
          source={lobby: "signer/tests/ax_probe.c"})
    # rev b H-1, rev a R20: an object of an exempt folder among a dash-named program's own objects
    fault("test-object-own", "tests/ax_wrap.c (in gazpacho-tower",
          source={tower: "tests/ax_wrap.c"})
    fault("unclassified-symbol", "needs secp256k1_frost_partial_sign, which",
          syms=und(lobby, ["secp256k1_frost_partial_sign"]))
    fault("unseen-signing-symbol", "names a signing symbol and was not compiled again",
          syms=und(lobby, ["gz_sg_ch_penalties"]))
    fault("lookup-by-name", "needs dlsym", syms=und(lobby, ["dlsym"]))
    fault("generated-code-signs", "is built from no file check 9 reads", source={signer: None})
    fault("dependency-file-gone", "its dependency file cannot be read", deps={lobby: None})
    fault("header-unread", "which check 9 does not read",
          deps={lobby: list(data["deps"][lobby]) + [os.path.join(root, "signer/tests/test_signer_round.c")]})
    relocs, symbols = data["o0"][signer]
    more = dict(relocs)
    k = ("gz_sg_ch_sign_other", "secp256k1_schnorrsig_sign32", "call")
    more[k] = relocs.get(k, 0) + 1
    fault("object-count", "gz_sg_ch_sign_other calls secp256k1_schnorrsig_sign32 2 times", o0={signer: (more, symbols)})
    fewer = dict(relocs)
    fewer.pop(k, None)
    fault("object-count-removed", "gz_sg_ch_sign_other calls secp256k1_schnorrsig_sign32 0 times", o0={signer: (fewer, symbols)})
    turned = dict(fewer)
    turned[(k[0], k[1], "addr")] = 1
    fault("object-call-to-address", "gz_sg_ch_sign_other takes the address of secp256k1_schnorrsig_sign32 1 times",
          o0={signer: (turned, symbols)})
    fault("object-alias", "are one function under 2 names",
          o0={signer: (relocs, symbols + [("ax_alias", "FUNC", "GLOBAL", s[3], s[4]) for s in symbols
                                          if s[0] == "gz_sg_ch_sign_other"])})
    fault("object-ifunc", "is an indirect function", o0={signer: (relocs, symbols + [("ax_if", "IFUNC", "GLOBAL", "1", "0")])})
    fault("object-global", "defines the global symbol ax_new_entry",
          o0={signer: (relocs, symbols + [("ax_new_entry", "FUNC", "GLOBAL", "1", "ffff")])})
    for name, change, expect in (
            ("program-missing", {"programs": dict((k, v) for k, v in data["programs"].items() if k != "gazpacho-tower")},
             "the product program gazpacho-tower is not in the build"),
            ("program-unpinned", {"others": dict(data["others"], ax_new_tool=["program/main.c"])},
             "the program ax_new_tool is not pinned as a product program"),
            ("program-no-object", {"programs": dict(data["programs"], gazpacho=dict(data["programs"]["gazpacho"], own=[]))},
             "the product program gazpacho has no object of its own"),
            ("link-defsym", {"programs": dict(data["programs"], gazpacho=dict(
                data["programs"]["gazpacho"], opts=["-Wl,--defsym=ax_x=gz_sg_partial"]))}, "a symbol defined on the link line"),
            ("link-script", {"programs": dict(data["programs"], gazpacho=dict(
                data["programs"]["gazpacho"], opts=["-Wl,--just-symbols=ax.o"]))}, "or a linker script"),
            ("link-wrap", {"programs": dict(data["programs"], gazpacho=dict(
                data["programs"]["gazpacho"], opts=["-Wl,--wrap=secp256k1_schnorrsig_sign32"]))}, "bound to other code at link time")):
        d = dict(data)
        d.update(change)
        if not [e for e in judge_linked(d, src)[0] if expect in e]:
            errs.append("selftest: linked fault %s was not refused" % name)
    n_faults = 20 + 10
    probes = run_linked_probes(root, data, src)
    for name, what, ok, why in probes:
        if not ok:
            errs.append("selftest: linked probe %s (%s) was not refused as required: %s" % (name, what, why))
    if not errs:
        print("ax_register_linked: %d product programs; %d own objects named, %d read; %d archive members named, %d read; "
              "%d objects read in all (%d of them empty translation units); %d compiled again, %d of them hold signing code; "
              "%d libraries read; %d faults and %d probes refused"
              % (len(data["programs"]), data["named"], own, len(data["members"]),
                 len(set(o for o in data["members"] if o in read)), len(read), data["empty"],
                 len(data["o0"]), sum(len(t) for t in tables.values()), len(data["libs"]), n_faults, len(probes)))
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
     "macro AX_PROBE_CAT pastes \"secp256k1_schnorrsig_...\""),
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
    # ---- fix round 1 of #422: the reviewers' probes (rev a: R..; rev b: H-.., M-..), each a way round the scan as
    # it stood at 623b37f3. The ones only the compiled objects can refuse are in LINKED_PROBES (check 10).
    ("B-H2-munch", "n-->secp256k1_schnorrsig_sign32(...): a second signing call that a wrong cut of \"-->\" hides",
     {"signer/chan_sign.c": (("\ngz_sg_err_t gz_sg_ch_sign_other(", "\n{\n"),
                             "    { unsigned char ax_sig[64], ax_msg[32] = {0}; secp256k1_keypair ax_kp; int ax_n = 1;\n"
                             "      if (ax_n-->secp256k1_schnorrsig_sign32(sg->cfg.secp, ax_sig, ax_msg, &ax_kp, NULL)) ax_n = 0; }\n")},
     "gz_sg_ch_sign_other references secp256k1_schnorrsig_sign32 2 times, tools/ax-signing-reach.txt pins 1"),
    ("B-H3-pointer-arg", "the one pinned primitive of gz_sg_tw_sign handed to unregistered code as a pointer",
     {"signer/tower.c": ("replace", "    ok = secp256k1_schnorrsig_sign32(k->ctx, sig, digest, &k->kp, aux);",
                         "    ok = ax_call5((void *)secp256k1_schnorrsig_sign32, k->ctx, sig, digest, &k->kp, aux);")},
     "gz_sg_tw_sign uses secp256k1_schnorrsig_sign32, a signature primitive, other than as a direct call"),
    ("B-H3-pointer-assign", "(ax_fp = secp256k1_schnorrsig_sign32)(...): the primitive assigned, then called",
     {"signer/tower.c": ("replace", "    ok = secp256k1_schnorrsig_sign32(k->ctx, sig, digest, &k->kp, aux);",
                         "    ok = (ax_fp = secp256k1_schnorrsig_sign32)(k->ctx, sig, digest, &k->kp, aux);")},
     "gz_sg_tw_sign uses secp256k1_schnorrsig_sign32, a signature primitive, other than as a direct call"),
    ("B-H3-row-pointer", "(ax_gp = gz_sg_partial)(...): a listed row assigned to a pointer in its one caller",
     {"program/rsigner.c": (("\nstatic int rs_partial(", "\n{\n"),
                            "    { gz_sg_err_t (*ax_gp)(); (void)(ax_gp = gz_sg_partial); }\n")},
     "rs_partial uses gz_sg_partial other than as a direct call"),
    ("B-H3-row-returned", "a listed row returned as a pointer from a new function",
     {"program/rsigner.c": (None, "\nvoid *ax_probe_ret(void)\n{\n    return (void *)gz_sg_partial;\n}\n")},
     "ax_probe_ret uses gz_sg_partial other than as a direct call"),
    ("B-H4-alias", "__attribute__((alias(\"gz_sg_partial\"))): a second name for a listed row, and its caller elsewhere",
     {"signer/round.c": (None, "\ngz_sg_err_t ax_partial2() __attribute__((alias(\"gz_sg_partial\")));\n"),
      "program/ax_probe_h4.c": (None, "int ax_probe_h4(void) { return ax_partial2(); }\n")},
     "signer/round.c: the attribute alias gives a symbol another name or another body"),
    ("B-H4-digraph-body", "a function whose body is written in digraphs <% %>, exporting the signer's raw wrapper",
     {"signer/signer.c": (None, "\ngz_sg_err_t ax_probe_digraph(const gz_signer_t *sg, const secp256k1_keypair *kp,\n"
                                "    const uint8_t xonly[32], const uint8_t msg[32], uint8_t sig[64])\n"
                                "<% return sign32(sg, kp, xonly, msg, sig); %>\n")},
     "signer/signer.c ax_probe_digraph signs (sign32)"),
    ("B-H4-pragma-weak", "#pragma weak on a new name that stands for a listed row",
     {"signer/round.c": (None, "\n#pragma weak ax_partial3 = gz_sg_partial\n")},
     "signer/round.c: #pragma weak ax_partial3 = gz_sg_partial"),
    ("B-H4-pragma-extname", "#pragma redefine_extname: another name bound to the signing call",
     {"signer/signer.c": (None, "\n#pragma redefine_extname ax_other secp256k1_schnorrsig_sign32\n")},
     "signer/signer.c: #pragma redefine_extname"),
    ("B-H4-paste3", "a three-part paste a##_musig_partial_##b",
     {"signer/round.c": (None, "\n#define AX_P3(a, b) a##_musig_partial_##b\n"
                               "int ax_probe_p3x(void *c) { return AX_P3(secp256k1, sign)(c, 0, 0, 0, 0, 0); }\n")},
     "macro AX_P3 pastes two of its parameters"),
    ("B-H4-trigraph", "a body written with trigraphs",
     {"signer/signer.c": (None, "\nint ax_probe_tri(void) ??< return 0; ??>\n")},
     "signer/signer.c: a trigraph"),
    ("B-M3-openssl", "a new product function that signs with OpenSSL (ECDSA_do_sign)",
     {"program/net.c": (None, "\nvoid *ax_probe_ossl(const unsigned char *d, void *k)\n{\n"
                              "    return ECDSA_do_sign(d, 32, k);\n}\n")},
     "program/net.c ax_probe_ossl signs (ECDSA_do_sign)"),
    ("B-M3-openssl-new", "a call of an OpenSSL function the classification does not hold",
     {"program/net.c": (None, "\nint ax_probe_ossl2(void *c, unsigned char *s, size_t *n)\n{\n"
                              "    return EVP_PKEY_sign_message_final(c, s, n);\n}\n")},
     "EVP_PKEY_sign_message_final, which tools/ax-sign-primitives.txt does not classify"),
    ("B-M3-handmade-openssl", "a signature made by hand with OpenSSL's point and scalar arithmetic",
     {"program/net.c": (None, "\nint ax_probe_hand(void *g, void *r, void *k, void *c)\n{\n"
                              "    return EC_POINT_mul(g, r, k, 0, 0, c) && BN_mod_mul(r, k, k, k, c);\n}\n")},
     "program/net.c ax_probe_hand reaches a signature (through BN_mod_mul, EC_POINT_mul) and is not pinned"),
    ("B-M4-key-hook", "a new function that signs any 32 bytes through the key hook (h->crypto.sign)",
     {"core/lobby/host.c": (None, "\nint ax_probe_hook(gz_lobby_host_t *h, const uint8_t d[32], uint8_t sig[64])\n{\n"
                                  "    return h->crypto.sign(h->crypto.ctx, GZ_LOBBY_KEY_HOST, d, sig);\n}\n")},
     "core/lobby/host.c ax_probe_hook reaches a signature (through member:sign) and is not pinned"),
    ("B-M5-loop", "the one pinned signing call of the signer's wrapper put in a loop over caller-given messages (rev a R11)",
     {"signer/signer.c": ("replace", "    ok = secp256k1_schnorrsig_sign32(sg->cfg.secp, sig, msg, kp, aux);",
                          "    for (ok = 0; ok < 4; ok++) secp256k1_schnorrsig_sign32(sg->cfg.secp, sig + 64 * ok, msg + 32 * ok, kp, aux);")},
     "sign32 references loop:secp256k1_schnorrsig_sign32 1 times, tools/ax-signing-reach.txt pins 0"),
    ("B-M5-goto-loop", "the same, the loop made with a backward goto",
     {"signer/signer.c": ("replace", "    ok = secp256k1_schnorrsig_sign32(sg->cfg.secp, sig, msg, kp, aux);",
                          "    ax_again: ok = secp256k1_schnorrsig_sign32(sg->cfg.secp, sig, msg, kp, aux);\n"
                          "    if (ok && msg[0]) { msg++; goto ax_again; }")},
     "sign32 references loop:secp256k1_schnorrsig_sign32 1 times, tools/ax-signing-reach.txt pins 0"),
    ("B-M5-other-message", "the pinned call unchanged in count, signing another message (an edit of a 3b.1 site)",
     {"signer/signer.c": ("replace", "    ok = secp256k1_schnorrsig_sign32(sg->cfg.secp, sig, msg, kp, aux);",
                          "    ok = secp256k1_schnorrsig_sign32(sg->cfg.secp, sig, xonly, kp, aux);")},
     "signer/signer.c sign32 references tokens:"),
    ("B-M5-handmade", "a signature made by hand from secret-key arithmetic (rev a R24)",
     {"signer/signer.c": (None, "\nint ax_probe_bip340(const secp256k1_context *c, unsigned char *s, const unsigned char *e,\n"
                                "    const unsigned char *d, const unsigned char *k)\n{\n"
                                "    memcpy(s, d, 32);\n"
                                "    return secp256k1_ec_seckey_tweak_mul(c, s, e) && secp256k1_ec_seckey_tweak_add(c, s, k);\n}\n")},
     "signer/signer.c ax_probe_bip340 reaches a signature (through secp256k1_ec_seckey_tweak_add, secp256k1_ec_seckey_tweak_mul)"),
    ("B-M5-nonce-copy", "a helper that copies a saved secret nonce (a nonce used twice; rev a R14b)",
     {"signer/round.c": (None, "\nvoid ax_probe_reuse(secp256k1_musig_secnonce *to, const secp256k1_musig_secnonce *from)\n{\n"
                               "    memcpy(to, from, sizeof *to);\n}\n")},
     "signer/round.c ax_probe_reuse reaches a signature (through secp256k1_musig_secnonce) and is not pinned"),
    ("A-R1-pointer-arg", "gz_sg_partial passed as a function-pointer argument from a new file to a runner elsewhere",
     {"program/ax_probe_r1.c": (None, "int ax_probe_r1(void) { return ax_runner(gz_sg_partial); }\n")},
     "program/ax_probe_r1.c: ax_probe_r1 uses gz_sg_partial other than as a direct call"),
    ("A-R2-port-call", "a new function of the channel engine calling the signer port's sign_other on any state",
     {"core/channel/chan_engine.c": (None, "\nint ax_probe_r2(gz_che_t *e, void *st)\n{\n"
                                           "    return e->cfg.signer.sign_other(e->cfg.signer.ctx, st, 0, 0);\n}\n")},
     "core/channel/chan_engine.c ax_probe_r2 reaches a signature (through member:sign_other) and is not pinned"),
    ("A-R2b-port-second", "a second call of the round signer's callback p->partial in the node",
     {"core/node/signslot.c": (("\nstatic int sgp_partial(", "\n{\n"),
                               "    if (ctx == NULL) return ((const gz_round_signer_t *)ctx)->partial(0, 0, 0, 0, 0, 0);\n")},
     "sgp_partial references member:partial 2 times, tools/ax-signing-reach.txt pins 1"),
    ("A-R2c-port-macro", "a macro that calls the signer port, so that its users would be consumers unseen",
     {"core/channel/chan_engine.c": (None, "\n#define AX_PORT(e, st) (e)->cfg.signer.sign_other((e)->cfg.signer.ctx, st, 0, 0)\n")},
     "core/channel/chan_engine.c: the macro AX_PORT uses the signing port member sign_other"),
    ("A-R4-dlsym", "dlsym with the primitive's name split over two literals",
     {"signer/signer.c": (None, "\nvoid *ax_probe_dl(void *h)\n{\n"
                                "    return dlsym(h, \"secp256k1_schnorrsig_\" \"sign32\");\n}\n")},
     "signer/signer.c: ax_probe_dl holds the name secp256k1_schnorrsig_sign32 in a string"),
    ("A-R4-dlsym-built", "dlsym with a name built at run time",
     {"signer/signer.c": (None, "\nvoid *ax_probe_dl2(void *h, const char *n)\n{\n    return dlsym(h, n);\n}\n")},
     "signer/signer.c: dlsym: refused"),
    ("A-R5-asm-split", "an asm label whose name is split over two literals",
     {"signer/signer.c": (None, "\nextern int ax_probe_asm5(void *, void *, void *, void *, void *)\n"
                                "    __asm__(\"secp256k1_schnorrsig_\" \"sign32\");\n")},
     "signer/signer.c: <file scope> holds asm"),
    ("A-R6-static-alias", "a static alias of the signer's own wrapper sign32, and a new exported caller",
     {"signer/signer.c": (None, "\nstatic gz_sg_err_t ax_alias6() __attribute__((alias(\"sign32\")));\n"
                                "gz_sg_err_t ax_probe_r6(void *a) { return ax_alias6(a, a, a, a, a); }\n")},
     "signer/signer.c: the attribute alias"),
    ("A-R7-asm-row", "an asm label naming a listed row, and a new caller",
     {"program/rsigner.c": (None, "\nextern int ax_probe_asm7() __asm__(\"gz_sg_partial\");\n"
                                  "int ax_probe_r7(void) { return ax_probe_asm7(); }\n")},
     "program/rsigner.c: file scope holds the name gz_sg_partial in a string"),
    ("A-R9-build-folder", "a signing function in a folder whose name starts with build, below signer/",
     {"signer/buildhelp/ax_probe_r9.c": (None, "int ax_probe_r9(secp256k1_context *c, %s)\n{\n"
                                               "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "signer/buildhelp/ax_probe_r9.c ax_probe_r9 signs"),
    ("A-R9b-header-macro", "a signing macro in a header of a folder the walk used to skip, used in the signer",
     {"signer/build_gen/ax_probe_r9b.h": (None, "#define AX_R9B(c, s, m, k) secp256k1_schnorrsig_sign32(c, s, m, k, NULL)\n"),
      "signer/signer.c": (None, "\nint ax_probe_r9b(secp256k1_context *c, %s) { return AX_R9B(c, sig, m, kp); }\n" % P_SIG)},
     "signer/build_gen/ax_probe_r9b.h: the macro AX_R9B names secp256k1_schnorrsig_sign32: an alias"),
    ("A-R9c-deps-folder", "a signing function in a folder named _deps below core/node/",
     {"core/node/_deps/ax_probe_r9c.c": (None, "int ax_probe_r9c(secp256k1_context *c, %s)\n{\n"
                                               "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "core/node/_deps/ax_probe_r9c.c ax_probe_r9c signs"),
    ("A-R23-dot-folder", "a signing function in a dot folder below core/",
     {"core/.hidden/ax_probe_r23.c": (None, "int ax_probe_r23(secp256k1_context *c, %s)\n{\n"
                                            "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "core/.hidden/ax_probe_r23.c ax_probe_r23 signs"),
    ("A-R10-def-include", "a signing function in a .def file included into the signer",
     {"signer/signer.c": (None, "\n#include \"rv_body.def\"\n")},
     "signer/signer.c: #include \"rv_body.def\""),
    ("A-R10-import", "the same through #import",
     {"signer/signer.c": (None, "\n#import \"rv_body.def\"\n")},
     "signer/signer.c: #include \"rv_body.def\""),
    ("A-R10-macro-include", "an #include whose file is named by a macro",
     {"signer/signer.c": (None, "\n#define AX_INC \"rv_body.h\"\n#include AX_INC\n")},
     "signer/signer.c: #include AX_INC"),
    ("A-R12b-paste", "a##_##b spelling the signing call",
     {"signer/signer.c": (None, "\n#define RV_K(a, b) a##_##b\n"
                                "int ax_probe_r12b(void *c) { return RV_K(secp256k1, schnorrsig_sign32)(c, 0, 0, 0, 0); }\n")},
     "macro RV_K pastes two of its parameters"),
    ("A-R13-digraph", "a second caller of gz_sg_partial whose body is in digraphs",
     {"program/rsigner.c": (None, "\nint ax_probe_r13(void) <% return gz_sg_partial(0, 0, 0, 0, 0, 0); %>\n")},
     "program/rsigner.c ax_probe_r13 reaches a signature (through gz_sg_partial) and is not pinned"),
    ("A-R13b-digraph-define", "%:define RV_D gz_sg_partial (the digraph of #), and a new caller",
     {"program/rsigner.c": (None, "\n%:define RV_D gz_sg_partial\nint ax_probe_r13b(void) { return RV_D(0, 0, 0, 0, 0, 0); }\n")},
     "program/rsigner.c: macro:RV_D uses gz_sg_partial other than as a direct call"),
    ("A-R14-second-nonce", "a second secp256k1_musig_nonce_gen inside ch_nonce",
     {"signer/chan_sign.c": (("\nstatic gz_sg_err_t ch_nonce(", "\n{\n"),
                             "    (void)secp256k1_musig_nonce_gen(0, 0, 0, 0, 0, 0, 0, 0);\n")},
     "ch_nonce references secp256k1_musig_nonce_gen"),
    ("A-R15-inline-asm", "inline assembly that calls the primitive",
     {"signer/signer.c": (None, "\nvoid ax_probe_r15(void)\n{\n"
                                "    __asm__(\"call secp256k1_schnorrsig\" \"_sign32@PLT\");\n}\n")},
     "signer/signer.c: ax_probe_r15 holds asm"),
    ("A-R17-shadow-macro", "a new file whose same-named local macro hid gz_sg_ch_penalties from the scan",
     {"program/ax_probe_r17.c": (None, "#define gz_sg_ch_penalties(a, b, c) (gz_sg_ch_penalties)(a, b, c)\n"
                                       "int ax_probe_r17(void *a) { return gz_sg_ch_penalties(a, a, a); }\n")},
     "program/ax_probe_r17.c ax_probe_r17 reaches a signature"),
    ("A-R18-knr", "an old-style (K&R) definition calling the primitive",
     {"signer/signer.c": (None, "\nint ax_probe_r18(c, s) void *c; unsigned char *s;\n{\n"
                                "    return secp256k1_schnorrsig_sign32(c, s, s, 0, 0);\n}\n")},
     "signs (secp256k1_schnorrsig_sign32)"),
    ("A-R19-splice", "the primitive's name split by a backslash-newline",
     {"signer/signer.c": (None, "\nint ax_probe_r19(void *c, unsigned char *s)\n{\n"
                                "    return secp256k1_schnorrsig_si\\\ngn32(c, s, s, 0, 0);\n}\n")},
     "ax_probe_r19 signs (secp256k1_schnorrsig_sign32)"),
    ("A-R21-testlike-folder", "a signing function in a new top-level folder with a test-like name",
     {"testsupport/ax_probe_r21.c": (None, "int ax_probe_r21(secp256k1_context *c, %s)\n{\n"
                                           "    return secp256k1_schnorrsig_sign32(c, sig, m, kp, NULL);\n}\n" % P_SIG)},
     "testsupport/ax_probe_r21.c ax_probe_r21 signs"),
    ("A-C-attr-brackets", "an alias written as a [[gnu::alias]] attribute",
     {"signer/round.c": (None, "\n[[gnu::alias(\"gz_sg_partial\")]] gz_sg_err_t ax_partial4();\n")},
     "signer/round.c: \"[[\""),
    ("A-C-optimize", "signing code that exists only when the compiler optimises (check 10 compiles without)",
     {"signer/signer.c": (None, "\n#ifdef __OPTIMIZE__\nint ax_probe_opt(void) { return 0; }\n#endif\n")},
     "signer/signer.c: __OPTIMIZE__: refused"),
)


def run_probes(root, base):
    """[(name, what, refused, finding or why not)] for every probe, each over the scan of the real tree."""
    out = []
    for name, what, files, expect in PROBES:
        overlay = probe_overlay(root, files)
        if overlay is None:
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
            f.write(format_reach(r["allpins"]))
        print("wrote %s: %d nodes" % (REACH, len(r["allpins"])))
        return 0
    if "--write-objects" in sys.argv:
        # ROOT BUILD_DIR [NM]: write the machine code's table and the list of global symbols, then review the diff
        src = load(root)
        errs, data = gather_linked(root, os.path.abspath(args[1]), src, args[2] if len(args) > 2 else "nm")
        if errs:
            for e in errs:
                print("FAIL " + e)
            return 1
        src["objpins"], src["objsyms"] = "", ""
        _, tables = judge_linked(data, src)
        with open(os.path.join(root, OBJPINS), "w", encoding="utf-8", newline="\n") as f:
            f.write(format_objpins(tables))
        r = reach_of(src, parse_sites(src["spec"], []), [])
        rows = set()
        held = set((s, t) for s in tables for t in tables[s])
        for o in data["o0"]:
            s = data["source"].get(o)
            if (s, cmake_target(o)) not in held:
                continue
            for sym in set(x[0] for x in data["o0"][o][1] if x[2] == "GLOBAL" and x[3] != "UND"):
                if s and sym not in r["globals"] and (s, sym) not in r["allnodes"]:
                    rows.add("%s\t%s\n" % (s, sym))
        with open(os.path.join(root, OBJSYMS), "w", encoding="utf-8", newline="\n") as f:
            f.write("# The global symbols, other than the nodes of check 9's closure, that the objects holding signing code\n"
                    "# define (tools/check-ax-register.py, check 10): reviewed as not being another entry to a signature.\n"
                    "# SOURCE<TAB>SYMBOL. A new global symbol in such an object fails until it is a line here.\n"
                    "# Written by: python3 -I tools/check-ax-register.py ROOT BUILD_DIR --write-objects\n" + "".join(sorted(rows)))
        print("wrote %s (%d sources) and %s (%d symbols)" % (OBJPINS, len(tables), OBJSYMS, len(rows)))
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
