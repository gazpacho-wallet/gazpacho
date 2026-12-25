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
function of its own. What is left of each hook is its OFF path. Each must be
straight-line (no cycle in its control flow, no repeated string instruction:
no loop), call nothing but another hook (never the trace's clock, gzpd_us:
a clock read with the mode off is OFF work the guard does not count; gzd_begin
only from a boundary hook, D-offcost-16) or,
in a forwarder, the port it wraps (an indirect call), and be at most
OFF_MAX instructions. The only exceptions are named in OFF_EXCEPT, each with
its reason and its own bound; one not met fails, and so does an exception that
names no hook of the surface (so the list cannot go stale).

offpath-neg: the OFF-path check's negative test: the probe compiled again
with work placed in gzpd_step_end, a CPU loop on one step in 64 (the
reviewer's case), straight-line computation on every step (about 2 % of a
step) and a clock read on every step; the check must fail on each, naming
gzpd_step_end.
"""
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks  # noqa: E402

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

# offpath: the OFF path's bound per hook, in instructions (x86-64, at -O2): a
# load and branch on the mode, a few stores. No loop, no call but a hook (and,
# in a forwarder, the wrapped port). Instruction counts are the compiler's, so
# the bounds are keyed by compiler and major version (OFF_COMPILERS): measured
# for CI's compilers, gcc 13 (ubuntu-24.04's) and clang 18 (configs.sh). The
# same table holds for both; a compiler whose figures differ gets its own rows
# in OFF_EXCEPT_BY_COMPILER. A build with any other compiler FAILS the check,
# saying which table to extend: a new compiler on CI is a change to what CI
# gates, made in a pull request of its own with the new compiler's measured
# bounds (docs/notes/ci.md), never a flaky failure after an image update.
OFF_MAX = 40
OFF_COMPILERS = {("gcc", 13), ("clang", 18)}
OFF_EXCEPT_BY_COMPILER = {}  # (compiler, major): {hook: (instructions, loops, calls)}, over OFF_EXCEPT
# The trace's clock: a hook, but no other hook's OFF path may call it (a clock
# read with the mode off: D-offcost-5); an exception that must names it in its
# OFF_EXCEPT calls.
CLOCK = {"gzpd_us"}
# gzd_begin, as the OFF-path objects leave it visible (diag.h: a call to this
# marker, then 0): a real OFF build calls gzd_begin (diag.c), which answers 0
# at its first load. A boundary hook may use it as its mode check (one call
# with the mode off, D-offcost-16); a forwarder or an inline hook may not: it
# checks gzd_on() inline first, so its OFF path makes no call but the port.
BEGIN = "gzd_offpath_begin"
# Hooks whose OFF path is more than that, by design, each with its reason and
# its own bounds: (instructions, loops, calls allowed besides hooks).
OFF_EXCEPT = {
    # B18: the file classes, kept from each open whatever the mode, so a mode
    # turned on later in the run names the files already open: per open,
    # never per step or per read and write.
    "gzpf_class_of": (240, 4, {"strcmp", "strncmp", "strrchr", "strlen", "memcmp", "bcmp"}),
    # B3, B13 (D-offcost-10): the held-action FIFO is kept with the mode off
    # (per submit, passed[] cleared and a pass over the step's list; per
    # action handed over, a search of it), so a mode turned on later in the
    # run attributes the actions still held. Bounded by GZPD_LIST_MAX.
    "gzpd_submit_begin": (24, 1, {"memset"}),
    "gzpd_submit_end": (60, 1, set()),
    "gzpd_carry": (70, 1, set()),
    # B18 (D-offcost-10): the append's file.summary, cleared per journal
    # append with the mode off, and scanned at its end (emit: a pass over the
    # GZPF__CALLS counts, all 0 with the mode off, before gzd_begin; clang
    # keeps emit out of line, gcc inlines it).
    "gzpf_summary_begin": (31, 2, {"memset", "memcpy", "emit"}),
    "gzpf_summary_end": (14, 1, {"emit"}),
    "gzpf_summary_hold": (54, 1, {"memcpy", "emit"}),
    "gzpf_summary_release": (16, 1, {"emit"}),
    # Called only with an entry open or act[] set (gzpd_step_end), never on
    # the OFF path; act[]'s clear is sized by act_n, 0 with the mode off.
    "gzpd_step_end_on": (74, 1, {"memset"}),
    # B19: a held API call's step looked up in a table of 64 (per API
    # answer, not per step).
    "gzpc_api_response": (36, 2, set()),
    # B16: before the mode is decided (the chain opens before the data
    # folder), requests are kept in the early buffer (review of PR 50, L1);
    # once decided off, a request is forwarded with no clock read.
    "t_request": (340, 6, {"gzpc_http_op", "dec32", "subject_of", "http_write", "memset", "memcpy", "strlen",
                           "strncmp", "pthread_mutex_lock",
                           "pthread_mutex_unlock", BEGIN}),
    "gzpc_early_end": (40, 2, {"pthread_mutex_lock", "pthread_mutex_unlock", "memset"}),
    # The same in the compiled-out build (GZD_HOOK_SCOPE): the trace's clock,
    # the executor's reset, the wrappers' set-up, and the diagnostics' own run
    # control (diag_prog.c: per loop, per request, per lock or unlock, once
    # per run), whose calls are taken only with the mode on.
    "gzpd_us": (20, 0, {"clock_gettime"}),
    # The mode decided at start, and the writer started only with it on.
    "gzpd_mode_resolve": (12, 0, {"gzp_diag_default_on"}),
    "writer_start": (34, 0, {"gzd_start"}),
    "gzpd_reset": (16, 0, {"memset"}),
    "gzpd_wallet_wrap": (90, 0, {"memset"}),
    "gzpd_program_tick": (36, 0, {"fflush", "gzd_stop", "puts", "printf"}),
    "gzpd_program_locked": (12, 0, {"gzd_new_segment", "gzpd_export_wipe_all"}),
    "gzpd_program_unlocked": (56, 0, {"gz_sc_diag_keypair", "gz_sc_salloc", "gz_sc_sfree", "gz_sc_vault_ids",
                                      "gzd_set_key", "memset"}),
    "gzpd_program_set": (100, 0, {"fflush", "gzd_set_key", "gzd_stop", "gzd_start", "printf", "puts"}),
    "gzpd_program_start": (120, 0, {"fflush", "gzp_diag_default_on", "gzd_start", "printf", "puts", "memcpy"}),
    "gzpd_program_stop": (24, 0, {"gzd_stop", "gzpd_export_wipe_all", "fflush", "printf"}),
}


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
def disassembly(objs):
    """{(object, function): [(address, mnemonic, operands)]} of the objects' text."""
    funcs = {}
    for o in objs:
        out = subprocess.run(["objdump", "-d", "-r", "--no-show-raw-insn", "-M", "att", o], capture_output=True,
                             text=True, check=True).stdout
        cur = None
        for line in out.splitlines():
            m = re.match(r"^[0-9a-f]+ <([^>]+)>:$", line)
            if m:
                cur = (os.path.basename(o), m.group(1))
                funcs[cur] = []
                continue
            if cur is None:
                continue
            m = re.match(r"^\s+([0-9a-f]+):\s+R_\w+\s+(\S+)$", line)
            if m:
                if funcs[cur]:
                    a, mn, ops = funcs[cur][-1]
                    funcs[cur][-1] = (a, mn, ops + " <reloc " + m.group(2) + ">")
                continue
            m = re.match(r"^\s+([0-9a-f]+):\s+(\S+)\s*(.*)$", line)
            if m:
                funcs[cur].append((int(m.group(1), 16), m.group(2), m.group(3)))
    return funcs


def off_path(insns):
    """(instructions, cycles, calls) of one function's code: its control-flow
    graph from the entry (fall-through, jump targets; nothing after a return
    or an indirect jump), its cycles counted as back edges of a depth-first
    walk, a repeated string instruction (rep stos, rep movs: a loop in one
    instruction) counted as one more; calls named by their relocation, '*'
    for an indirect call or tail jump."""
    calls, at = set(), {}
    for i, (a, _, _) in enumerate(insns):
        at[a] = i
    succ, reps = [], 0
    for i, (a, mn, ops) in enumerate(insns):
        nxt = [i + 1] if i + 1 < len(insns) else []
        target = re.match(r"([0-9a-f]+) <", ops)
        indirect = ops.startswith("*")
        if mn.startswith("call"):
            r = re.search(r"<reloc ([\w.@]+?)(?:[-+]0x[0-9a-f]+)?>", ops)
            local = re.match(r"[0-9a-f]+ <([\w.]+?)(?:\+0x[0-9a-f]+)?>", ops)  # a static function of the same file
            calls.add("*" if indirect else (r.group(1).split("@")[0] if r else
                                            local.group(1).split(".")[0] if local else "?"))
            succ.append(nxt)
        elif mn.startswith("jmp"):
            if indirect:
                calls.add("*")
                succ.append([])
            elif "<reloc" in ops:  # a tail call to another function
                r = re.search(r"<reloc ([\w.@]+?)(?:[-+]0x[0-9a-f]+)?>", ops)
                calls.add(r.group(1).split("@")[0] if r else "?")
                succ.append([])
            elif target and int(target.group(1), 16) not in at:  # a tail call to a static function of the file
                local = re.match(r"[0-9a-f]+ <([\w.]+?)(?:\+0x[0-9a-f]+)?>", ops)
                calls.add(local.group(1).split(".")[0] if local else "?")
                succ.append([])
            else:
                succ.append([at[int(target.group(1), 16)]] if target and int(target.group(1), 16) in at else [])
        elif mn.startswith("j") or mn.startswith("loop"):
            t = [at[int(target.group(1), 16)]] if target and int(target.group(1), 16) in at else []
            succ.append(nxt + t)
        elif mn.startswith(("ret", "ud2", "hlt")):
            succ.append([])
        else:
            if mn.startswith("rep") or mn.startswith("repz") or mn.startswith("repnz"):
                reps += 1
            succ.append(nxt)
    color, back, stack = [0] * len(insns), 0, [(0, 0)] if insns else []
    if insns:
        color[0] = 1
    while stack:
        i, k = stack.pop()
        if k < len(succ[i]):
            stack.append((i, k + 1))
            j = succ[i][k]
            if color[j] == 1:
                back += 1
            elif color[j] == 0:
                color[j] = 1
                stack.append((j, 0))
        else:
            color[i] = 2
    reached = [i for i in range(len(insns)) if color[i]]
    n = sum(1 for i in reached if insns[i][1] not in ("nop", "nopw", "nopl", "xchg", "endbr64", "data16", "cs"))
    return n, back + reps, calls


def compiler_of(objs):
    """(name, major) of the compiler that made the objects, from their .comment section, or None."""
    for o in objs:
        r = subprocess.run(["objdump", "-s", "-j", ".comment", o], stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL, text=True)
        text = "".join(re.findall(r"^ [0-9a-f]+ (?:[0-9a-f]+ +){1,4}(.*)$", r.stdout, re.M)) if r.returncode == 0 else ""
        dump = re.sub(r"\s+", "", text)
        m = re.search(r"clangversion(\d+)\.", dump)
        if m:
            return ("clang", int(m.group(1)))
        m = re.search(r"GCC:\(.*?\)(\d+)\.", dump)
        if m:
            return ("gcc", int(m.group(1)))
    return None


def offpath(srcs, recs, objs, check, only=None):
    cc = compiler_of(objs)
    known = cc in OFF_COMPILERS
    print("offpath: the objects were compiled by %s; bounds measured for %s" % (
        "%s %d" % cc if cc else "an unrecognised compiler",
        ", ".join("%s %d" % c for c in sorted(OFF_COMPILERS))))
    if only is None:
        check(known, "offpath: bounds for this build's compiler (%s): the OFF-path bounds in tests/program/"
              "diag_hooks.py are kept per compiler and major version; extend OFF_COMPILERS (and, where its figures "
              "differ, OFF_EXCEPT_BY_COMPILER) with this compiler's measured bounds, printed below, in a pull request "
              "of its own: a change to what CI gates (docs/notes/ci.md); never by raising another compiler's bound" %
              ("%s %d" % cc if cc else "unrecognised: no GCC or clang version in the objects' .comment"))
    table = dict(OFF_EXCEPT)
    table.update(OFF_EXCEPT_BY_COMPILER.get(cc, {}))
    hooks, _, _ = surface(srcs, recs)
    names = {h[0]: h[1] for h in hooks if h[1] not in ("macro", "callback") and not exempt(h[0])}
    # The diagnostics sources' internal hooks too (a scope at their first
    # statement, called only from other hooks): each checked, and a call to
    # one allowed.
    for f, text in srcs.items():
        if f.startswith("diag") and f.endswith(".c") and f not in API_FILES:
            for name, (_, _, body, *_) in functions(text).items():
                if name not in names and not exempt(name) and first_statement(body).startswith(SCOPES):
                    names[name] = "internal" + (" static" if functions(text)[name][0] else "")
    surface_names = set(names)  # a call to any hook is allowed, also when only some are read
    if only is not None:
        names = {k: v for k, v in names.items() if k in only}
    funcs = disassembly(objs)
    probe = {f: v for (o, f), v in funcs.items() if "offpath_probe" in o}
    other = {f: v for (o, f), v in funcs.items() if "offpath_probe" not in o}
    lines, used = [], set()
    for name in sorted(names):
        insns = probe.get(name) if names[name] == "inline" else other.get(name)
        if insns is None:  # a static function's local copy (name.isra.0 and the like)
            insns = next((v for f, v in other.items() if f.startswith(name + ".")), None)
        if insns is None and names[name] == "internal static":
            # Inlined into every caller: its code is read there.
            lines.append("%-28s %-9s inlined into its callers" % (name, "internal"))
            used.add(name)
            continue
        if insns is None:
            check(False, "offpath: %s (%s) not found in the OFF-path objects" % (name, names[name]))
            continue
        n, loops, calls = off_path(insns)
        allowed = (surface_names - CLOCK) | ({"*"} if names[name] == "forwarder" else set()) | (
            {BEGIN} if names[name] not in ("forwarder", "inline") else set())
        bound, extra, max_loops = OFF_MAX, set(), 0
        if name in table:
            bound, max_loops, extra = table[name][:3]
            used.add(name)
        bad_calls = sorted(c for c in calls if c not in allowed and c not in extra)
        ok = n <= bound and loops <= max_loops and not bad_calls
        lines.append("%-28s %-9s %3d instructions%s%s%s" % (name, names[name], n, ", %d loop(s)" % loops if loops else "",
                                                             ", calls " + " ".join(sorted(calls)) if calls else "",
                                                             "  [exception]" if name in OFF_EXCEPT else ""))
        check(ok, "offpath: %s's OFF path: %d instructions (at most %d), %d loop(s) (at most %d)%s" % (
            name, n, bound, loops, max_loops, "; calls " + ", ".join(bad_calls) if bad_calls else ""))
        if name in table and n <= OFF_MAX and not loops and not (calls - allowed):
            print("note: %s is within the plain bound with this compiler" % name)
    for name in sorted(set(table) - used) if only is None else ():
        check(False, "offpath: the exception %s names no hook of the surface: remove it" % name)
    print("\n".join(lines))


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
    if mode == "offpath-neg":
        i = args.index("--")
        j = args.index("--", i + 1)
        k = args.index("--", j + 1)
        recs = nm_records(args[:i])
        def over(f, what):  # "N what (at most M)" with N > M
            m = re.search(r"(\d+) %s \(at most (\d+)\)" % re.escape(what), f)
            return bool(m) and int(m.group(1)) > int(m.group(2))
        # Each must fail for its own reason (not for a call to gzpd_step_end_on,
        # which the plain OFF path makes and the check allows).
        for what, objs, why in (
                ("a CPU loop on one step in 64 (the reviewer's case)", args[i + 1:j], lambda f: over(f, "loop(s)")),
                ("straight-line work on every step (about 2 % of a step)", args[j + 1:k],
                 lambda f: over(f, "instructions")),
                ("a clock read on every step (gzpd_us)", args[k + 1:],
                 lambda f: re.search(r"; calls .*\bgzpd_us\b", f) is not None)):
            inner = Checks()
            offpath(srcs, recs, objs, inner, only={"gzpd_step_end"})
            check(any("gzpd_step_end" in f and why(f) for f in inner.failures),
                  "offpath-neg: %s in gzpd_step_end fails the OFF-path check, naming it and the reason" % what)
        return check.result("diag_hooks offpath-neg", "-")
    if mode == "offpath":
        i = args.index("--")
        offpath(srcs, nm_records(args[:i]), args[i + 1:], check)
        return check.result("diag_hooks offpath", "-")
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
