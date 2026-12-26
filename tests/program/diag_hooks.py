#!/usr/bin/env python3
"""DG-T6a, the hook surface and its two deterministic checks
(spec/diagnostics.md 10.4 rule 1, 16; D-offcost-8, D-offcost-9).

    python3 -I diag_hooks.py coverage PROGRAM_SRC LIB [OBJ...] --release RELEASE_LIB
    python3 -I diag_hooks.py selftest PROGRAM_SRC LIB [OBJ...] --release RELEASE_LIB
    python3 -I diag_hooks.py offpath PROGRAM_SRC LIB [OBJ...] -- OFFPATH_OBJ...
    python3 -I diag_hooks.py offpath-neg PROGRAM_SRC LIB [OBJ...] -- LOOP_PROBE_OBJ -- LINE_PROBE_OBJ

The hook surface is enumerated, never listed by hand:

  boundary   every function defined in a diagnostics object (diag*.o) and
             called from the program's other objects: the symbol table
             (nm) of LIB, the test build's program library, and OBJ (main.o);
  inline     every static inline function of the hook headers
             (PROGRAM_SRC/diag_*.h), which the compiler copies into the caller;
  forwarder  every static function of a diagnostics source (diag_*.c) whose
             address is taken: a wrapped port's entry (B9, B11, B16);
  macro      every macro of the program's other sources that calls a hook
             (the storage tables' TRACE, B18).

coverage: every boundary, inline and forwarder hook opens the guard's counting
scope as its first statement (GZD_HOOK_OUT, compiled out, or GZD_HOOK_SCOPE,
the same in both builds; diag.h), so DG-T6a's deterministic guard counts the
work done in it; every macro calls hooks only. The one exemption is the
diagnostics API (reading, export, erase, status: the person asks for it, it is
not a hook), and each exempt function is checked to be called from the API's
objects alone, and a test build's helper (a name with _test_) is checked to
be absent from the release library. A callback handed only to the API's
reader is the API's. A hook added without a scope, a forwarder added unwrapped, or a
symbol the sources do not define fails, naming it.

selftest: the checker on altered copies of the sources and of the symbol
table: each alteration (a scope removed from gzpd_step_end, a new inline hook,
a new forwarder, a boundary symbol with no source, a macro doing other work,
an API function called from the engine) must be named.

offpath: DG-T6a's check of pure CPU work, which no counter sees and timing
on a shared runner resolves only down to a few per cent. OFFPATH_OBJ are the
hook sources compiled with the mode OFF made a constant (GZP_DIAG_OFFPATH:
gzd_on() is 0, so the compiler removes exactly the code that runs only with
the mode on; gzd_begin() answers 0 after a call to a marker, since a real OFF
build calls it) plus a probe object that makes every inline hook a
function of its own. What is left of each hook is its OFF path, read from
the machine code by diag_offpath.py with every call on it followed: the real
gzd_begin and gzd_on read whole, a function of the objects charged to the
hook, a function they do not hold only where the hook's exception lists it
and EXTERNAL gives its reason and bound, anything else a failure (closed).
Each OFF path, callees included, must be straight-line (no cycle in its
control flow, no repeated string instruction: no loop), make no system call
and read no clock, and be at most OFF_MAX instructions. The only exceptions
are named in diag_offpath.OFF_EXCEPT (and STARTUP, FACTS), each with its
reason and its own bound; one not met fails, and so does an exception that
names no hook of the surface (so the list cannot go stale).

offpath-neg: the OFF-path check's negative test: work placed in
gzpd_step_end (a CPU loop on one step in 64, the reviewer's case;
straight-line computation of about 2 % of a step; a clock read; a call to an
unlisted function; a loop in an out-of-line helper), and in copies of the
real sources (a loop and a system call in gzd_begin, a loop in gzd_on); the
check must fail on each for its own reason.
"""
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks  # noqa: E402
import diag_offpath as dp  # noqa: E402

# The diagnostics API: called by the person's request through api.c, never on
# the wallet's own path. Exempt from the scope, checked to be called from these
# objects alone.
API = re.compile(r"^(api(_\w+)?|diag_cli|diag_export)\.c\.o(bj)?$")
API_ONLY = {"gzpd_erase": API, "gzpd_export_info": API, "gzpd_export_make": API, "gzpd_export_take": API,
            "gzpd_filter_any": API, "gzpd_free_lines": API, "gzpd_read_chain": API, "gzpd_read_lines": API,
            "gzpd_settings": API, "gzpd_status": API,
            # `gazpacho diag ...`: the program run as the trace's reader, no wallet.
            "gzp_diag_cli": re.compile(r"^main\.c\.o(bj)?$")}
# The API's own sources: no hook in them (checked: what they define for the
# rest of the program is API_ONLY), so their callbacks are not forwarders.
API_FILES = ("diag_cli.c", "diag_export.c")
SCOPES = ("GZD_HOOK_OUT(", "GZD_HOOK_SCOPE(")
HOOK_NAME = re.compile(r"^(gzp[dcnf]_\w+)$")
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "do", "_Alignof", "__attribute__", "defined"}

def strip_c(text):
    """Comments and string and character literals blanked, lines kept."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(c + " " * (min(j, n) - i - 1) + c)
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def functions(text):
    """{name: (is_static, is_inline, body)} of the functions defined at file
    scope of stripped C text (preprocessor lines kept out of the scan)."""
    t = re.sub(r"(?m)^[ \t]*#.*(\\\n.*)*$", lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)
    found, depth, i = {}, 0, 0
    while i < len(t):
        c = t[i]
        if c == "{":
            if depth == 0:
                j = i - 1
                while j >= 0 and t[j].isspace():
                    j -= 1
                if j >= 0 and t[j] == ")":
                    k, d = j, 0
                    while k >= 0:
                        d += t[k] == ")"
                        d -= t[k] == "("
                        if d == 0:
                            break
                        k -= 1
                    m = re.search(r"(\w+)\s*$", t[:k])
                    if m and m.group(1) not in KEYWORDS:
                        start = t.rfind(";", 0, m.start())
                        start = max(start, t.rfind("}", 0, m.start()))
                        head = t[start + 1:m.start()]
                        e, d = i, 0
                        while e < len(t):
                            d += t[e] == "{"
                            d -= t[e] == "}"
                            if d == 0:
                                break
                            e += 1
                        found[m.group(1)] = ("static" in head.split(), "inline" in head.split(), t[i + 1:e], i, e)
                        i = e + 1
                        continue
            depth += 1
        elif c == "}":
            depth -= 1
        i += 1
    return found


def exempt(name):
    """The diagnostics API, or a test build's helper (checked: not in the
    release library)."""
    return name in API_ONLY or "_test_" in name


def enclosing(fns, at):
    return next((n for n, v in fns.items() if v[3] <= at <= v[4]), None)


def first_statement(body):
    return body.lstrip()


def macros(text):
    """{name: body} of the function-like macros of stripped C text."""
    out = {}
    for m in re.finditer(r"(?m)^[ \t]*#[ \t]*define[ \t]+(\w+)\(([^)]*)\)((?:.*\\\n)*.*)$", text):
        out[m.group(1)] = m.group(3).replace("\\\n", " ")
    return out


def read_sources(src):
    """{file name: stripped text} of PROGRAM_SRC's .c and .h files."""
    out = {}
    for f in sorted(os.listdir(src)):
        if f.endswith((".c", ".h")):
            with open(os.path.join(src, f), encoding="utf-8") as fh:
                out[f] = strip_c(fh.read())
    return out


def nm_records(paths):
    """[(object, type, symbol)] of every object of the archives and objects."""
    recs = []
    for p in paths:
        out = subprocess.run(["nm", "-A", p], capture_output=True, text=True, check=True).stdout
        for line in out.splitlines():
            head, _, rest = line.rpartition(": ") if ": " in line else line.rpartition(":")
            parts = rest.split()
            if len(parts) < 2:
                continue
            typ, sym = parts[-2], parts[-1]
            obj = os.path.basename(head.split(":")[-1] if ":" in head else head)
            recs.append((obj, typ, sym))
    return recs


def is_diag_obj(o):
    return o.startswith("diag")


def surface(srcs, recs):
    """The hook surface: [(name, kind, where)] and the problems found
    enumerating it."""
    hooks, problems = [], []
    defined = {s: o for o, t, s in recs if t in "T" and is_diag_obj(o)}
    callers = {}
    for o, t, s in recs:
        if t == "U" and not is_diag_obj(o) and o not in ("test_work.c.o", "test_work.c.obj"):
            callers.setdefault(s, set()).add(o)
    for s in sorted(set(defined) & set(callers)):
        hooks.append((s, "boundary", sorted(callers[s])))
    for f, text in srcs.items():
        if not (f.startswith("diag_") and f.endswith(".h")):
            continue
        for name, (st, inl, *_) in functions(text).items():
            if st and inl:
                hooks.append((name, "inline", [f]))
    for f, text in srcs.items():
        if not (f.startswith("diag_") and f.endswith(".c")) or f in API_FILES:
            continue
        fns = functions(text)
        for name, (st, *_) in fns.items():
            if not st:
                continue
            uses = [m.start() for m in re.finditer(r"\b%s\b(?!\s*\()" % re.escape(name), text)
                    if not re.search(r"(\.|->)\s*$", text[max(0, m.start() - 4):m.start()])]
            if not uses:
                continue
            within = {enclosing(fns, u) for u in uses}
            if within and all(w and exempt(w) for w in within):
                hooks.append((name, "callback", sorted(within)))  # handed to the API's reader only
            else:
                hooks.append((name, "forwarder", [f]))
    names = {h[0] for h in hooks}
    for f, text in srcs.items():
        if f.startswith("diag") or f.startswith("test_work"):
            continue
        for name, body in macros(text).items():
            called = set(re.findall(r"\b(\w+)\s*\(", body)) - KEYWORDS
            hooked = {c for c in called if HOOK_NAME.match(c)}
            if not hooked:
                continue
            hooks.append((name, "macro", [f]))
            other = called - hooked
            if other:
                problems.append("macro %s (%s) calls %s besides hooks: work outside any hook's scope" %
                                (name, f, ", ".join(sorted(other))))
            for c in sorted(hooked - names):
                problems.append("macro %s (%s) calls %s, not a hook of the surface" % (name, f, c))
    return hooks, problems, callers


def coverage(srcs, recs, release=None):
    """[(name, kind, how)] and the failures. release: the symbols the release
    library defines."""
    hooks, fails, callers = surface(srcs, recs)
    for o, t, s in recs:
        if t == "T" and o.replace(".obj", ".o").replace(".c.o", ".c") in API_FILES and s in callers \
                and s not in API_ONLY:
            fails.append("%s, defined in the API's %s, is called from %s: not the API" %
                         (s, o, ", ".join(sorted(callers[s]))))
    bodies = {}
    for f, text in srcs.items():
        if f.startswith("diag"):
            for name, (_, _, body, *_) in functions(text).items():
                bodies.setdefault(name, (f, body))
    table = []
    for name, kind, where in hooks:
        if kind == "macro":
            table.append((name, kind, "calls hooks only"))
            continue
        if kind == "callback":
            table.append((name, kind, "the API's reader callback, used in %s only" % ", ".join(where)))
            continue
        if name in API_ONLY:
            bad = [o for o in callers.get(name, ()) if not API_ONLY[name].match(o)]
            if bad:
                fails.append("%s is exempt as the diagnostics API but is called from %s" % (name, ", ".join(bad)))
            table.append((name, kind, "API, called from %s only" % ", ".join(sorted(callers.get(name, ())))))
            continue
        if "_test_" in name:
            if release is None:
                fails.append("%s: a test helper, but no release library given to check it is not there" % name)
            elif name in release:
                fails.append("%s is exempt as a test build's helper but is in the release library" % name)
            table.append((name, kind, "test build only (not in the release library)"))
            continue
        if name not in bodies:
            fails.append("%s (%s, %s): no definition found in the diagnostics sources" % (name, kind, where[0]))
            continue
        f, body = bodies[name]
        first = first_statement(body)
        if not first.startswith(SCOPES):
            fails.append("%s (%s, %s) does not open the guard's scope: its first statement is not GZD_HOOK_OUT "
                         "or GZD_HOOK_SCOPE" % (name, kind, f))
            continue
        table.append((name, kind, first.split("(")[0] + ", " + f))
    return table, fails


# ---- selftest ------------------------------------------------------------------------------
def selftest(srcs, recs, release, check):
    def named(alter_src, alter_recs, want, what):
        s, r = dict(srcs), list(recs)
        if alter_src:
            alter_src(s)
        if alter_recs:
            r = alter_recs(r)
        _, fails = coverage(s, r, release)
        check(any(want in x for x in fails), "selftest: %s is named (%s)" % (what, "; ".join(fails)[:200] or "none"))

    def unscope_step_end(s):
        t = s["diag_exec.h"]
        i = t.find("gzpd_step_end(gzpd_exec_t")
        j = t.find("GZD_HOOK_OUT();", i)
        s["diag_exec.h"] = t[:j] + " " * len("GZD_HOOK_OUT();") + t[j + len("GZD_HOOK_OUT();"):]
    named(unscope_step_end, None, "gzpd_step_end", "the scope removed from gzpd_step_end (the reviewer's case)")

    def new_inline(s):
        s["diag_exec.h"] += "\nstatic inline void gzpd_new_hook(gzpd_exec_t *d) { d->n_passed++; }\n"
    named(new_inline, None, "gzpd_new_hook", "a new inline hook without a scope")

    def new_forwarder(s):
        s["diag_wallet.c"] += ("\nstatic int w_new(void *ctx) { return inner.plan(ctx, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0); }"
                               "\nstatic void set_new(void) { traced.plan = (void *)w_new; }\n")
    named(new_forwarder, None, "w_new", "a new forwarder without a scope")

    def ghost(r):
        return r + [("diag_exec.c.o", "T", "gzpd_ghost"), ("executor.c.o", "U", "gzpd_ghost")]
    named(None, ghost, "gzpd_ghost", "a boundary symbol with no source")

    def bad_macro(s):
        s["executor.c"] += "\n#define TRACE2(x) do { gzpd_us(); (void)strlen(x); } while (0)\n"
    named(bad_macro, None, "TRACE2", "a macro doing work besides its hooks")

    def api_from_engine(r):
        return r + [("executor.c.o", "U", "gzpd_status")]
    named(None, api_from_engine, "gzpd_status", "an API function called from the engine")

    def test_helper_in_release(r):
        release.add("gzpd_test_plant")
        return r
    named(None, test_helper_in_release, "gzpd_test_plant", "a test helper in the release library")
    release.discard("gzpd_test_plant")


# ---- offpath -------------------------------------------------------------------------------
def hook_names(srcs, recs):
    """{hook: kind} of the surface the OFF-path check reads, and {hook:
    'OUT'|'SCOPE'}: which scope it opens (GZD_HOOK_SCOPE runs compiled out too)."""
    hooks, _, _ = surface(srcs, recs)
    names = {h[0]: h[1] for h in hooks if h[1] not in ("macro", "callback") and not exempt(h[0])}
    # The diagnostics sources' internal hooks too (a scope at their first
    # statement, called only from other hooks): each checked.
    for f, text in srcs.items():
        if f.startswith("diag") and f.endswith(".c") and f not in API_FILES:
            fns = functions(text)
            for name, (st, _, body, *_) in fns.items():
                if name not in names and not exempt(name) and first_statement(body).startswith(SCOPES):
                    names[name] = "internal" + (" static" if st else "")
    scope = {}
    for f, text in srcs.items():
        if f.startswith("diag"):
            for name, (_, _, body, *_) in functions(text).items():
                if name in names and name not in scope:
                    first = first_statement(body)
                    scope[name] = "SCOPE" if first.startswith("GZD_HOOK_SCOPE(") else "OUT"
    return names, scope


def offpath(srcs, recs, out_recs, groups, check, only=None, quiet=False):
    """groups: {'model': objs, 'real': objs, 'out': objs}. Each hook's OFF
    path and every callee it reaches (diag_offpath.py)."""
    names, scope = hook_names(srcs, recs)
    cc = dp.compiler_of(groups["model"])
    known = dp.use_compiler(cc)
    print("offpath: the objects were compiled by %s; bounds kept for %s" % (
        "%s %d" % cc if cc else "an unrecognised compiler", ", ".join("%s %d" % k for k in sorted(dp.OFF_COMPILERS))))
    if only is None:
        check(known, "offpath: bounds for this build's compiler (%s): the OFF-path bounds in tests/program/"
              "diag_offpath.py are kept per compiler and major version; extend OFF_COMPILERS (and, where its figures "
              "differ, OFF_EXCEPT_BY_COMPILER) with this compiler's measured counts, printed below, in a pull request "
              "of its own: a change to what CI gates (docs/notes/ci.md); never by raising another compiler's bound" %
              ("%s %d" % cc if cc else "unrecognised: no GCC or clang version in the objects' .comment"))
    model, real, out = (dp.Code(groups[k]) for k in ("model", "real", "out"))
    for code, what in ((model, "OFF-path"), (real, "real"), (out, "compiled-out")):
        for p in code.problems:
            check(False, "offpath: the %s objects read whole: %s" % (what, p))
        check(len(code.funcs) > 0, "offpath: the %s objects hold functions (%d)" % (what, len(code.funcs)))
    reach = dp.out_reachable(out, out_recs, is_diag_obj)
    c = dp.Checker(names, scope, model, real, out, reach)
    probe = {f: v for f, v in model.funcs.items() if "offpath_probe" in model.obj_of[f]}
    lines = []
    probs, n_on = c.on()
    for p in probs:
        check(False, "offpath: " + p)
    bn, _, bprobs, _ = c.begin()
    for p in bprobs:
        check(False, "offpath: " + p)
    if only is None or "gzd_begin" in only:
        check(not probs and not bprobs, "offpath: the real gzd_on (%d instructions, at most %d) and gzd_begin "
              "(%d, at most %d): no loop, no call, no system call" % (n_on, dp.ON_MAX, bn, dp.BEGIN_MAX))
    for name in sorted(names):
        if only is not None and name not in only:
            continue
        line, fails = c.hook(name, probe.get(name) if names[name] == "inline" else None)
        if line:
            lines.append(line)
        for f in fails:
            check(False, f)
        if not fails and not quiet:
            check(True, "offpath: %s" % line.split("  [")[0].strip())
    if only is None:
        for name in sorted(set(dp.OFF_EXCEPT) | set(dp.STARTUP) | set(dp.FACTS)):
            check(name in names, "offpath: the exception %s names a hook of the surface" % name)
        for caller, callees in sorted(dp.HOOK_CALLS.items()):
            check(caller in names and all(k in names for k in callees),
                  "offpath: HOOK_CALLS %s names hooks of the surface" % caller)
        listed = set().union(*(v[2] for v in list(dp.OFF_EXCEPT.values()) + list(dp.STARTUP.values())))
        check(listed <= set(dp.EXTERNAL), "offpath: every external call an exception lists has its reason and "
              "bound in EXTERNAL (%s)" % ", ".join(sorted(listed - set(dp.EXTERNAL))) or "-")
        check(not (set(dp.EXTERNAL) - c.used_ext - listed), "offpath: EXTERNAL names no call nothing lists (%s)" %
              (", ".join(sorted(set(dp.EXTERNAL) - c.used_ext - listed)) or "-"))
    print("\n".join(lines))
    return c


NEG_CASES = (
    # (name, what, which group the objects replace, hook named, reason (a regular expression))
    ("loop", "a CPU loop on one step in 64 (the reviewer's case) in gzpd_step_end", "probe", "gzpd_step_end",
     r"gzpd_step_end's OFF path: \d+ instructions \(at most \d+\), [1-9]\d* loop"),
    ("line", "straight-line work on every step (about 2 % of a step) in gzpd_step_end", "probe", "gzpd_step_end",
     r"gzpd_step_end's OFF path: (4[1-9]|[5-9]\d|\d{3,}) instructions \(at most 40\)"),
    ("clock", "a clock read on every step (gzpd_us) in gzpd_step_end", "probe", "gzpd_step_end",
     r"gzpd_step_end: calls the trace's clock gzpd_us"),
    ("call", "a call to an unlisted function (getpid) in gzpd_step_end", "probe", "gzpd_step_end",
     r"gzpd_step_end: calls getpid, which the objects do not hold"),
    ("helper", "a loop in an out-of-line helper gzpd_step_end calls", "probe", "gzpd_step_end",
     r"gzpd_step_end's OFF path: \d+ instructions \(at most \d+\), [1-9]\d* loop"),
    ("begin_loop", "the reviewers' loop in gzd_begin (2 M iterations on 1 call in 1024, before the mode test)",
     "real", "gzd_begin", r"gzd_begin: [1-9]\d* loop"),
    ("begin_syscall", "a system call in gzd_begin", "real", "gzd_begin", r"gzd_begin: a system call instruction"),
    ("on_loop", "a loop in gzd_on", "real", "gzd_on", r"gzd_on: [1-9]\d* loop"),
)


def offpath_neg(srcs, recs, out_recs, groups, cases, check):
    """Each planted case must fail the OFF-path check for its own reason."""
    for name, what, group, hook, why in NEG_CASES:
        if name not in cases:
            check(False, "offpath-neg: the case %s was given" % name)
            continue
        g = dict(groups)
        if group == "probe":
            g["model"] = [o for o in groups["model"] if "offpath_probe" not in os.path.basename(o)] + cases[name]
        else:
            g["real"] = cases[name]
        inner = Checks()
        print("---- %s" % what)
        offpath(srcs, recs, out_recs, g, inner, only={hook} if hook.startswith("gzpd") else {"gzd_begin"},
                quiet=True)
        check(any(re.search(why, f) for f in inner.failures),
              "offpath-neg: %s fails the OFF-path check, naming %s and the reason" % (what, hook))


def main():
    if len(sys.argv) < 4 or sys.argv[1] not in ("coverage", "selftest", "offpath", "offpath-neg"):
        print(__doc__)
        return 2
    mode, src = sys.argv[1], sys.argv[2]
    args = [a for arg in sys.argv[3:] for a in arg.split(";") if a]  # CMake's object lists
    check = Checks()
    if not shutil.which("nm") or (mode.startswith("offpath") and not shutil.which("objdump")):
        check(False, "nm and objdump (binutils) are on the path")
        return check.result("diag_hooks " + mode, "-")
    srcs = read_sources(src)
    if mode.startswith("offpath"):
        if "--out-lib" not in args:
            print(__doc__)
            return 2
        i = args.index("--out-lib")
        out_lib, args = args[i + 1], args[:i] + args[i + 2:]
        parts, cur = [[]], None
        for a in args:
            if a == "--":
                parts.append([])
            else:
                parts[-1].append(a)
        if len(parts) < 4:
            print(__doc__)
            return 2
        recs, out_recs = nm_records(parts[0]), nm_records([out_lib])
        groups = {"model": parts[1], "real": parts[2], "out": parts[3]}
        if mode == "offpath":
            offpath(srcs, recs, out_recs, groups, check)
            return check.result("diag_hooks offpath", "-")
        cases = {p[0]: p[1:] for p in parts[4:] if p}
        offpath_neg(srcs, recs, out_recs, groups, cases, check)
        return check.result("diag_hooks offpath-neg", "-")
    release = None
    if "--release" in args:
        i = args.index("--release")
        release = {s for o, t, s in nm_records([args[i + 1]]) if t == "T"}
        args = args[:i] + args[i + 2:]
    recs = nm_records(args)
    if mode == "selftest":
        selftest(srcs, recs, release if release is not None else set(), check)
        return check.result("diag_hooks selftest", "-")
    table, fails = coverage(srcs, recs, release)
    kinds = {}
    for name, kind, how in table:
        kinds[kind] = kinds.get(kind, 0) + 1
        print("%-30s %-9s %s" % (name, kind, how))
    check(len(table) >= 60, "the surface enumerated: %d hooks (%s)" % (
        len(table), ", ".join("%d %s" % (v, k) for k, v in sorted(kinds.items()))))
    check(kinds.get("inline", 0) >= 5 and kinds.get("forwarder", 0) >= 9 and kinds.get("macro", 0) >= 1,
          "each kind found: inline step hooks, forwarders, macros")
    for f in fails:
        check(False, f)
    check(not fails, "every hook of the surface opens the guard's scope (or is the API, called from it alone)")
    return check.result("diag_hooks coverage", "-")


if __name__ == "__main__":
    sys.exit(main())
