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
  D. the code itself: every function of core/, signer/, program/, ports/ and
     wallet/ (tests, vectors and the imported core/superscalar excluded) that
     makes a signature, or calls the imported library's signing functions, is
     found by scanning for the signing calls, and must be a row of 3b.1's
     table of signing sites, which names its family or why it has none (b H-1:
     the register must be true of the code, not only of the other sources).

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
     its file (GZ_AX_LABEL(NAME)); a row that is not automatic names none;
  8. E, the journal sites of a family whose record carries no label field (second-opinion
     audit of J-1, M-388-1: the claim ladder was journaled and replayed with no label and
     this check passed): every function of core/, signer/, program/ and ports/ that calls
     a family's journal codec (JOURNAL_CALLS: the release_ladder record's gz_chp_j1_put
     and gz_chp_j1_get, AX-2) carries GZ_AX_LABEL(NAME) in its own body, the family is
     signed today, and 3b's row of the family names the file. A new record of a family
     adds its codec to JOURNAL_CALLS with its code.
--selftest runs the check, then the same sources with one fault at a time, each of
which must be refused. Exit 0 and "PASS", or 1 with every finding. Standard library only.
"""
import os
import re
import sys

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
# E: the journal codecs of a family whose record carries no label field, and the family each belongs to.
JOURNAL_CALLS = {"gz_chp_j1_put": "CLAIM", "gz_chp_j1_get": "CLAIM"}
JOURNAL_CALL = re.compile(r"\b(%s)\s*\(" % "|".join(sorted(JOURNAL_CALLS)))
FUNC_DEF = re.compile(r"^(?!(?:if|for|while|return|else|switch|do)\b)[A-Za-z_][\w \*]*?\b(\w+)\s*\([^;]*$")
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


def journal_sites_of(text, rel):
    """(file, function, NAME, labelled) for every function of `text` that calls a family's journal codec (E)."""
    calls = {}    # function -> set of NAME
    bodies = {}   # function -> its lines
    cur = None
    for line in text.splitlines():
        m = FUNC_DEF.match(line)
        if m:
            cur = m.group(1)
        bodies.setdefault(cur, []).append(line)
        if line.lstrip().startswith(("/*", "*", "//")):
            continue
        for c in JOURNAL_CALL.finditer(line):
            if c.group(1) != cur:
                calls.setdefault(cur, set()).add(JOURNAL_CALLS[c.group(1)])
    out = set()
    for fn, names in calls.items():
        body = "\n".join(bodies[fn])
        for name in names:
            out.add((rel, fn, name, bool(re.search(r"GZ_AX_LABEL\(\s*%s\s*\)" % name, body))))
    return out


def code_journal_sites(root):
    found = set()
    for d in CODE_DIRS:
        for dp, dn, fn in os.walk(os.path.join(root, d)):
            dn[:] = [x for x in dn if x not in SIGN_SKIP and not x.startswith(("build", "."))]
            for f in fn:
                if not f.endswith(".c"):
                    continue
                p = os.path.join(dp, f)
                with open(p, encoding="utf-8", errors="replace") as fh:
                    found |= journal_sites_of(fh.read(), os.path.relpath(p, root).replace(os.sep, "/"))
    return found


def check_journal(src, hdr, spec, errs):
    state = dict((h[1], h[2]) for h in hdr)
    rowfiles = dict((s[1], s[4]) for s in spec)
    if not src["journal"]:
        errs.append("no journal site of any family found (JOURNAL_CALLS): the release_ladder record's writer and "
                    "replay are expected in core/node/chanpart.c")
    for f, fn, name, labelled in sorted(src["journal"], key=lambda x: (x[0], str(x[1]), x[2])):
        if state.get(name) != "IN_CODE":
            errs.append("%s %s journals %s, which the register does not hold as signed today" % (f, fn, name))
        if not labelled:
            errs.append("%s %s journals or replays family %s and carries no GZ_AX_LABEL(%s)" % (f, fn, name, name))
        if f not in rowfiles.get(name, []):
            errs.append("%s %s journals or replays family %s, and 3b's row of GZ_AX_%s does not name %s"
                        % (f, fn, name, name, f))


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


def check_sites(src, hdr, errs):
    sites = parse_sites(src["spec"], errs)
    listed = set((s[0], s[1]) for s in sites)
    if len(listed) != len(sites):
        errs.append("%s 3b.1: a site listed twice" % SPEC)
    for f, fn in sorted(src["signers"] - listed):
        errs.append("%s %s signs and is not a row of 3b.1's signing sites" % (f, fn))
    for f, fn in sorted(listed - src["signers"]):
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
    # 8
    check_journal(src, hdr, spec, errs)
    return errs


def load(root):
    def rd(p):
        with open(os.path.join(root, p), encoding="utf-8") as f:
            return f.read()
    src = {"header": rd(HEADER), "spec": rd(SPEC), "map": rd(MAP), "uses": code_labels(root), "files": {},
           "signers": code_signers(root), "sitefiles": {}, "journal": code_journal_sites(root)}
    for f, _ in src["signers"]:
        src["sitefiles"][f] = rd(f)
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
    # 8, the journal sites (audit M-388-1). First that the scan sees the real sites, each labelled:
    J = "core/node/chanpart.c"
    want = {(J, "save_batch", "CLAIM", True), (J, "load_j1", "CLAIM", True), (J, "gz_chp_version_scan", "CLAIM", True)}
    if not want <= base["journal"]:
        faults.append("selftest: the scan does not find the release_ladder's labelled writer, replay and "
                      "read-only pass: missing %s" % sorted(want - base["journal"]))
    # then the scan itself on the real file with one site's label taken out (the state before the fix)
    text = base["files"].get(J, "")
    for fn, head in (("save_batch", "static gz_status_t save_batch("), ("load_j1", "static gz_status_t load_j1("),
                     ("gz_chp_version_scan", "gz_status_t gz_chp_version_scan(")):
        at = text.find(head)
        lab = text.find("GZ_AX_LABEL(CLAIM);", at)
        if at < 0 or lab < 0:
            faults.append("selftest: fault journal-label-%s cannot be made" % fn)
            continue
        cut = text[:lab] + text[lab + len("GZ_AX_LABEL(CLAIM);"):]
        if (J, fn, "CLAIM", False) not in journal_sites_of(cut, J):
            faults.append("selftest: the scan did not see %s without its label" % fn)
        s = dict(base)
        s["journal"] = (base["journal"] - {(J, fn, "CLAIM", True)}) | journal_sites_of(cut, J)
        if not check(s, root):
            faults.append("selftest: fault journal-label-%s was not refused" % fn)
    fault("journal-row-file", "spec", "`signer/chan_sign.c`, `core/node/chanpart.c` |", "`signer/chan_sign.c` |")
    fault("journal-family-planned", "header", 'X(2, CLAIM, GZ_AX_ST_IN_CODE, "14")', 'X(2, CLAIM, GZ_AX_ST_PLANNED, "14")')
    s = dict(base)
    s["journal"] = base["journal"] | {("core/x.c", "new_writer", "CLAIM", True)}
    if not check(s, root):
        faults.append("selftest: a journal site in a file 3b's row does not name was not refused")
    s = dict(base)
    s["journal"] = set()
    if not check(s, root):
        faults.append("selftest: a tree with no journal site found was not refused")
    return faults


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    root = os.path.abspath(args[0]) if args else os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    errs = selftest(root) if "--selftest" in sys.argv else check(load(root), root)
    for e in errs:
        print("FAIL " + e)
    if errs:
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
