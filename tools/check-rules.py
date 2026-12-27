#!/usr/bin/env python3
"""Check the rule registry (docs/notes/diag-explain.md 2.5, 6.5, 6.7; DG-T27).

  check-rules.py [--base REF] [--tags-report] [--self-test]

Fails (exit 1) on:
  - spec/rules.md that does not parse, or generated files that differ from it;
  - against REF's spec/rules.md (default origin/main; skipped when REF has
    none): a deleted row, a number whose name changed, a name whose number
    changed, a retired row brought back;
  - a Reach naming no test: `unit <name>` must be a ctest name registered in a
    CMakeLists.txt, `regtest <x>` and `hostile <x>` a file under tests/;
  - a spec tag `[rule: <name>]` naming no row.
Reports (fails only without --tags-report, which X7 removes):
  - a normative sentence of spec/ with no `[rule: ...]` or `[norule: ...]`
    tag, outside a file marked `[norule-file: ...]` (6.7).
--self-test plants each failure and expects it caught.
"""
import importlib.util
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location("gen_rules", os.path.join(ROOT, "tools", "gen-rules.py"))
gen = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(gen)

NORMATIVE = re.compile(r"\b(must|must not|never|refuse|refuses|refused|MUST|MUST NOT)\b", re.IGNORECASE)
TAG = re.compile(r"\[(rule|norule|norule-file):\s*([^\]]*)\]")


def stability(old_rows, new_rows):
    errs = []
    new_by_no = {r["no"]: r for r in new_rows}
    new_by_name = {r["name"]: r for r in new_rows}
    for o in old_rows:
        n = new_by_no.get(o["no"])
        if n is None:
            if o["name"] in new_by_name:
                errs.append("%s renumbered %d -> %d" % (o["name"], o["no"], new_by_name[o["name"]]["no"]))
            else:
                errs.append("row %d %s deleted (retire it instead)" % (o["no"], o["name"]))
            continue
        if n["name"] != o["name"]:
            errs.append("number %d renamed or reused: %s -> %s" % (o["no"], o["name"], n["name"]))
        if o["retired"] and not n["retired"]:
            errs.append("%s was retired and is back" % o["name"])
    return errs


def ctest_names(root):
    names = set()
    for d, _, files in os.walk(root):
        if "/build" in d or "/.git" in d or "/_deps" in d:
            continue
        for f in files:
            if f != "CMakeLists.txt":
                continue
            t = open(os.path.join(d, f), encoding="utf-8", errors="replace").read()
            names.update(re.findall(r"add_test\(\s*NAME\s+([A-Za-z0-9_\-]+)", t))
            names.update(re.findall(r"gz_add_test\(\s*([A-Za-z0-9_\-]+)", t))
            names.update(re.findall(r"gz_add_[a-z_]*test\(\s*([A-Za-z0-9_\-]+)", t))
            # per-module wrappers: gz_tree_test(checks) registers tree_checks
            names.update(a + "_" + b for a, b in re.findall(r"\bgz_([a-z]+)_test\(\s*([A-Za-z0-9_]+)", t))
            # set(LIST a b c), read by foreach(v ${LIST})
            lists = {k: v.split() for k, v in re.findall(r"\bset\(\s*([A-Za-z_][A-Za-z0-9_]*)\s+([^)$\"]*)\)", t)}
            # foreach(v a b c) ... add_test(NAME x_${v}_y ...) ... endforeach(), and a name made from v by
            # string(REPLACE "-" "_" tname "${v}") in the loop (CMakeLists.txt's signing sections)
            for var, items, body in re.findall(r"\bforeach\(\s*([A-Za-z_][A-Za-z0-9_]*)\s+([^)]*)\)(.*?)\bendforeach\(",
                                               t, re.S):
                its = []
                for it in items.split():
                    lm = re.fullmatch(r"\$\{([A-Za-z_][A-Za-z0-9_]*)\}", it)
                    its += lists.get(lm.group(1), []) if lm else [it]
                its = [it for it in its if re.fullmatch(r"[A-Za-z0-9_\-]+", it)]
                forms = {var: lambda s: s}
                for a, b, dv in re.findall(r"string\(\s*REPLACE\s+\"([^\"]*)\"\s+\"([^\"]*)\"\s+([A-Za-z_][A-Za-z0-9_]*)"
                                           r"\s+\"\$\{%s\}\"\s*\)" % var, body):
                    forms[dv] = (lambda a, b: lambda s: s.replace(a, b))(a, b)
                for v, fn in forms.items():
                    for tmpl in re.findall(r"add_test\(\s*NAME\s+([A-Za-z0-9_\-]*\$\{%s\}[A-Za-z0-9_\-]*)" % v, body):
                        names.update(tmpl.replace("${%s}" % v, fn(it)) for it in its)
    return names


def reach_errors(rows, root):
    errs = []
    names = None
    for r in rows:
        if r["retired"]:
            continue
        m = re.match(r"^(unit|regtest|hostile)\s+([A-Za-z0-9_.\-/]+)", r["reach"])
        if not m:
            errs.append("%s: reach %r is not unit/regtest/hostile <name>" % (r["name"], r["reach"]))
            continue
        kind, what = m.group(1), m.group(2)
        if kind == "unit":
            if names is None:
                names = ctest_names(root)
            if what not in names:
                errs.append("%s: unit test %s is not a ctest name" % (r["name"], what))
        else:
            found = False
            for d, _, files in os.walk(os.path.join(root, "tests")):
                if any(os.path.splitext(f)[0] == what or f == what for f in files):
                    found = True
                    break
            if not found:
                errs.append("%s: %s scenario %s not found under tests/" % (r["name"], kind, what))
    return errs


def sentences(text):
    """(line number, sentence) of the normative text: outside code blocks,
    quotations, tables' header rows and the change logs."""
    out = []
    in_code = False
    skip_section = False
    for n, line in enumerate(text.splitlines(), 1):
        s = line.strip()
        if s.startswith("```"):
            in_code = not in_code
            continue
        if in_code:
            continue
        if s.startswith("#"):
            skip_section = bool(re.match(r"^#+\s*(\d+(\.\d+)*\.?\s*)?Changes", s))
            continue
        if skip_section or s.startswith(">"):
            continue
        for part in re.split(r"(?<=[.;!?])\s+(?=[A-Z`(])", s):
            out.append((n, part))
    return out


def tag_check(spec_dir, names):
    """(errors, untagged list)."""
    errs, untagged = [], []
    for f in sorted(os.listdir(spec_dir)):
        if not f.endswith(".md") or f == "rules.md":
            continue
        text = open(os.path.join(spec_dir, f), encoding="utf-8").read()
        whole = "[norule-file:" in text
        for n, s in sentences(text):
            tags = TAG.findall(s)
            for kind, val in tags:
                if kind == "rule":
                    for name in [v.strip().strip("`") for v in val.split(",") if v.strip()]:
                        if name not in names:
                            errs.append("%s:%d: tag names no row: %s" % (f, n, name))
            if whole or tags:
                continue
            if NORMATIVE.search(s):
                untagged.append("%s:%d" % (f, n))
    return errs, untagged


def run(root, base, tags_report, quiet=False):
    errs = []
    try:
        with open(os.path.join(root, "spec", "rules.md"), encoding="utf-8") as fh:
            engines, rows = gen.parse_registry(fh.read())
    except gen.RegistryError as e:
        return ["spec/rules.md: %s" % e]
    if root == ROOT:
        outs = gen.outputs()
        for path, text in outs.items():
            old = open(path, encoding="utf-8").read() if os.path.exists(path) else None
            if old != text:
                errs.append("%s differs from spec/rules.md (run tools/gen-rules.py)" % os.path.relpath(path, ROOT))
    if base:
        try:
            old_text = subprocess.run(["git", "-C", root, "show", "%s:spec/rules.md" % base], check=True,
                                      capture_output=True, text=True).stdout
        except subprocess.CalledProcessError:
            old_text = None
        if old_text is not None:
            try:
                _, old_rows = gen.parse_registry(old_text)
                errs += stability(old_rows, rows)
            except gen.RegistryError as e:
                errs.append("%s's spec/rules.md: %s" % (base, e))
    errs += reach_errors(rows, root)
    terrs, untagged = tag_check(os.path.join(root, "spec"), {r["name"] for r in rows})
    errs += terrs
    if untagged:
        msg = "%d normative sentences of spec/ carry no rule or norule tag (6.7)" % len(untagged)
        if tags_report:
            if not quiet:
                print("check-rules: report: " + msg)
        else:
            errs.append(msg + ": " + ", ".join(untagged[:20]))
    return errs


# ---- DG-T27: the self-test ------------------------------------------------------------
ROW = "| {no} | `{name}` | both | `x.md` 1 | refused | — | — | — | — | unit `t1` | 0.1 | {ret} |"
HDR = ("| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |\n"
       "|---|---|---|---|---|---|---|---|---|---|---|---|\n")
ENG = ("| Engine | Area | Scope | From | To | Explained |\n|---|---|---|---|---|---|\n"
       "| tree | 0x0002 | factory | 100 | 299 | no |\n\n")


PROFILED = (ENG + "| Gate | Profile | Value | Spec |\n|---|---|---|---|\n| `tree.g` | `p1` | 1 | `x.md` |\n"
            "| `tree.g` | `p2` | 2 | `x.md` |\n\n" + HDR +
            "| 100 | `tree.a` | both | `x.md` 1 | refused | — | — | `tree.g` (p1) | — | unit `t1` | 0.1 | — |\n"
            "| 199 | `tree.g` | both | `x.md` 1 | passed | — | `ran:count`, `profile:enum` | — | — | unit `t1` | 0.1 | — |\n")


def registry(rows):
    return ENG + HDR + "\n".join(ROW.format(no=n, name=nm, ret=rt) for n, nm, rt in rows) + "\n"


def self_test():
    failures = 0
    SCRATCH = "a" + ".md"   # the self-test's scratch spec file, in a temporary tree

    def expect(label, errs, want):
        nonlocal failures
        hit = any(want in e for e in errs)
        if not hit:
            failures += 1
            print("self-test FAIL: %s: expected %r in %r" % (label, want, errs))

    _, base_rows = gen.parse_registry(registry([(100, "tree.a", "—"), (101, "tree.b", "—")]))

    def stab(rows):
        _, new = gen.parse_registry(registry(rows))
        return stability(base_rows, new)

    expect("deleted row", stab([(100, "tree.a", "—")]), "deleted")
    expect("renumbered row", stab([(100, "tree.a", "—"), (102, "tree.b", "—")]), "renumbered")
    expect("renamed row", stab([(100, "tree.a", "—"), (101, "tree.c", "—")]), "renamed or reused")
    if stab([(100, "tree.a", "—"), (101, "tree.b", "0.2"), (102, "tree.c", "—")]):
        failures += 1
        print("self-test FAIL: retiring and adding a row must pass")
    # Parse errors.
    for label, text, want in [
        ("reused number", registry([(100, "tree.a", "—"), (100, "tree.b", "—")]), "reused"),
        ("out of range", registry([(300, "tree.a", "—")]), "outside"),
        ("byte argument", registry([(100, "tree.a", "—")]).replace("| refused | — | — |", "| refused | — | `k:bytes` |", 1),
         "argument kind"),
        ("no reach", registry([(100, "tree.a", "—")]).replace("unit `t1`", "—"), "no reach"),
        ("profile not of the gate", PROFILED.replace("`tree.g` (p1)", "`tree.g` (p9)"), "not a profile"),
        ("check of a profiled gate without profiles", PROFILED.replace("`tree.g` (p1)", "`tree.g`"), "names its profiles"),
        ("profiles of a gate without them", PROFILED.replace("| `tree.g` | `p1` | 1 | `x.md` |\n", "").replace("| `tree.g` | `p2` | 2 | `x.md` |\n", ""), "has no profiles"),
        ("profiled gate without profile:enum", PROFILED.replace("`ran:count`, `profile:enum`", "`ran:count`"),
         "profile:enum"),
        ("profile value twice", PROFILED.replace("| `p2` | 1 |", "| `p2` | 2 |").replace("| `p1` | 1 |", "| `p1` | 2 |"),
         "twice"),
    ]:
        try:
            gen.parse_registry(text)
            failures += 1
            print("self-test FAIL: %s parsed" % label)
        except gen.RegistryError as e:
            if want not in str(e):
                failures += 1
                print("self-test FAIL: %s: %s" % (label, e))
    # A gate with profiles: registered per profile, membership per rule.
    _, prow = gen.parse_registry(PROFILED)
    if [r["name"] for r in gen.gate_members(prow, "tree.g", "p1")] != ["tree.a"] or gen.gate_members(prow, "tree.g", "p2"):
        failures += 1
        print("self-test FAIL: per-profile gate members")
    # Tags and reach, in a scratch tree.
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, "spec"))
        os.makedirs(os.path.join(d, "tests"))
        with open(os.path.join(d, "CMakeLists.txt"), "w") as f:
            f.write("add_test(NAME t1 COMMAND x)\n")
        with open(os.path.join(d, "spec", "rules.md"), "w") as f:
            f.write(registry([(100, "tree.a", "—")]))
        cases = {
            "untagged MUST": ("The member MUST refuse it.\n", "carry no rule"),
            "untagged lower-case must": ("The host must wait.\n", "carry no rule"),
            "untagged never": ("It never signs twice.\n", "carry no rule"),
            "untagged refuses": ("The engine refuses a second round.\n", "carry no rule"),
            "tag naming no row": ("The member MUST refuse it. [rule: tree.zzz]\n", "names no row"),
        }
        for label, (body, want) in cases.items():
            with open(os.path.join(d, "spec", SCRATCH), "w") as f:
                f.write("# A\n\n" + body)
            expect(label, run(d, None, False, True), want)
        for label, body in [("tagged", "The member MUST refuse it. [rule: tree.a]\n"),
                            ("norule", "It never signs twice. [norule: descriptive]\n"),
                            ("whole file", "[norule-file: the program's]\n\nIt MUST be so.\n"),
                            ("change log", "## Changes\n\nIt MUST be so.\n")]:
            with open(os.path.join(d, "spec", SCRATCH), "w") as f:
                f.write("# A\n\n" + body)
            errs = run(d, None, False, True)
            if errs:
                failures += 1
                print("self-test FAIL: %s: %r" % (label, errs))
        with open(os.path.join(d, "spec", "rules.md"), "w") as f:
            f.write(registry([(100, "tree.a", "—")]).replace("unit `t1`", "unit `t9`"))
        with open(os.path.join(d, "spec", SCRATCH), "w") as f:
            f.write("# A\n")
        expect("reach naming no test", run(d, None, False, True), "not a ctest name")
        # names a loop makes from a set() list and string(REPLACE) (the signing sections' halves)
        cml = ('set(SECS a-1 b)\nforeach(s ${SECS} c)\n  string(REPLACE "-" "_" tn "${s}")\n'
               '  add_test(NAME u_${tn}_x COMMAND t ${s})\nendforeach()\n')
        sub = os.path.join(d, "sub")
        os.makedirs(sub, exist_ok=True)
        with open(os.path.join(sub, "CMakeLists.txt"), "w") as f:
            f.write(cml)
        got = ctest_names(d)
        if not {"u_a_1_x", "u_b_x", "u_c_x"} <= got or "u_a-1_x" in got:
            failures += 1
            print("self-test FAIL: loop names from set() and string(REPLACE): %r" % sorted(got))
    print("check-rules self-test: %s" % ("FAIL" if failures else "PASS"))
    return 1 if failures else 0


def main(argv):
    if "--self-test" in argv:
        return self_test()
    base = "origin/main"
    if "--base" in argv:
        base = argv[argv.index("--base") + 1]
        if base == "none":
            base = None
    errs = run(ROOT, base, "--tags-report" in argv)
    for e in errs:
        print("check-rules: " + e)
    if not errs:
        print("check-rules: OK")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
