#!/usr/bin/env python3
"""ax_register: the register of automatic pre-signed spends cannot drift.

    python3 -I tools/check-ax-register.py [ROOT] [--selftest]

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
  D. the code itself: the functions of core/, signer/, program/, ports/ and
     wallet/ (tests and the imported core/superscalar excluded) that two scans
     by name find calling a signing function ("How D reads the code" below: a
     scan by name, with stated limits, not every way to make a signature); each
     must be a row of 3b.1's table of signing sites, which names its family or
     why it has none (b H-1: the register must be true of the code, not only of
     the other sources).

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
--selftest runs the check, then the same sources with one fault at a time, each of
which must be refused. Exit 0 and "PASS", or 1 with every finding. Standard library only.
The self-test's probes of the code are written to a folder of their own and read through the same two walks
as the tree. Its meta-test: in every case, whatever main's line scan reports alone the check reports too;
each of the 16 cases of main's own self-test (MAIN_CASES) runs here and is refused here, as on main; and
every probe of the reviews of 4513c8bc that passed there and failed on main is a case that fails here.

How D reads the code (2026-12-26; the second-opinion audit of #382, M-1; the reviews of draft #422 and of
pull request #424's head 4513c8bc, H-1 and M-1). D is a scan by NAME, and it is read TWICE; the check fails when
EITHER reading reports a signing function that is not a row:
  - the floor: main's scan of lines (code_signers below, with SIGN_CALL, FUNC_DEF, SIGN_DIRS and SIGN_SKIP),
    kept exactly as on main at 67e5bf6c; the self-test holds its text to a hash (FLOOR_SHA256);
  - the token scan of check 9.
THE GUARANTEE: this check is never weaker than the line scan of main at 67e5bf6c; additionally, in every
function whose opening the token scan recognises, it pins the number of calls of each listed name and refuses
any other written use of a listed name, in .h and .inc files and in wallet/vectors too.
A ROW COVERS ITS OWN CALLS AND NO MORE (re-check d of head 0e34bfd6, H-1): the line scan files a call under the
last heading it recognised, so a call in a function whose heading it does not recognise is filed under the
function before it, and a row there would cover it. For every row in a file the line scan reads, a row under
which it files nothing included (re-check e of head e7b72ba2, H-1), the number of calls it files under the row
(line_counts: code_signers' walk and rule, counting) must equal the number of calls of SIGN_CALL's names the
token scan finds inside that function (check 9 holds that number to the pin file). One more call anywhere in
the lines after a row's heading fails, for main's rows as for new ones, unless it calls the row's own name (the
line scan does not count a name equal to the heading it files under: final re-check f, M-1); a row whose own
call leaves the line scan's sight fails, as on main. Inside a row's lines a name followed by "(" in a string or
after "//" therefore fails too (fails closed).
It is not complete and does not claim to be: what a scan of names cannot see, and what a complete check would
cost, is docs/notes/signing-site-scanner-design.md; the limits are listed in spec/safety-rule.md 3b.1 and the
self-test holds each as a case named "limit-..." that passes.
  9. the token scan. The walk opens the .c, .h and .inc files of core/, signer/, program/, ports/ and wallet/
     (no file of another name; no folder named tests or superscalar at any depth, and none whose name starts
     with "build" or a dot). A file that holds a trigraph is refused, whatever else it holds. A file that
     holds a signing name of SIGN_NAMES (a list chosen by hand, not every signing function of the libraries)
     is cut into C's tokens: backslash-newlines spliced, comments removed, strings and character constants
     kept as one token each (so a name inside a string is not seen), punctuators by the longest match,
     digraphs read as what they stand for. A "{" at file scope whose tokens before it end in ")" opens a
     function, and the tokens of its body are that function's; other tokens are a #define's or the file's
     scope. A signing name followed by "(" inside a function's body is a call, and that function is a signing
     function (D). Any other use of a signing name (assigned, passed, returned, cast, stored in a table, in
     parentheses, in a macro's replacement, in a directive) is a use of its address: refused unless it is
     registered as an "addr" line of tools/ax-signing-sites.txt. Two uses are neither: a name after "." or
     "->" (a member of that name), and at file scope a name followed by "(" outside braces and before any "="
     (read as its declaration). The pin file holds, for every signing function, the number of calls of each
     signing name, so a second call in a registered function is a changed pin. Written by --write-sites; a
     changed line is a new signature: review it as one.
     A brace block the token scan cannot name is refused (c_block_kind): a "{" at file scope must open a
     function it can name, a struct, union or enum, an initialiser or extern "C". An old-style definition, a
     macro or an attribute between the parameter list and the body, a definition passed whole to a macro: each
     fails, with or without a signing name inside, in every file the scan cuts into tokens. No file of the tree
     holds one. Two openings show the scan no brace and are not refused by this: braces that come from macros,
     and a body whose braces are split over the arms of a conditional. There it reads a call as a declaration
     and reports nothing; only the line scan can report such a call, and it reads .c files, the names of
     SIGN_CALL, outside folders named vectors, a line that does not begin with "/*", a name and its "(" on one
     line. Outside that (a header, wallet/vectors, a name only SIGN_NAMES holds) it is not seen: a stated limit.
     Number 8 is left to the journal-site check of pull request #388; 10 is not used.
 11. 3b.2's table of what stands before each automatic signature is true of the code:
     its rows are the automatic (site, family) pairs of 3b.1; in each function a row
     names, every check named occurs before the first occurrence of the target; the
     first entry is the row's own function, and its target is that function's first
     signing step (its first signing name, or a row of 3b.1 in the same file that comes
     before it); a row that says "admit" names an admit and its family's constant before
     the target; a row that says "none" names functions that hold no reference to its
     family's constant. An order of names, not a proof that the check's result is used.
"""
import hashlib
import inspect
import os
import re
import shutil
import sys
import tempfile

HEADER = "core/gazpacho/include/gazpacho/autospend.h"
SPEC = "spec/safety-rule.md"
MAP = "docs/design-2026-12/PRESIGN-MAP.md"
CODE_DIRS = ("core", "signer", "program", "ports")
SIGN_DIRS = ("core", "signer", "program", "ports", "wallet")
SIGN_SKIP = ("tests", "vectors", "superscalar")
# A signature is made by one of these calls (secp256k1-zkp's signing functions, the wallet's and the signer's
# signing wrappers, the signing engine's message signer) or by the imported library's signing functions.
SIGN_CALL = re.compile(r"\b(secp256k1_schnorrsig_sign32|secp256k1_schnorrsig_sign_custom|secp256k1_musig_partial_sign"
                       r"|secp256k1_ecdsa_sign|gzt_sign_keypath|sg_sign32|sign32|sign_digest|musig_sign_all_local"
                       r"|musig_sign_taproot|musig_create_partial_sig|factory_sign_\w+)\s*\(")
FUNC_DEF = re.compile(r"^(?!(?:if|for|while|return|else|switch|do)\b)[A-Za-z_][\w \*]*?\b(\w+)\s*\([^;]*$")
RULE = "An automatic pre-signed spend not in this table is refused."
STATES = {"IN_CODE": "signed today", "PLANNED": "planned, not signed"}

ROW_X = re.compile(r'X\((\d+),\s*([A-Z0-9_]+),\s*GZ_AX_ST_(IN_CODE|PLANNED),\s*"([0-9 ]+)"\)')
LABEL_USE = re.compile(r"GZ_AX_LABEL\(\s*([A-Za-z0-9_]+)\s*\)")

# Check 9. The signing names: SIGN_CALL's (above), and with them the nonce generation that commits a key to a
# MuSig2 signature, every signing function of secp256k1-zkp, of OpenSSL's libcrypto and of libsodium (used or
# not: a first use is a signing function at once), and the two functions of the imported library that sign
# inside (bolt11_encode, factory_build_timeout_spend_tx). A name is all this scan knows.
PINS = "tools/ax-signing-sites.txt"
SCAN_SKIP = ("tests", "superscalar")
SIGN_NAMES = frozenset("""
    secp256k1_schnorrsig_sign32 secp256k1_schnorrsig_sign_custom secp256k1_schnorrsig_sign secp256k1_ecdsa_sign
    secp256k1_ecdsa_sign_recoverable secp256k1_musig_partial_sign secp256k1_musig_adapt
    secp256k1_ecdsa_adaptor_encrypt secp256k1_ecdsa_adaptor_decrypt secp256k1_ecdsa_s2c_sign
    secp256k1_anti_exfil_sign secp256k1_schnorr_adaptor_presign secp256k1_schnorr_adaptor_adapt
    secp256k1_musig_nonce_gen secp256k1_musig_nonce_gen_counter
    ECDSA_do_sign ECDSA_do_sign_ex ECDSA_sign ECDSA_sign_ex ED25519_sign EVP_DigestSign EVP_DigestSignFinal
    EVP_DigestSignInit EVP_DigestSignInit_ex EVP_DigestSignUpdate EVP_PKEY_sign EVP_PKEY_sign_init
    EVP_PKEY_sign_init_ex EVP_SignFinal EVP_SignFinal_ex RSA_sign DSA_sign DSA_do_sign
    crypto_sign crypto_sign_detached crypto_sign_ed25519 crypto_sign_ed25519_detached crypto_sign_final_create
    gzt_sign_keypath sg_sign32 sign32 sign_digest
    musig_sign_all_local musig_sign_taproot musig_create_partial_sig bolt11_encode factory_build_timeout_spend_tx
    """.split())
SIGN_NAME_MORE = re.compile(r"factory_sign_\w+\Z")
SIGN_HINT = re.compile("|".join(sorted(SIGN_NAMES)) + r"|factory_sign_")
C_SPLICE = re.compile(r"\\[ \t]*\r?\n")
C_SKIP = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
# C's punctuators, the longest first (maximal munch), digraphs among them
C_TOKEN = re.compile(r'(?P<id>[A-Za-z_]\w*)|(?P<str>"(?:\\.|[^"\\\n])*")|(?P<chr>\'(?:\\.|[^\'\\\n])*\')'
                     r'|(?P<num>\.?\d(?:[eEpP][+-]|[\w.])*)'
                     r'|(?P<op>%:%:|\.\.\.|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|\#\#|<:|:>|<%|%>|%:'
                     r'|[^\s\w])')
C_DIGRAPH = {"<%": "{", "%>": "}", "<:": "[", ":>": "]", "%:": "#", "%:%:": "##"}
C_TRIGRAPH = re.compile(r"\?\?[=/'()!<>-]")
# The floor (reviews of head 4513c8bc, H-1): main's scan of lines, code_signers with SIGN_CALL, FUNC_DEF, SIGN_DIRS
# and SIGN_SKIP, stands in this file exactly as on main at FLOOR_OF (the tool's last change there), and the
# self-test holds its text to this hash. MAIN_CASES are the 16 cases of main's own self-test at that commit.
FLOOR_OF = "67e5bf6c"
FLOOR_SHA256 = "d081640a95a7ef69adc58151f3664555a22cd11ed66f6b269bfc4963e9181088"
# the token scan's list of names, held the same way: a name taken out is a changed hash (re-check d, L-2)
NAMES_SHA256 = "507d7dfe0754684e4bf1672fa3e192ca7041a90dba081a9605ff2db55407fb06"
MAIN_CASES = ("header-state", "header-row-dropped", "header-map-row", "spec-state", "spec-label", "spec-rule",
              "map-row-added", "map-row-missing", "map-holder-host", "site-row-dropped", "site-family-planned",
              "site-unregistered", "main-new-signing-function", "main-site-label-missing", "main-label-planned",
              "main-file-label-missing")
ORDER_ENTRY = re.compile(r"`([a-z][a-z0-9_/.-]*\.c)` `(\w+)`: ((?:`\w+`(?:, )?)+)(?: → `(\w+)`)?\Z")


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


def code_signers(root):
    """(file, function) of every function in SIGN_DIRS that makes a signature (D)."""
    found = set()
    for d in SIGN_DIRS:
        for dp, dn, fn in os.walk(os.path.join(root, d)):
            dn[:] = [x for x in dn if x not in SIGN_SKIP and not x.startswith(("build", "."))]
            for f in fn:
                if not f.endswith(".c"):
                    continue
                p = os.path.join(dp, f)
                cur = None
                with open(p, encoding="utf-8", errors="replace") as fh:
                    for line in fh:
                        m = FUNC_DEF.match(line)
                        if m:
                            cur = m.group(1)
                        for c in SIGN_CALL.finditer(line):
                            if c.group(1) != cur and not line.lstrip().startswith("/*"):
                                found.add((os.path.relpath(p, root).replace(os.sep, "/"), cur))
    return found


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
        sites.append((m.group(1), m.group(2), fams, auto))
    if not sites:
        errs.append("%s 3b.1: no signing sites" % SPEC)
    return sites


def floor_unlisted(src, listed):
    """The floor's own verdict: what main's line scan (code_signers) finds signing that is not a row of 3b.1,
    as main's check 7 reports it. Not empty: the check fails, whatever the token scan says."""
    return sorted(src["line"] - listed, key=lambda x: (x[0], x[1] or ""))


def line_counts(root):
    """{(file, function): n}: how many signing calls the line scan files under each function. The same walk, the
    same two patterns and the same rule for a line as code_signers, which stays as main wrote it (the floor is
    not edited); this one counts where that one notes. Its keys are code_signers' result, and the check fails
    if they ever differ (line_walks_differ)."""
    count = {}
    for d in SIGN_DIRS:
        for dp, dn, fn in os.walk(os.path.join(root, d)):
            dn[:] = [x for x in dn if x not in SIGN_SKIP and not x.startswith(("build", "."))]
            for f in fn:
                if not f.endswith(".c"):
                    continue
                p = os.path.join(dp, f)
                cur = None
                with open(p, encoding="utf-8", errors="replace") as fh:
                    for line in fh:
                        m = FUNC_DEF.match(line)
                        if m:
                            cur = m.group(1)
                        for c in SIGN_CALL.finditer(line):
                            if c.group(1) != cur and not line.lstrip().startswith("/*"):
                                key = (os.path.relpath(p, root).replace(os.sep, "/"), cur)
                                count[key] = count.get(key, 0) + 1
    return count


def line_walks_differ(found, count):
    """The finding when line_counts and code_signers, run on the same folder, do not name the same functions."""
    if set(count) != set(found):
        return ["the count of the line scan (line_counts) and the line scan (code_signers) differ on %s: they are "
                "one walk and one rule, written twice" % ", ".join("%s %s" % x for x in sorted(
                    set(count) ^ set(found), key=lambda x: (x[0], x[1] or "")))]
    return []


def floor_overfull(src, listed):
    """A row does not cover more than its own calls (re-check d of head 0e34bfd6, H-1). The line scan files a call
    under the last heading it recognised, so a call in a function whose heading it does not recognise is counted
    under the function before it. For every row in a file the line scan reads (a .c file outside the folders it
    skips), the number of calls it files under the row must be the number of calls of the floor's names that the
    token scan finds inside that function, zero included; a row in a file the line scan does not read
    (wallet/vectors) is compared only if the line scan files a call under it:
    [(file, function, filed by the line scan, found inside by the token scan)] where they differ."""
    out = []
    for f, fn in sorted(listed):
        n = src["linen"].get((f, fn), 0)
        node = src["scan"].get(f, ({}, []))[0].get(fn, {"call": {}})
        inside = sum(c for name, c in node["call"].items() if SIGN_CALL.match(name + "("))
        # every row in a file the line scan reads, a row under which it files nothing included (re-check e of
        # head e7b72ba2, H-1): a row whose own call has left the line scan's sight is refused, as main refuses it
        reads = f.endswith(".c") and not any(x in SIGN_SKIP or x.startswith(("build", ".")) for x in f.split("/")[:-1])
        if n != inside and (n or reads):
            out.append((f, fn, n, inside))
    return out


def floor_source():
    """The text of the line scan: its folders, its two patterns and code_signers, as they stand in this file."""
    return "\n".join([repr(SIGN_DIRS), repr(SIGN_SKIP), SIGN_CALL.pattern, FUNC_DEF.pattern,
                      inspect.getsource(code_signers)])


def check_sites(src, hdr, errs):
    sites = parse_sites(src["spec"], errs)
    listed = set((s[0], s[1]) for s in sites)
    if len(listed) != len(sites):
        errs.append("%s 3b.1: a site listed twice" % SPEC)
    # D is read twice, and the check fails when EITHER reading reports a signing function that is not a row:
    # the line scan of main (code_signers, the floor: src["line"]) and the token scan of check 9 (src["signers"])
    for f, fn in floor_unlisted(src, listed):
        errs.append("%s %s signs and is not a row of 3b.1's signing sites" % (f, fn))
    errs.extend(src["linediff"])
    for f, fn, n, inside in floor_overfull(src, listed):
        errs.append("%s %s: the line scan files %d signing calls under this row and the token scan finds %d inside "
                    "the function: a call that is not the row's own stands in the lines after its heading (in a "
                    "function neither scan can name, or on lines one scan does not read)%s" % (f, fn, n, inside,
                    "" if n >= inside else "; or the row's own call is out of the line scan's sight (its line begins "
                    "with a comment, or its name and \"(\" stand on two lines)"))
    for f, fn in sorted(src["signers"] - listed - src["line"]):
        errs.append("%s %s signs and is not a row of 3b.1's signing sites" % (f, fn))
    for f, fn in sorted(listed - src["signers"] - src["line"]):
        errs.append("3b.1 lists %s %s, which makes no signature in the code" % (f, fn))
    by_label = dict((h[0], h) for h in hdr)
    for f, fn, fams, auto in sites:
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
    check_scan(src, errs)                    # 9
    check_guards(src, hdr, sites, errs)      # 11


def is_sign(name):
    return name in SIGN_NAMES or bool(SIGN_NAME_MORE.match(name))


def c_lines(text):
    """The file as logical lines of tokens (kind, text): backslash-newlines spliced, comments out, a string or a
    character constant one token, punctuators by the longest match, digraphs as what they stand for."""
    text = C_SPLICE.sub("", text)
    text = C_SKIP.sub(lambda m: " " if m.group()[0] == "/" else m.group(), text)
    out = []
    for ln in text.split("\n"):
        toks = [(m.lastgroup, C_DIGRAPH.get(m.group(), m.group()) if m.lastgroup == "op" else m.group())
                for m in C_TOKEN.finditer(ln)]
        if toks:
            out.append(toks)
    return out


def c_func_name(stmt):
    """The name of the function whose body opens after the file-scope tokens `stmt`, or None (a type, an
    initialiser, anything else): the identifier before the first "(" outside brackets, when the tokens end ")"."""
    if not stmt or stmt[-1][1] != ")":
        return None
    d = 0
    for i, (k, v) in enumerate(stmt):
        if v == "=" and d == 0:
            return None
        if v == "(" and d == 0 and i and stmt[i - 1][0] == "id":
            return stmt[i - 1][1]
        if v in ("(", "["):
            d += 1
        elif v in (")", "]"):
            d -= 1
    return None


def c_block_kind(stmt):
    """What a "{" at file scope opens when it is not a function's body (c_func_name) and not `extern "C"`, from
    the file-scope tokens `stmt` before it: "type" (the tokens end in struct, union or enum, or in one of them
    and a tag), "init" (an "=" stands outside every bracket and brace: an initialiser), or None: a block the
    scan cannot name, which is refused."""
    if stmt and (stmt[-1][1] in ("struct", "union", "enum") or
                 (len(stmt) > 1 and stmt[-1][0] == "id" and stmt[-2][1] in ("struct", "union", "enum"))):
        return "type"
    d = 0
    for k, v in stmt:
        if v == "=" and d == 0:
            return "init"
        if v in ("(", "[", "{"):
            d += 1
        elif v in (")", "]", "}"):
            d -= 1
    return None


def scan_file(path, text):
    """(nodes, errors). nodes: {where: {"seq": [identifiers in order, members after . and -> left out],
    "call": {signing name: count}, "addr": {signing name: count}}}; where is a function's name, "#define NAME",
    or "-" for the file's scope (declarations, initialisers, other directives)."""
    nodes, errs = {}, []

    def node(name):
        return nodes.setdefault(name, {"seq": [], "call": {}, "addr": {}})

    def add(n, kind, v):
        n[kind][v] = n[kind].get(v, 0) + 1

    def body_of(name, toks):
        n = node(name)
        for i, (k, v) in enumerate(toks):
            if k != "id" or (i and toks[i - 1][1] in (".", "->")):
                continue
            n["seq"].append(v)
            if is_sign(v):
                add(n, "call" if i + 1 < len(toks) and toks[i + 1][1] == "(" else "addr", v)

    def scope_of(stmt, braces):
        # a file-scope statement: a signing name directly followed by "(" outside braces and before any "="
        # is being declared; any other mention uses its address
        n = node("-")
        seen_eq = False
        for i, (k, v) in enumerate(stmt):
            if v == "=":
                seen_eq = True
            if k != "id" or not is_sign(v) or (i and stmt[i - 1][1] in (".", "->")):
                continue
            if not (i + 1 < len(stmt) and stmt[i + 1][1] == "(" and not seen_eq and not braces):
                add(n, "addr", v)

    if C_TRIGRAPH.search(text):
        errs.append("%s: a trigraph (??x): the scan does not read them; write the character" % path)
    depth = 0          # braces open
    plain = 0          # of those, `extern "C" {` (C++ guards of headers): not a scope of C
    cur, body, stmt = None, [], []
    conds = []         # per open #if: [depth at the #if, depth after its first arm or None]
    for toks in c_lines(text):
        if toks[0][1] == "#":
            w = toks[1][1] if len(toks) > 1 else ""
            # a conditional's arms are all read; the braces counted are the first arm's (the arms of
            # `#ifdef X  if (a) {  #else  if (b) {  #endif` open one brace, not two)
            if w in ("if", "ifdef", "ifndef"):
                conds.append([depth, None])
            elif w in ("else", "elif") and conds:
                if conds[-1][1] is None:
                    conds[-1][1] = depth
                elif conds[-1][1] != depth:
                    errs.append("%s: the arms of a conditional do not open the same number of braces: the scan "
                                "cannot tell which function its lines belong to" % path)
                depth = conds[-1][0]
            elif w == "endif" and conds:
                c = conds.pop()
                if c[1] is not None:
                    if c[1] != depth:
                        errs.append("%s: the arms of a conditional do not open the same number of braces: the "
                                    "scan cannot tell which function its lines belong to" % path)
                    depth = c[1]
            n = node("#define " + toks[2][1]) if w == "define" and len(toks) > 2 else node("-")
            for k, v in toks[3 if w == "define" else 1:]:
                if k == "id" and is_sign(v):
                    add(n, "addr", v)       # in a macro or a directive a name is never a registered call
            continue
        for k, v in toks:
            if cur is not None:
                if v == "{":
                    depth += 1
                elif v == "}":
                    depth -= 1
                    if depth <= plain:
                        body_of(cur, body)
                        cur, body, stmt = None, [], []
                        continue
                body.append((k, v))
                continue
            if v == "{":
                if depth == plain:
                    name = c_func_name(stmt)
                    if name:
                        cur, body = name, []
                        depth += 1
                        continue
                    if [t[1] for t in stmt] == ["extern", '"C"']:
                        plain += 1
                        depth += 1
                        stmt = []
                        continue
                    if c_block_kind(stmt) is None:
                        errs.append("%s: a brace block at file scope after \"%s\" is not a function the scan can "
                                    "name, a struct, union or enum, an initialiser or extern \"C\": refused, "
                                    "because a signing call inside it would not be read as one"
                                    % (path, " ".join(x[1] for x in stmt[-6:])))
                depth += 1
            elif v == "}":
                depth -= 1
                if depth < plain:
                    plain = depth
                    stmt = []
                    continue
            stmt.append((k, v))
            if v == ";" and depth == plain:
                scope_of(stmt, False)
                stmt = []
    if stmt:
        scope_of(stmt, depth != plain)
    if cur is not None or depth != 0 or conds:
        errs.append("%s: its braces or conditionals do not close: the scan cannot tell which function its lines "
                    "belong to" % path)
    return nodes, errs


def scan_tree(root, need=()):
    """{file: (nodes, errors)} for every .c, .h and .inc file of SIGN_DIRS that holds a signing name or a trigraph
    (a trigraph can spell part of a name: such a file is refused whatever else it holds), and for the files in
    `need`. Folders named tests or superscalar, or whose name starts with "build" or a dot, are not entered."""
    out = {}
    for d in SIGN_DIRS:
        for dp, dn, fn in os.walk(os.path.join(root, d)):
            dn[:] = sorted(x for x in dn if x not in SCAN_SKIP and not x.startswith(("build", ".")))
            for f in sorted(fn):
                if not f.endswith((".c", ".h", ".inc")):
                    continue
                p = os.path.join(dp, f)
                rel = os.path.relpath(p, root).replace(os.sep, "/")
                with open(p, encoding="utf-8", errors="replace") as fh:
                    text = fh.read()
                if rel in need or SIGN_HINT.search(C_SPLICE.sub("", text)) or C_TRIGRAPH.search(text):
                    out[rel] = scan_file(rel, text)
    return out


def scan_lines(scan):
    """The scan as the pin file's lines: (file, where, "call" or "addr", name) -> count."""
    out = {}
    for f in scan:
        for where, n in scan[f][0].items():
            for kind in ("call", "addr"):
                for name, count in n[kind].items():
                    out[(f, where, kind, name)] = count
    return out


def scan_signers(scan):
    """D: (file, function) of every function that calls a signing name."""
    return set((f, w) for (f, w, kind, _) in scan_lines(scan) if kind == "call")


def parse_pins(text, errs):
    out = {}
    for ln in text.splitlines():
        if not ln.strip() or ln.startswith("#"):
            continue
        c = ln.split("\t")
        if len(c) != 5 or c[2] not in ("call", "addr") or not c[4].isdigit() or int(c[4]) < 1 or tuple(c[:4]) in out:
            errs.append("%s: \"%s\" is not FILE<TAB>WHERE<TAB>call|addr<TAB>NAME<TAB>COUNT, once" % (PINS, ln))
            continue
        out[tuple(c[:4])] = int(c[4])
    return out


def format_pins(scan):
    head = ("# Every call of a signing name in the product folders, per function, with its count, and every other use\n"
            "# of a signing name (\"addr\": its address taken, stored, passed, or named in a macro), which is refused\n"
            "# unless it is a line here (spec/safety-rule.md 3b.1; tools/check-ax-register.py, check 9).\n"
            "# FILE<TAB>WHERE<TAB>call|addr<TAB>NAME<TAB>COUNT; WHERE is a function, \"#define NAME\" or \"-\" (file scope).\n"
            "# Written by: python3 -I tools/check-ax-register.py --write-sites\n"
            "# A changed line here is a new signature or a new way to reach one: review it as one.\n")
    return head + "".join("%s\t%s\t%s\t%s\t%d\n" % (k + (v,)) for k, v in sorted(scan_lines(scan).items()))


def check_scan(src, errs):
    """9: the scan reads every file it opened; its calls and address uses are exactly the pins."""
    for f in sorted(src["scan"]):
        errs.extend(src["scan"][f][1])
    pins = parse_pins(src["pins"], errs)
    have = scan_lines(src["scan"])
    for key in sorted(set(pins) | set(have)):
        f, where, kind, name = key
        at = "%s %s" % (f, "at file scope" if where == "-" else where)
        a, b = have.get(key, 0), pins.get(key, 0)
        if a == b:
            continue
        if kind == "call":
            errs.append("%s calls %s %d times, and %s pins %d" % (at, name, a, PINS, b))
        elif not b:
            errs.append("%s uses %s other than as a direct call (its address taken, stored, passed or named in a "
                        "macro), %d times: refused unless registered as an addr line of %s" % (at, name, a, PINS))
        else:
            errs.append("%s uses the address of %s %d times, and %s pins %d" % (at, name, a, PINS, b))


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


def guard_files(spec_text):
    """The files 3b.2's order entries name: the scan reads them whether or not they hold a signing name."""
    return set(f for r in parse_guards(spec_text, []) for f, _, _, _ in r[4])


def check_guards(src, hdr, sites, errs):
    """11: 3b.2 is true of the code (see the top of this file)."""
    rows = parse_guards(src["spec"], errs)
    want = set((s[0], s[1], lab) for s in sites if s[3] for lab in s[2])
    have = [(r[1], r[2], r[0]) for r in rows]
    for f, fn, lab in sorted(want - set(have)):
        errs.append("3b.2 has no row for AX-%d at %s %s, an automatic signing site of 3b.1" % (lab, f, fn))
    for f, fn, lab in sorted(set(have) - want):
        errs.append("3b.2 has a row for AX-%d at %s %s, which 3b.1 does not list as automatic with that family"
                    % (lab, f, fn))
    if len(set(have)) != len(have):
        errs.append("%s 3b.2: a family at a site listed twice" % SPEC)
    names = dict((h[0], h[1]) for h in hdr)
    listed = set((s[0], s[1]) for s in sites)

    def seq_of(f, fn):
        n = src["scan"].get(f, ({}, []))[0].get(fn)
        return n["seq"] if n else None

    for lab, f, fn, admit, chains in rows:
        what = "3b.2 AX-%d at %s %s" % (lab, f, fn)
        const = "GZ_AX_%s" % names.get(lab, "?")
        if not chains or (chains[0][0], chains[0][1]) != (f, fn) or not chains[0][3]:
            errs.append("%s: the first entry of its order is not its own function with a target" % what)
            continue
        admitted = False
        for cf, cfn, checks, target in chains:
            seq = seq_of(cf, cfn)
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
        seq = seq_of(f, fn) or []
        first = next((i for i, v in enumerate(seq) if is_sign(v)), None)
        target = chains[0][3]
        if first is None:
            errs.append("%s: the function calls no signing name" % what)
        elif target in seq and seq.index(target) > first:
            errs.append("%s: its first signing step is %s, and the row's order ends later, at %s"
                        % (what, seq[first], target))
        elif target in seq and seq.index(target) < first and (f, target) not in listed:
            errs.append("%s: the row's order ends at %s, which is neither the function's first signing name (%s) "
                        "nor a row of 3b.1 in %s" % (what, target, seq[first], f))


def load_scan(src, root, rd):
    """Check 9's reading of the code, beside the scan of lines (code_signers, src["line"]) for D."""
    src["line"] = src["signers"]         # the floor: main's scan of lines, as load made it (code_signers(root))
    src["linen"] = line_counts(root)     # the same lines, counted per function
    src["linediff"] = line_walks_differ(src["line"], src["linen"])
    src["scan"] = scan_tree(root, guard_files(src["spec"]))
    src["signers"] = scan_signers(src["scan"])
    src["pins"] = rd(PINS) if os.path.isfile(os.path.join(root, PINS)) else ""
    for f, _ in src["signers"]:
        src["sitefiles"][f] = rd(f)


def with_files(base, files):
    """The sources with some files' text replaced or added ({path: text}), read again as a tree is read: the
    files are written to a folder of their own and both scans walk it (code_signers and scan_tree, the same
    calls as load's), so the walk's rules (folders, file names, which files are opened) apply to a probe too."""
    tmp = tempfile.mkdtemp(prefix="ax-register-")
    try:
        for f, text in files.items():
            p = os.path.join(tmp, *f.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "w", encoding="utf-8") as fh:
                fh.write(text)
        s = dict(base)
        s["scan"] = dict((k, v) for k, v in base["scan"].items() if k not in files)
        s["scan"].update(scan_tree(tmp, guard_files(base["spec"])))
        found = code_signers(tmp)
        s["line"] = set(x for x in base["line"] if x[0] not in files) | found
        s["linen"] = dict((k, v) for k, v in base["linen"].items() if k[0] not in files)
        s["linen"].update(line_counts(tmp))
        s["linediff"] = base["linediff"] + line_walks_differ(found, line_counts(tmp))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    s["signers"] = scan_signers(s["scan"])
    s["sitefiles"] = dict(base["sitefiles"])
    s["sitefiles"].update(files)
    return s


def with_file(base, f, text):
    """The sources with one file's text replaced (or added), scanned again."""
    return with_files(base, {f: text})


def scan_faults(base, root, faults, fault, run):
    """The negative tests of checks 9 and 11: each change must be refused, and for its own reason."""
    T = "signer/tower.c"
    CALL = "    ok = secp256k1_schnorrsig_sign32(k->ctx, sig, digest, &k->kp, aux);"
    HEAD = "\nint ax_probe(void *c, unsigned char *s, void *kp)\n"
    text = base["sitefiles"].get(T, "")
    if CALL not in text:
        faults.append("selftest: the probes' line is not in %s" % T)
        return

    def probe(name, new_text, want, f=T, pins=None, more=None, floor=None):
        files = {f: new_text}
        files.update(more or {})
        s = with_files(base, files)
        if pins is not None:
            s["pins"] = pins
        errs = run(name, s, floor)
        if want is None:
            if errs:
                faults.append("selftest: %s %s was refused: %s"
                              % ("the stated limit" if name.startswith("limit-") else "control", name, errs[0])
                              + ("; the scan is stricter than 3b.1's list of what it does not show: correct the "
                                 "list and this case" if name.startswith("limit-") else ""))
        else:
            for w in (want,) if isinstance(want, str) else want:
                if not [e for e in errs if w in e]:
                    faults.append("selftest: probe %s was not refused for its reason (\"%s\"): %s"
                                  % (name, w, errs[0] if errs else "it passed"))

    def after(more):
        return text.replace(CALL, CALL + "\n" + more, 1)

    def func(body):
        return text + HEAD + body

    NOT_A_ROW = "signer/tower.c ax_probe signs and is not a row"
    TWICE = "signer/tower.c gz_sg_tw_sign calls secp256k1_schnorrsig_sign32 2 times"
    OTHER = "uses secp256k1_schnorrsig_sign32 other than as a direct call"
    # tokens: what a scan of lines or of words reads wrongly
    probe("second-call", after(CALL), TWICE)
    probe("munch-arrow", after("    ok = ax_n-->secp256k1_schnorrsig_sign32(k->ctx, sig, digest, &k->kp, aux);"), TWICE)
    probe("comment-before-call", func("{\n    /* quiet */ return secp256k1_schnorrsig_sign32(c, s, s, kp, 0);\n}\n"), NOT_A_ROW)
    probe("comment-inside-call", func("{\n    return secp256k1_schnorrsig_sign32 /* ( */\n        (c, s, s, kp, 0);\n}\n"), NOT_A_ROW)
    probe("spliced-name", func("{\n    return secp256k1_schnorrsig_si\\\ngn32(c, s, s, kp, 0);\n}\n"), NOT_A_ROW)
    probe("spliced-name-space", func("{\n    return secp256k1_schnorrsig_si\\ \ngn32(c, s, s, kp, 0);\n}\n"), NOT_A_ROW)
    probe("digraph-body", func("<%\n    return secp256k1_schnorrsig_sign32(c, s, s, kp, 0);\n%>\n"), NOT_A_ROW)
    probe("one-line-function", text + "\nint ax_probe(void *c, unsigned char *s, void *kp) { return "
          "secp256k1_schnorrsig_sign32(c, s, s, kp, 0); }\n", NOT_A_ROW)
    probe("after-string-with-brace", func("{\n    const char *b = \"}\"; char q = '}';\n    (void)b; (void)q;\n"
                                          "    return secp256k1_schnorrsig_sign32(c, s, s, kp, 0);\n}\n"), NOT_A_ROW)
    probe("nonce", func("{\n    return secp256k1_musig_nonce_gen(c, s, s, 0, kp, 0, 0, 0, 0);\n}\n"), NOT_A_ROW)
    probe("library-name-unused-today", func("{\n    return ECDSA_do_sign(s, 32, kp) != 0;\n}\n"), NOT_A_ROW)
    probe("header-inline", "static inline int ax_probe(void *c, unsigned char *s, void *kp)\n{\n    return "
          "secp256k1_schnorrsig_sign32(c, s, s, kp, 0);\n}\n", "signer/ax_probe.h ax_probe signs and is not a row",
          f="signer/ax_probe.h")
    probe("trigraph", text + "\nstatic const char ax_t[] = \"??=\";\n", "a trigraph")
    probe("arms-unbalanced", func("{\n#ifdef AX\n    if (c) {\n#else\n    if (s) {{\n#endif\n    }\n    return 0;\n}\n"),
          "the arms of a conditional")
    probe("arms-unbalanced-elif", func("{\n#if AX\n    if (c) {\n#elif AY\n    if (s) {{\n#else\n    if (s) {\n#endif\n"
                                       "    }\n    return 0;\n}\n"), "the arms of a conditional")
    probe("brace-unclosed", func("{\n    return 0;\n"), "do not close")
    # controls: a name in a string, in a comment or after . or -> is no call; the tree as it is passes
    probe("control-string-comment", after("    (void)\"secp256k1_schnorrsig_sign32\"; (void)\"sign32\"; // sign32\n"
                                          "    /* secp256k1_schnorrsig_sign32( */\n    (void)k->sign32; (void)'\"';"), None)
    # ... but inside a row's lines a name followed by "(" in a string or after "//" is a call to the line scan,
    # and the row's count no longer agrees (re-check d, H-1's rule; fails closed; D-axsplit-14)
    probe("row-name-in-string-or-comment", after("    (void)\"secp256k1_schnorrsig_sign32(\"; // sign32(\n    // sign32("),
          "signer/tower.c gz_sg_tw_sign: the line scan files 4 signing calls under this row and the token scan finds 1")
    # any use of a signing name other than a direct call
    probe("addr-assigned", func("{\n    int (*f)(void) = (int (*)(void))secp256k1_schnorrsig_sign32;\n    return f();\n}\n"), OTHER)
    probe("addr-parenthesised", func("{\n    return (secp256k1_schnorrsig_sign32)(c, s, s, kp, 0);\n}\n"), OTHER)
    probe("addr-passed", func("{\n    return ax_call(secp256k1_schnorrsig_sign32, c, s, kp);\n}\n"), OTHER)
    probe("addr-returned", text + "\nvoid *ax_probe(void)\n{\n    return secp256k1_schnorrsig_sign32;\n}\n", OTHER)
    probe("addr-wrapper", func("{\n    return ax_call(sign32, c, s, kp);\n}\n"), "uses sign32 other than as a direct call",
          f="signer/signer.c")
    TABLE = text + "\nstatic void *const ax_tab[] = { (void *)secp256k1_schnorrsig_sign32 };\n"
    probe("addr-table", TABLE, "signer/tower.c at file scope " + OTHER)
    probe("addr-designated", text + "\nstatic const struct ax_ops ax_o = { .sign = secp256k1_schnorrsig_sign32 };\n",
          "signer/tower.c at file scope " + OTHER)
    probe("macro-alias", text + "\n#define AX_S secp256k1_schnorrsig_sign32\n", "signer/tower.c #define AX_S " + OTHER)
    probe("macro-alias-digraph", text + "\n%:define AX_S secp256k1_schnorrsig_sign32\n", "signer/tower.c #define AX_S " + OTHER)
    probe("macro-call", text + "\n#define AX_S(c, s, k) secp256k1_schnorrsig_sign32(c, s, s, k, 0)\n",
          "signer/tower.c #define AX_S " + OTHER)
    # registered: the same table passes with its addr line, and fails with another count
    LINE = "signer/tower.c\t-\taddr\tsecp256k1_schnorrsig_sign32\t%d\n"
    probe("control-addr-registered", TABLE, None, pins=base["pins"] + LINE % 1)
    probe("addr-registered-count", TABLE, "uses the address of secp256k1_schnorrsig_sign32 1 times", pins=base["pins"] + LINE % 2)
    # The reviews of head 4513c8bc. H-1 (both reviewers): a direct call in a function whose opening the token
    # scan does not recognise. The token scan alone passes each; main's line scan refuses each, and so does the
    # check (floor=True: the case fails unless the line scan itself reports ax_px or ax_probe).
    N = "core/node/chanpart.c"
    R = "core/node/route.c"
    NEW = "core/node/ax_new.c"
    INC = "#include <secp256k1_schnorrsig.h>\n"
    PX = "\nint ax_px(void *c, unsigned char *s, void *kp)"
    RET = "    return secp256k1_schnorrsig_sign32(c, s, s, kp, 0);\n"
    OLD_PX = "\nint ax_px(c, s, kp)\n    void *c; unsigned char *s; void *kp;\n{ return secp256k1_schnorrsig_sign32(c, s, s, kp, 0); }\n"
    P4 = "\n#define AX_NOTE\nint ax_probe(void *c, unsigned char *s, void *kp) AX_NOTE\n{\n" + RET + "}\n"
    P5 = ("\nint ax_probe(c, s, kp)\n    void *c; unsigned char *s; void *kp;\n"
          "{ return secp256k1_schnorrsig_sign32(c, s, s, kp, 0); }\n")
    node_text = base["sitefiles"].get(N)
    if node_text is None:
        with open(os.path.join(root, N), encoding="utf-8") as fh:
            node_text = fh.read()
    with open(os.path.join(root, R), encoding="utf-8") as fh:
        route_text = fh.read()
    PX_ROW = "core/node/chanpart.c ax_px signs and is not a row"
    probe("a-H1-K1-old-style-definition", node_text + OLD_PX, PX_ROW, f=N, floor=True)
    probe("a-H1-K2-macro-after-declarator", node_text + "\n#define AX_NOTE" + PX + " AX_NOTE\n{\n" + RET + "}\n",
          PX_ROW, f=N, floor=True)
    probe("a-H1-K3-braces-from-macros", node_text + "\n#define AX_BEGIN {\n#define AX_END }" + PX + "\nAX_BEGIN\n"
          + RET + "AX_END\n", PX_ROW, f=N, floor=True)
    probe("a-H1-K4-attribute-after-declarator", node_text + PX + " [[]]\n{\n" + RET + "}\n", PX_ROW, f=N, floor=True)
    probe("a-H1-K9-old-style-definition-signer", text + OLD_PX, "signer/tower.c ax_px signs and is not a row",
          floor=True)
    probe("a-H1-K10-body-over-conditional-arms", node_text + PX + "\n{\n#if 0\n}\n#else\n" + RET + "}\n#endif\n",
          PX_ROW, f=N, floor=True)
    probe("a-H1-K20-dead-brace-in-body", node_text + PX + "\n{\n#if 0\n}\n#endif\n" + RET + "#if 0\n{\n#endif\n}\n",
          PX_ROW, f=N, floor=True)
    probe("b-H1-P4-new-file", INC + P4, "core/node/ax_new.c ax_probe signs and is not a row", f=NEW, floor=True)
    probe("b-H1-P4-signer", text + P4, NOT_A_ROW, floor=True)
    probe("b-H1-P5-new-file", INC + P5, "core/node/ax_new.c ax_probe signs and is not a row", f=NEW, floor=True)
    probe("b-H1-P5-signer", text + P5, NOT_A_ROW, floor=True)
    probe("b-H1-P5-node", route_text + P5, "core/node/route.c ax_probe signs and is not a row", f=R, floor=True)
    # b H-1: the function after such a body was filed under a wrong name; the line scan names it rightly
    probe("b-H1-function-after-unread-body", text + "\n#define AX_NOTE\nint ax_first(void *c) AX_NOTE\n{\n"
          "    return c != 0;\n}\n" + HEAD + "{\n" + RET + "}\n", NOT_A_ROW, floor=True)
    # b H-1, further facts: a primitive declared again at file scope (refused on main, by its scan of lines)
    probe("b-H1-redeclared-at-file-scope", "int ax_first(void *c)\n{\n    return c != 0;\n}\n"
          "int secp256k1_schnorrsig_sign32(void *c, unsigned char *s, const unsigned char *m, void *k, void *a);\n",
          "core/node/ax_new.c ax_first signs and is not a row", f=NEW, floor=True)
    # a L-1, b N-1: a call through a member named as a signing name is a call to the line scan, as on main
    probe("a-L1-member-call-in-new-function", func("{\n    struct ax_o *o = c;\n    return o->sign32(s, kp);\n}\n"),
          NOT_A_ROW, floor=True)
    # a, item 1: a name followed by "(" in a string is a call to the line scan (main's false alarm; it fails closed)
    probe("a-item1-string-in-new-function", func("{\n    return ax_log(c, \"secp256k1_schnorrsig_sign32(\");\n}\n"),
          NOT_A_ROW, floor=True)
    # controls of the H-1 probes: the plain forms were refused by both scans before, and still are
    probe("b-H1-control-plain-new-file", INC + HEAD + "{\n" + RET + "}\n",
          "core/node/ax_new.c ax_probe signs and is not a row", f=NEW, floor=True)
    probe("b-H1-control-renamed-wrapper", func("{\n    return sign32(c, s, kp);\n}\n"), NOT_A_ROW, floor=True)
    # M-1 (both reviewers): the walk. A probe is read through the walk (with_files), so these test which files
    # are opened: a file whose only signing name is spliced, and a trigraph in a file that holds no signing name
    probe("b-M1-walk-spliced-name-only", INC + HEAD + "{\n    return secp256k1_schnorrsig_si\\\ngn32(c, s, s, kp, 0);\n}\n",
          "core/node/ax_new.c ax_probe signs and is not a row", f=NEW)
    probe("a-M1-T9-trigraph-splices-the-name", INC + HEAD + "{\n    return secp256k1_schnorrsig_si??/\ngn32(c, s, s, kp, 0);\n}\n",
          "core/node/ax_new.c: a trigraph", f=NEW)
    probe("a-M1-K14-trigraph-no-signing-name", "static const char ax_t[] = \"??=\";\n", "core/node/ax_new.c: a trigraph",
          f=NEW)
    probe("b-M1-walk-header", INC + "static inline int ax_probe(void *c, unsigned char *s, void *kp)\n{\n" + RET + "}\n",
          "ports/ax_new/ax_new.h ax_probe signs and is not a row", f="ports/ax_new/ax_new.h")
    # The limits 3b.1 states, held as they are: each of these PASSES, here and on main (the reviewers' probes
    # K11 to K13, K15, K16, b M-1's four folders and its "##"). A case that starts to fail means the scan has
    # become stricter than the spec says: correct 3b.1's list with it. docs/notes/signing-site-scanner-design.md
    PLAIN = INC + HEAD + "{\n" + RET + "}\n"
    probe("limit-a-M1-K11-other-file-suffix", text, None, more={"core/node/ax_px.def": PLAIN})
    probe("limit-a-M1-K12-folder-named-build", text, None, more={"core/buildtx/ax_px.c": PLAIN})
    probe("limit-b-M1-folder-buildhelp", text, None, more={"signer/buildhelp/ax.c": PLAIN})
    probe("limit-b-M1-dot-folder", text, None, more={"signer/.gen/ax.c": PLAIN})
    probe("limit-b-M1-folder-superscalar", text, None, more={"core/superscalar/ax.c": PLAIN})
    probe("limit-folder-tests", text, None, more={"signer/tests/ax.c": PLAIN})
    probe("limit-a-M1-K13-name-in-asm-label", text + "\nint ax_raw(void *c, unsigned char *s, void *kp) "
          "__asm__(\"secp256k1_schnorrsig_sign32\");" + HEAD + "{\n    return ax_raw(c, s, kp);\n}\n", None)
    probe("limit-b-M1-token-pasting", text + "\n#define AX_P(a, b) a##b" + HEAD
          + "{\n    return AX_P(secp256k1_schnorrsig_si, gn32)(c, s, s, kp, 0);\n}\n", None)
    probe("limit-a-L2-K15-new-caller-of-a-row", text, None,
          more={NEW: "int ax_probe(void *k, const unsigned char *d, unsigned char *sig)\n{\n"
                     "    return gz_sg_tw_sign(k, d, sig);\n}\n"})
    probe("limit-a-L2-K16-loop-round-the-pinned-call", text.replace(CALL, "    for (int ax_i = 0; ax_i < 2; ax_i++)\n    " + CALL, 1), None)
    # Re-checks c and d of head 0e34bfd6. d's H-1: a row must not cover a call that is not its own. The
    # reviewer's probe (a function neither scan can name) directly after the body of each of the five new rows'
    # functions and of two rows main already had. In the .c files the line scan reads, the row's count refuses
    # it ("OVER"), and so does the brace rule ("BLOCK"); wallet/vectors is not read by the line scan (as on
    # main), so there the brace rule alone refuses it.
    OVER = "%s %s: the line scan files %d signing calls under this row and the token scan finds %d inside"
    BLOCK = "%s: a brace block at file scope after"
    D12 = "\n#define AX_NOTE\nstatic int\nax_n12(void *c, unsigned char *s, void *kp) AX_NOTE\n{\n" + RET + "}\n"
    D13 = ("\nint\nax_n13(c, s, kp)\n    void *c; unsigned char *s; void *kp;\n"
           "{ return secp256k1_schnorrsig_sign32(c, s, s, kp, 0); }\n")
    BEGIN_END = ("\n#define AX_BEGIN {\n#define AX_END }\nstatic int\nax_n12(void *c, unsigned char *s, void *kp)\n"
                 "AX_BEGIN\n" + RET + "AX_END\n")

    def text_of(f):
        if f in base["sitefiles"]:
            return base["sitefiles"][f]
        with open(os.path.join(root, f), encoding="utf-8") as fh:
            return fh.read()

    def behind(f, fn, more):
        """f's text with `more` placed directly after the body of fn (None when fn's heading or end is not found)."""
        t = text_of(f)
        m = re.search(r"^[A-Za-z_][^\n;]*\b%s\(" % fn, t, re.M)
        end = t.find("\n}\n", m.start()) if m else -1
        return None if end < 0 else t[:end + 3] + more + t[end + 3:]

    def probe_behind(name, f, fn, more, want):
        new_text = behind(f, fn, more)
        if new_text is None:
            faults.append("selftest: probe %s cannot be made (%s %s not found)" % (name, f, fn))
        else:
            probe(name, new_text, want, f=f)

    for f, fn, n, new in (("signer/chan_sign.c", "ch_nonce", 0, True), ("signer/chan_pay.c", "gz_sg_ch_invoice", 0, True),
                          ("program/sweep.c", "sweep_round", 0, True), ("signer/tower.c", "gz_sg_tw_sign", 1, False),
                          ("signer/round.c", "gz_sg_partial", 1, False)):
        tag = "d-H1-%s-row-%s" % ("new" if new else "old", fn)
        probe_behind(tag + "-macro-after-declarator", f, fn, D12, (OVER % (f, fn, n + 1, n), BLOCK % f))
        probe_behind(tag + "-old-style", f, fn, D13, (OVER % (f, fn, n + 1, n), BLOCK % f))
        # the same where the brace rule sees no brace (the braces come from macros): the row's count alone
        probe_behind(tag + "-braces-from-macros", f, fn, BEGIN_END, OVER % (f, fn, n + 1, n))
    V = "wallet/vectors/official_vectors.c"
    for fn in ("one_bip340", "one_bip341_keypath"):
        probe_behind("d-H1-new-row-%s-macro-after-declarator" % fn, V, fn, D12, BLOCK % V)
        probe_behind("d-H1-new-row-%s-old-style" % fn, V, fn, D13, BLOCK % V)
        # no line scan there and no brace to see: not refused, with the row or without it (main passes it too)
        probe_behind("limit-vectors-row-%s-braces-from-macros" % fn, V, fn, BEGIN_END, None)
    # d's controls: a plain new function after ch_nonce is no row; a second primitive call inside it is a pin
    probe_behind("d-H1-control-plain-function-after-row", "signer/chan_sign.c", "ch_nonce",
                 "\nstatic int ax_probe(void *c, unsigned char *s, void *kp)\n{\n" + RET + "}\n",
                 "signer/chan_sign.c ax_probe signs and is not a row")
    # c's list (N2, N3b, N7b, N8, N9, N10, N13): an unread opening after a row, in a new file, with the call on a
    # line that begins with a comment, with the name and its "(" on two lines, with only an address use inside
    probe_behind("c-N2-old-style-declarations-on-the-heading-line", T, "gz_sg_tw_sign",
                 "\nint ax_n2(c, s, kp) void *c; unsigned char *s; void *kp;\n{\n" + RET + "}\n",
                 (OVER % (T, "gz_sg_tw_sign", 2, 1), BLOCK % T))
    probe_behind("c-N3b-definition-inside-a-macro-call", T, "gz_sg_tw_sign",
                 "\n#define AX_TRY(head, body) head body\nAX_TRY(int ax_n3(void *c, unsigned char *s, void *kp),\n{\n"
                 + RET + "})\n", (OVER % (T, "gz_sg_tw_sign", 2, 1), BLOCK % T))
    probe_behind("c-N7b-address-use-in-an-unread-body-before-a-function", T, "gz_sg_tw_sign",
                 "\n#define AX_NOTE\nint ax_n7(void *c, unsigned char *s, void *kp) AX_NOTE\n{\n    return _Generic((s), "
                 "default: secp256k1_schnorrsig_sign32)(c, s, s, kp, 0);\n}\n", BLOCK % T)
    probe_behind("c-N8-indented-heading-and-macro", T, "gz_sg_tw_sign",
                 "\n#define AX_NOTE\n int ax_n8(void *c, unsigned char *s, void *kp) AX_NOTE\n{\n" + RET + "}\n",
                 (OVER % (T, "gz_sg_tw_sign", 2, 1), BLOCK % T))
    probe("c-N9-call-on-a-line-that-begins-with-a-comment", INC + "\n#define AX_NOTE\nint ax_n9(void *c, unsigned char *s, "
          "void *kp) AX_NOTE\n{\n/**/ return secp256k1_schnorrsig_sign32(c, s, s, kp, 0);\n}\n", BLOCK % NEW, f=NEW)
    probe("c-N10-name-and-parenthesis-on-two-lines", INC + "\n#define AX_NOTE\nint ax_n10(void *c, unsigned char *s, "
          "void *kp) AX_NOTE\n{\n    return secp256k1_schnorrsig_sign32\n        (c, s, s, kp, 0);\n}\n", BLOCK % NEW, f=NEW)
    # The brace rule itself (D-axsplit-15): a "{" at file scope that opens no function the scan can name, no
    # struct, union or enum, no initialiser and no extern "C" is refused, with or without a signing name inside
    probe("brace-unread-body-in-a-header", text, BLOCK % "signer/ax_probe.h",
          more={"signer/ax_probe.h": INC + "\n#define AX_NOTE\nstatic inline int ax_probe(void *c, unsigned char *s, "
                                     "void *kp) AX_NOTE\n{\n" + RET + "}\n"})
    probe("brace-unread-body-without-a-signing-name", text + "\n#define AX_NOTE\nint ax_first(void *c) AX_NOTE\n{\n"
          "    return c != 0;\n}\n", BLOCK % T)
    probe("brace-function-after-an-enum-with-values", text + "\nenum { AX_A = 1 } ax_first(void *c)\n{\n"
          "    return c != 0;\n}\n", BLOCK % T)
    probe("brace-bare-block", text + "\n{\n    int ax_x;\n}\n", BLOCK % T)
    probe("brace-attribute-after-declarator", text + "\nint ax_first(void *c) [[]]\n{\n    return c != 0;\n}\n", BLOCK % T)
    probe("control-brace-types-and-initialisers", text + "\nstruct ax_s { int a; };\ntypedef union { int a; char b; } ax_u;\n"
          "enum ax_e { AX_A = 1, AX_B };\ntypedef enum { AX_C, AX_D } ax_f;\n"
          "static const struct { int a; int b[2]; } ax_tab[] = { { 1, { 2, 3 } }, { 4, { 5, 6 } } };\n"
          "static const int ax_arr[2] = { 1, 2 };\nstatic struct ax_s ax_v = { .a = 1 };\n"
          "#ifdef __cplusplus\nextern \"C\" {\n#endif\nint ax_decl(void);\n#ifdef __cplusplus\n}\n#endif\n"
          "static int (*ax_ptr(void))(void)\n{\n    return 0;\n}\n", None)
    # What stays a limit, held as it is. Where the brace rule sees no brace (braces that come from macros, a
    # body split over the arms of a conditional) only the line scan can refuse the call: not in a header ...
    probe("limit-braces-from-macros-in-a-header", text, None,
          more={"signer/ax_probe.h": INC + "\n#define AX_BEGIN {\n#define AX_END }\nstatic inline int ax_probe(void *c, "
                                     "unsigned char *s, void *kp)\nAX_BEGIN\n" + RET + "AX_END\n"})
    # ... and not in any file when, besides, the call's line begins with a comment (the line scan does not read
    # such a line; the token scan reads the call as the name's declaration). main passes it too.
    probe("limit-braces-from-macros-and-comment-line", "#define AX_BEGIN {\n#define AX_END }\n" + INC + HEAD
          + "AX_BEGIN\n/**/ " + RET.strip() + "\nAX_END\n", None, f=NEW)
    # ... and not after a row whose own call the line scan has stopped counting (its name and "(" moved onto two
    # lines in the same change): the row's count is again equal. main passes it too (two edits, both in the diff).
    two = behind(T, "gz_sg_tw_sign", BEGIN_END)
    probe("limit-row-count-two-edits", (two or "").replace(CALL, CALL.replace("sign32(", "sign32\n        (")), None)
    # Re-check e of head e7b72ba2, H-1: a row whose own call leaves the line scan's sight. main refuses each
    # ("3b.1 lists ..., which makes no signature in the code"); the row's count refuses each here, zero included.
    S1 = text.replace(CALL, CALL.replace("sign32(", "sign32\n        ("))
    probe("e-H1-S1-row-call-on-two-lines", S1, OVER % (T, "gz_sg_tw_sign", 0, 1))
    probe("e-H1-S2-row-call-line-begins-with-a-comment", text.replace(CALL, "/**/" + CALL), OVER % (T, "gz_sg_tw_sign", 0, 1))
    RND = "signer/round.c"
    PART = "secp256k1_musig_partial_sign("
    if text_of(RND).count(PART) != 1:
        faults.append("selftest: probe e-H1-S3 cannot be made (%s is not once in %s)" % (PART, RND))
    else:
        probe("e-H1-S3-row-call-on-two-lines-round", text_of(RND).replace(PART, PART[:-1] + "\n            ("),
              OVER % (RND, "gz_sg_partial", 0, 1), f=RND)
    # S8: S1, and after the row a function neither scan can name whose call's line begins with a comment
    HID = BEGIN_END.replace(RET, "/**/ " + RET.strip() + "\n")
    s8 = behind(T, "gz_sg_tw_sign", HID)
    probe("e-H1-S8-row-call-on-two-lines-and-hidden-call-after", (s8 or "").replace(CALL, CALL.replace("sign32(", "sign32\n        (")),
          OVER % (T, "gz_sg_tw_sign", 0, 1))
    # e's controls. S9: S8's added function alone is seen by neither scan (main passes it too; a stated limit).
    probe("limit-e-S9-braces-from-macros-and-comment-line-after-a-row", s8 or "", None)
    # S4: one of a row's three calls out of the line scan's sight (main passes it; the count refuses it)
    C3 = "signer/chan_sign.c"
    own = behind(C3, "gz_sg_ch_sign_own", "")
    m = re.search(r"\bgz_sg_ch_sign_own\(", own or "")
    at = (own or "").find("secp256k1_schnorrsig_sign32(", m.start()) if m else -1
    if at < 0:
        faults.append("selftest: probe e-S4 cannot be made")
    else:
        probe("e-S4-one-of-three-calls-on-two-lines", own[:at] + "secp256k1_schnorrsig_sign32\n        (" + own[at + 28:],
              OVER % (C3, "gz_sg_ch_sign_own", 2, 3), f=C3)
    # S7: the row's call written (name)(...): an address use to the token scan, no call to the line scan
    probe("e-S7-row-call-parenthesised", text.replace(CALL, CALL.replace("secp256k1_schnorrsig_sign32(", "(secp256k1_schnorrsig_sign32)(")),
          OTHER)
    # Final re-check f of head e7b72ba2. M-1: the line scan does not count a name equal to the heading it files
    # under, so a function neither scan can name, placed directly after a row named by a floor name (sign32,
    # sg_sign32, sign_digest, gzt_sign_keypath) and calling that name, is seen by neither. main passes it too.
    for f, fn, args in (("signer/signer.c", "sign32", "c, s, kp"), ("signer/signer.c", "sg_sign32", "c, s, kp"),
                        ("core/signing/signing.c", "sign_digest", "c, s, s, 0, 0"),
                        ("wallet/tx/src/sighash.c", "gzt_sign_keypath", "c, kp, 0, s, 0")):
        probe_behind("limit-f-M1-row-own-name-after-row-%s" % fn, f, fn, BEGIN_END.replace(
            RET, "    return %s(%s);\n" % (fn, args)), None)
    # f's M3 (L-1): a floor name called inside a new row (the line scan files nothing under it today) is refused
    # by the pin (both scans read the call as inside the row, so the row's count agrees); with a pin line for
    # it added in the same change it passes. The register's own door, as a new row is on main: held by review of every pin line.
    M3 = behind(C3, "ch_nonce", "")
    m = re.search(r"^[A-Za-z_][^\n;]*\bch_nonce\(", M3 or "", re.M)
    at = (M3 or "").find("\n}\n", m.start()) if m else -1
    if at < 0:
        faults.append("selftest: probe f-M3 cannot be made")
    else:
        M3 = M3[:at] + "\n    (void)secp256k1_schnorrsig_sign32(sg->cfg.secp, 0, msg, 0, 0);" + M3[at:]
        probe("f-M3-floor-name-inside-a-new-row", M3, "signer/chan_sign.c ch_nonce calls secp256k1_schnorrsig_sign32 1 times", f=C3)
        probe("limit-f-M3-floor-name-inside-a-new-row-with-its-pin-line", M3, None, f=C3,
              pins=base["pins"] + "signer/chan_sign.c\tch_nonce\tcall\tsecp256k1_schnorrsig_sign32\t1\n")
    # the pins
    fault("pin-count", "pins", "signer/chan_sign.c\tgz_sg_ch_sign_own\tcall\tsecp256k1_schnorrsig_sign32\t3",
          "signer/chan_sign.c\tgz_sg_ch_sign_own\tcall\tsecp256k1_schnorrsig_sign32\t2")
    fault("pin-dropped", "pins", "signer/round.c\tgz_sg_partial\tcall\tsecp256k1_musig_partial_sign\t1\n", "")
    fault("pin-form", "pins", "signer/round.c\tgz_sg_partial\tcall\t", "signer/round.c gz_sg_partial call\t")
    fault("pin-stale", "pins", "signer/round.c\tgz_sg_partial\tcall\t", "signer/round.c\tgz_sg_gone\tcall\t")
    # the five rows of 2026-12-26: each is found by the scan
    for row in ("| `signer/chan_sign.c` `ch_nonce` |", "| `signer/chan_pay.c` `gz_sg_ch_invoice` |",
                "| `program/sweep.c` `sweep_round` |", "| `wallet/vectors/official_vectors.c` `one_bip340` |",
                "| `wallet/vectors/official_vectors.c` `one_bip341_keypath` |"):
        fault("site-row-dropped " + row, "spec", row, row.replace("` |", "_x` |"))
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
          "`gz_ch_build_commitment`, `ch_msg` → `secp256k1_schnorrsig_sign32`")
    fault("guard-target-early", "spec", "`gz_ch_build_commitment`, `ch_msg` → `ch_nonce`",
          "`gz_ch_build_commitment` → `ch_msg`")
    fault("guard-site-automatic", "spec", "| `signer/chan_sign.c` `gz_sg_ch_complete` | the member's own commitment, completed when it broadcasts it (row 8) | both, each its own | — | no:",
          "| `signer/chan_sign.c` `gz_sg_ch_complete` | the member's own commitment, completed when it broadcasts it (row 8) | both, each its own | AX-11 | **yes**:")

    # the code moved under the table: a content check gone, the admit gone, a new admit, the round opened unchecked
    def code_fault(name, f, old, new):
        t = base["sitefiles"].get(f)
        if t is None:
            with open(os.path.join(root, f), encoding="utf-8") as fh:
                t = fh.read()
        if old not in t:
            faults.append("selftest: fault %s cannot be made" % name)
            return
        if not [e for e in run(name, with_file(base, f, t.replace(old, new, 1))) if e.startswith("3b.2 ")]:
            faults.append("selftest: fault %s was not refused by check 11" % name)

    code_fault("guard-code-check-removed", "signer/chan_sign.c",
               "    e = ch_state_ok(sg, ch, st);\n    if (e != GZ_SG_OK) return e;\n    other = ", "    other = ")
    code_fault("guard-code-admit-removed", "signer/chan_sign.c",
               "    if (gz_sg_ax_admit(GZ_AX_CLAIM) != GZ_SG_OK) return GZ_SG_E_AX_FAMILY;", "")
    code_fault("guard-code-admit-added", "signer/chan_sign.c",
               "    e = ch_msg(ch, st, c, msg);", "    e = gz_sg_ax_admit(GZ_AX_HOST_COMMIT);\n    e = ch_msg(ch, st, c, msg);")
    code_fault("guard-code-open-unchecked", "signer/round.c", "!sg_def_same(sg, in->def) ||", "")
    code_fault("guard-code-close-ungated", "core/close/close.c",
               "    if (gz_ax_admit(GZ_AX_HELD_CLOSE) != GZ_AX_OK) FAIL(GZ_CCL_AX, GZ_CLOSE_R_INVALID);", "")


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
    # 7
    check_sites(src, hdr, errs)
    return errs


def load(root):
    def rd(p):
        with open(os.path.join(root, p), encoding="utf-8") as f:
            return f.read()
    src = {"header": rd(HEADER), "spec": rd(SPEC), "map": rd(MAP), "uses": code_labels(root), "files": {},
           "signers": code_signers(root), "sitefiles": {}}
    for f, _ in src["signers"]:
        src["sitefiles"][f] = rd(f)
    load_scan(src, root, rd)
    for line in src["spec"].splitlines():
        if line.startswith("| AX-"):
            for f in re.findall(r"`([a-z][a-z0-9_/.-]*\.[ch])`", line):
                p = os.path.join(root, f)
                if os.path.isfile(p):
                    src["files"][f] = rd(f)
    return src


def meta_main_cases(base, faults, run, ran):
    """The meta-test's second half: the four cases main's self-test makes by hand (they also stand, as main wrote
    them, at the end of selftest) run here under their names, and then each of the 16 cases of main's own
    self-test, which main refuses, must have run here and been refused here."""
    s = dict(base)
    s["line"] = base["line"] | {("signer/new.c", "gz_sg_new_ladder")}      # main's scan reports one more
    run("main-new-signing-function", s, True)
    s = dict(base)
    s["signers"] = base["signers"] | {("signer/new.c", "gz_sg_new_ladder")}
    if not run("token-scan-alone-refuses", s):
        faults.append("selftest: a new signing function found by the token scan alone was not refused")
    s = dict(base)
    s["sitefiles"] = {k: v.replace("GZ_AX_LABEL(DISTRIBUTION)", "") for k, v in base["sitefiles"].items()}
    run("main-site-label-missing", s)
    s = dict(base)
    s["uses"] = base["uses"] + [("core/x.c", "LATE")]
    run("main-label-planned", s)
    s = dict(base)
    s["files"] = {k: v.replace("GZ_AX_LABEL(PENALTY)", "") for k, v in base["files"].items()}
    run("main-file-label-missing", s)
    for name in MAIN_CASES:
        if not ran.get(name):
            faults.append("selftest: meta: main's case %s %s" % (name, "passes here" if name in ran else "did not run"))


def selftest(root):
    base = load(root)
    errs = check(base, root)
    if errs:
        return errs
    faults = []
    ran = {}           # case -> refused or not

    def run(name, s, floor=None):
        """One case: the check's findings. The meta-test of the floor, for EVERY case: whatever main's line scan
        reports alone (floor_unlisted), the check reports in the same words, so no verdict is weaker than the
        line scan's. floor=True: the case is one the line scan itself must refuse (H-1's probes)."""
        errs = check(s, root)
        if name in ran:
            faults.append("selftest: two cases named %s" % name)
        ran[name] = bool(errs)
        listed = set((x[0], x[1]) for x in parse_sites(s["spec"], []))
        low = floor_unlisted(s, listed)
        for f, fn in low:
            if "%s %s signs and is not a row of 3b.1's signing sites" % (f, fn) not in errs:
                faults.append("selftest: meta: in case %s main's line scan reports %s %s and the check does not"
                              % (name, f, fn))
        if floor and not [x for x in low if x[1] in ("ax_px", "ax_probe", "ax_first", "gz_sg_new_ladder")]:
            faults.append("selftest: meta: case %s is not refused by main's line scan itself" % name)
        return errs

    def fault(name, key, old, new, count=1):
        if old not in base[key]:
            faults.append("selftest: fault %s cannot be made (%r not found)" % (name, old))
            return
        s = dict(base)
        s[key] = base[key].replace(old, new, count)
        if not run(name, s):
            faults.append("selftest: fault %s was not refused" % name)

    # the floor is main's scan, unchanged, and it finds no signing function on this tree that is not a row
    if hashlib.sha256(floor_source().encode("utf-8")).hexdigest() != FLOOR_SHA256:
        faults.append("selftest: the line scan (code_signers, SIGN_CALL, FUNC_DEF, SIGN_DIRS, SIGN_SKIP) is not main's "
                      "at %s: it is the floor and is not edited" % FLOOR_OF)
    if (SIGN_CALL.flags, FUNC_DEF.flags) != (re.compile("x").flags, re.compile("x").flags):
        faults.append("selftest: SIGN_CALL or FUNC_DEF is compiled with a flag: the line scan is main's and has none")
    if hashlib.sha256(" ".join(sorted(SIGN_NAMES)).encode("utf-8")).hexdigest() != NAMES_SHA256:
        faults.append("selftest: SIGN_NAMES is not the list NAMES_SHA256 holds: a name was added or taken out; a "
                      "name taken out is a signing function no longer looked for")
    s = dict(base)
    s["linediff"] = ["the count of the line scan (line_counts) and the line scan (code_signers) differ on x y"]
    if s["linediff"][0] not in run("line-walks-differ", s):
        faults.append("selftest: a difference between line_counts and code_signers was not reported")
    if base["linediff"] or set(base["linen"]) != base["line"]:
        faults.append("selftest: line_counts and code_signers do not name the same functions on this tree")
    if not base["line"] or not base["line"] <= base["signers"]:
        faults.append("selftest: main's line scan finds %d signing functions, not all found by the token scan"
                      % len(base["line"]))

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
    # a row that makes no signature is refused for that reason (re-checks of 0e34bfd6, c L-3, d L-3)
    row = "| `signer/round.c` `gz_sg_partial` |"
    s = dict(base)
    s["spec"] = base["spec"].replace(row, "| `signer/round.c` `gz_sg_round_free` | nothing | both | — | no: nothing | — |\n" + row, 1)
    if "3b.1 lists signer/round.c gz_sg_round_free, which makes no signature in the code" not in run("site-row-signs-nothing", s):
        faults.append("selftest: a row for a function that makes no signature was not refused for that reason")
    # every listed name, one by one: a plain new function that calls it is a signing function (d L-2)
    names = sorted(SIGN_NAMES) + ["factory_sign_ax"]
    errs = run("every-listed-name", with_file(base, "core/node/ax_new.c", "".join(
        "int ax_name_%d(void *c)\n{\n    return %s(c);\n}\n" % (i, n) for i, n in enumerate(names))))
    for i, n in enumerate(names):
        if "core/node/ax_new.c ax_name_%d signs and is not a row of 3b.1's signing sites" % i not in errs:
            faults.append("selftest: a new function that calls %s was not reported" % n)
    scan_faults(base, root, faults, fault, run)    # checks 9 and 11, and the floor
    meta_main_cases(base, faults, run, ran)
    s = dict(base)
    s["signers"] = base["signers"] | {("signer/new.c", "gz_sg_new_ladder")}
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
    return faults


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    root = os.path.abspath(args[0]) if args else os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    if "--write-sites" in sys.argv:
        with open(os.path.join(root, PINS), "w", encoding="utf-8") as f:
            f.write(format_pins(load(root)["scan"]))
        return 0
    errs = selftest(root) if "--selftest" in sys.argv else check(load(root), root)
    for e in errs:
        print("FAIL " + e)
    if errs:
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
