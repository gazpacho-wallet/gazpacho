#!/usr/bin/env python3
"""The source check of DG-2 (docs/notes/diag-explain.md 6.2): no reason, no
verdict and no missing label outside the generated helpers.

  check-explain.py [--self-test]

Over core/**/*.c (rules.h and explain.c excepted) it fails on:
  1. a literal reason passed to a reason sink (REASON_SINKS below) in a file of
     an engine the registry marks explained, or in a function the registry
     lists as a decision function;
  3. a helper gz_x_<engine>_... called from a file outside that engine's
     callers (CALLERS below);
  4. a registered rule no code names (GZ_RULE_<NAME>, its helper, or a map
     code), unless the row is retired;
  5. a helper's result used as a verdict: in an if or while condition, after
     `!`, beside `&&`, `||` or `?`;
  6. GZ_RULE_NONE, or a literal number, as the rule of gz_action_list_add_r;
  7. a decision function listed in spec/rules.md ("Decision functions") whose
     first statement is not gz_x_visit, or that does not exist.
Item 2 of 6.2 (counted drops and state assignments outside a helper) is
enforced per engine as each is converted, through items 1 and 7 and the
test-build invariants.
--self-test plants each failure and expects it caught (DG-T27).
"""
import importlib.util
import os
import re
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location("gen_rules", os.path.join(ROOT, "tools", "gen-rules.py"))
gen = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(gen)

# Where each engine's helpers may be called: its own code, and the composite's
# slot that hosts it. Tests may call any.
CALLERS = {
    "node": ["core/node/"],
    "tree": ["core/tree/", "core/node/signslot.c"],
    "safety": ["core/node/signslot.c", "core/signing/", "core/tree/"],
    "lobby": ["core/lobby/", "core/node/lobbyslot.c"],
    "signing": ["core/signing/", "core/node/signslot.c"],
    "funding": ["core/funding/", "core/node/fundslot.c"],
    "exit": ["core/exit/"],
    "test": [],
}
# Calls whose argument at the given index is a wire reason.
REASON_SINKS = {"send_reason": 2, "gz_la_unready": 2, "gz_lobby_member_leave_reason": 1}
SKIP = ("core/gazpacho/include/gazpacho/rules.h", "core/gazpacho/include/gazpacho/rules_ids.h", "core/gazpacho/explain.c", "core/superscalar/")


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), src, flags=re.S)
    return re.sub(r"//[^\n]*", "", src)


def decision_functions(rules_text):
    out = []
    header = None
    for line in rules_text.splitlines():
        s = line.strip()
        if not (s.startswith("|") and s.endswith("|")):
            header = None
            continue
        cells = [c.strip().strip("`") for c in s[1:-1].split("|")]
        if header is None:
            header = cells
            continue
        if all(set(c) <= set("-: ") for c in cells):
            continue
        if header == ["Engine", "File", "Function"]:
            out.append(tuple(cells))
    return out


def sources(root):
    for d, _, files in os.walk(os.path.join(root, "core")):
        for f in files:
            if f.endswith((".c", ".h")):
                p = os.path.join(d, f)
                rel = os.path.relpath(p, root).replace(os.sep, "/")
                if not rel.startswith(SKIP):
                    yield rel, strip_comments(open(p, encoding="utf-8", errors="replace").read())


def func_body(src, name):
    m = re.search(r"\b%s\s*\([^;{]*\)\s*\{" % re.escape(name), src)
    if not m:
        return None
    return src[m.end():]


def call_args(src, start):
    """Split the arguments of the call whose '(' is at src[start]."""
    depth, args, cur = 0, [], ""
    for ch in src[start:]:
        if ch == "(":
            depth += 1
            if depth == 1:
                continue
        elif ch == ")":
            depth -= 1
            if depth == 0:
                args.append(cur.strip())
                return args
        elif ch == "," and depth == 1:
            args.append(cur.strip())
            cur = ""
            continue
        cur += ch
    return args


def check(root):
    errs = []
    rules_text = open(os.path.join(root, "spec", "rules.md"), encoding="utf-8").read()
    engines, rows = gen.parse_registry(rules_text)
    explained = {e for e, v in engines.items() if v["explained"] and e != "test"}
    helper_engine = {}
    for r in rows:
        if not r["retired"]:
            for fname, _ in gen.helper_list(r):
                helper_engine[fname] = r["engine"]
    dfs = decision_functions(rules_text)
    srcs = dict(sources(root))
    test_srcs = {}
    for d, _, files in os.walk(os.path.join(root, "tests")):
        for f in files:
            if f.endswith(".c"):
                p = os.path.join(d, f)
                test_srcs[os.path.relpath(p, root)] = strip_comments(open(p, encoding="utf-8",
                                                                          errors="replace").read())
    alltext = "\n".join(srcs.values())
    df_files = {f for _, f, _ in dfs}
    for rel, src in srcs.items():
        owner = None
        for e, prefixes in CALLERS.items():
            if any(rel.startswith(p) for p in prefixes[:1]):
                owner = e
        # 1. literal reasons
        if owner in explained or rel in df_files:
            for sink, idx in REASON_SINKS.items():
                for m in re.finditer(r"\b%s\s*\(" % sink, src):
                    a = call_args(src, m.end() - 1)
                    if len(a) > idx and re.fullmatch(r"\(?\s*(u?int\d+_t\s*\)\s*)?\d+[uU]?\s*\)?", a[idx]):
                        errs.append("%s: literal reason %s in %s (item 1)" % (rel, a[idx], sink))
        for m in re.finditer(r"\b(gz_x_[a-z0-9_]+)\s*\(", src):
            fname = m.group(1)
            e = helper_engine.get(fname)
            line = src.count("\n", 0, m.start()) + 1
            # 3. another engine's helper
            if e and not any(rel.startswith(p) for p in CALLERS.get(e, [])):
                errs.append("%s:%d: %s is the %s engine's helper (item 3)" % (rel, line, fname, e))
            # 5. a helper's result used as a verdict
            if e:
                before = src[max(0, m.start() - 200):m.start()]
                stmt = before[max(before.rfind(";"), before.rfind("{"), before.rfind("}")) + 1:]
                after = src[m.end():m.end() + 300]
                depth, k = 1, 0
                while k < len(after) and depth:
                    depth += {"(": 1, ")": -1}.get(after[k], 0)
                    k += 1
                tail = after[k:k + 4].lstrip()
                if (re.search(r"\b(if|while)\s*\(", stmt) or re.search(r"(!|&&|\|\||\?)\s*$", stmt)
                        or tail.startswith(("&&", "||", "?", "==", "!="))):
                    errs.append("%s:%d: %s's result used as a verdict (item 5)" % (rel, line, fname))
        # 6. no label
        for m in re.finditer(r"\bgz_action_list_add_r\s*\(", src):
            a = call_args(src, m.end() - 1)
            if len(a) == 3 and (a[2] == "GZ_RULE_NONE" or re.fullmatch(r"\(?\s*\d+[uU]?\s*\)?", a[2])):
                errs.append("%s: gz_action_list_add_r with rule %s (item 6)" % (rel, a[2]))
        if re.search(r"\bGZ_RULE_NONE\b", src) and not rel.startswith("core/node/composite.c"):
            errs.append("%s: GZ_RULE_NONE named (item 6)" % rel)
    # 4. dead rows
    test_text = "\n".join(test_srcs.values())
    for r in rows:
        if r["retired"]:
            continue
        names = ["GZ_RULE_" + gen.cname(r["name"])] + [f for f, _ in gen.helper_list(r)]
        names += [c for _, c in r["codes"]]
        hay = test_text if r["engine"] == "test" else alltext
        if not any(re.search(r"\b%s\b" % re.escape(n), hay) for n in names):
            errs.append("%s: no code names it (item 4: reach it or retire it)" % r["name"])
    # 7. decision functions begin with gz_x_visit
    for eng, f, fn in dfs:
        src = srcs.get(f)
        body = func_body(src, fn) if src is not None else None
        if body is None:
            errs.append("%s: decision function %s not found (item 7)" % (f, fn))
            continue
        first = body.lstrip()
        # declarations may come first; the first statement that is not one must be the visit
        stmts = [s.strip() for s in first.split(";")]
        for s in stmts:
            if re.match(r"^(const\s+)?(struct\s+)?[a-z_][a-z0-9_]*(\s*\*)*\s+[a-z_][a-z0-9_\[\], *=]*$", s) \
                    and not s.startswith(("return", "if", "for", "while")):
                continue
            if not s.startswith("gz_x_visit("):
                errs.append("%s: %s does not begin with gz_x_visit (item 7)" % (f, fn))
            break
    return errs


def self_test():
    failures = 0
    base_rules = open(os.path.join(ROOT, "spec", "rules.md"), encoding="utf-8").read()
    tree_rows = ("\n\n| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |\n"
                 "|---|---|---|---|---|---|---|---|---|---|---|---|\n"
                 "| 298 | `tree.zz_check` | member | `x.md` 1 | refused | `round_abort 9` | — | — | — | "
                 "unit `explain` | 0.1 | — |\n"
                 "\n| Engine | File | Function |\n|---|---|---|\n| tree | core/tree/t.c | decide |\n")
    good = ("#include \"gazpacho/rules.h\"\n"
            "static int decide(gz_action_list_t *out, int bad) {\n"
            "    uint16_t r;\n"
            "    gz_x_visit(out, 2, 2, 0, 0);\n"
            "    if (bad) { r = gz_x_tree_zz_check(out, 0, 0); send_reason(out, 1, r); return 1; }\n"
            "    return 0;\n}\n")
    plants = {
        "item 3: another engine's helper": ("core/lobby/l.c", "void f(gz_action_list_t *o) { gz_x_tree_zz_check(o, 0, 0); }\n"),
        "item 5: if (helper)": ("core/tree/u.c", "void f(gz_action_list_t *o) { if (gz_x_tree_zz_check(o, 0, 0)) g(); }\n"),
        "item 5: !helper": ("core/tree/u.c", "int f(gz_action_list_t *o) { int x = !gz_x_tree_zz_check(o, 0, 0); return x; }\n"),
        "item 5: helper &&": ("core/tree/u.c", "int f(gz_action_list_t *o) { return gz_x_tree_zz_check(o, 0, 0) && 1; }\n"),
        "item 6: NONE": ("core/tree/u.c", "void f(gz_action_list_t *o, gz_action_t *a) { gz_action_list_add_r(o, a, GZ_RULE_NONE); }\n"),
        "item 6: literal": ("core/tree/u.c", "void f(gz_action_list_t *o, gz_action_t *a) { gz_action_list_add_r(o, a, 0); }\n"),
        "item 7: no visit": ("core/tree/t.c", good.replace("    gz_x_visit(out, 2, 2, 0, 0);\n", "")),
        "item 1: literal reason": ("core/tree/t.c", good.replace("send_reason(out, 1, r)", "send_reason(out, 1, 9)")),
    }
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, "spec"))
        os.makedirs(os.path.join(d, "core", "tree"))
        os.makedirs(os.path.join(d, "core", "lobby"))
        os.makedirs(os.path.join(d, "tests"))
        with open(os.path.join(d, "spec", "rules.md"), "w") as f:
            f.write(base_rules + tree_rows)
        # The test rows must be named by a test, as in the real tree.
        with open(os.path.join(d, "tests", "t.c"), "w") as f:
            f.write("\n".join("GZ_RULE_" + gen.cname(r["name"]) for r in gen.parse_registry(base_rules)[1]) + "\n")
        # Every real row named in code, as in the real tree.
        with open(os.path.join(d, "core", "names.c"), "w") as f:
            f.write("\n".join("GZ_RULE_" + gen.cname(r["name"]) for r in gen.parse_registry(base_rules)[1]) + "\n")

        def write(rel, text):
            with open(os.path.join(d, rel), "w") as f:
                f.write(text)

        write("core/tree/t.c", good)
        clean = check(d)
        if clean:
            failures += 1
            print("self-test FAIL: the clean tree: %r" % clean)
        for label, (rel, text) in plants.items():
            write("core/tree/t.c", good)
            for p in ("core/tree/u.c", "core/lobby/l.c"):
                if os.path.exists(os.path.join(d, p)):
                    os.remove(os.path.join(d, p))
            write(rel, text)
            item = label.split(":")[0]
            errs = check(d)
            if not any("(%s" % item in e for e in errs):
                failures += 1
                print("self-test FAIL: %s not caught: %r" % (label, errs))
        # item 4: a row nothing names
        write("core/tree/t.c", good.replace("gz_x_tree_zz_check(out, 0, 0)", "9"))
        if not any("item 4" in e for e in check(d)):
            failures += 1
            print("self-test FAIL: item 4 (dead row) not caught")
    print("check-explain self-test: %s" % ("FAIL" if failures else "PASS"))
    return 1 if failures else 0


def main(argv):
    if "--self-test" in argv:
        return self_test()
    errs = check(ROOT)
    for e in errs:
        print("check-explain: " + e)
    if not errs:
        print("check-explain: OK")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
