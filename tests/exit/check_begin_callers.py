#!/usr/bin/env python3
"""No caller begins a member's exit near its end date by going round the rule of gz_xe_begin (spec/exit.md 6.3 step 0).

usage: check_begin_callers.py [REPO]

gz_xe_begin refuses a begin within the path's length of E for every reason but the person's confirm, given as
GZ_XE_WHY_CONFIRMED. Three ways round it are closed here, each by an exact list, so a new one is a change of this file:
  CALLS      a call of gz_xe_begin outside core/exit/, by its reason: a new caller is refused near E until it is listed;
  CONFIRMED  a use of GZ_XE_WHY_CONFIRMED, by its statement;
  STARTS     the engine's own starts in core/exit/, which do not pass gz_xe_begin: at or above E for a member's payouts,
             the host's automatic start, the load.
Every run first checks the check: each fault of FAULTS, made in a copy of the text, must be found.
"""
import os
import re
import sys

DIRS = ("core", "program", "ports", "wallet", "signer", "sim", "fuzz", "tools")
ENGINE, SLOT, HEADER = "core/exit/exit_engine.c", "core/node/exitslot.c", "core/exit/include/gazpacho/exit_engine.h"
CALL = re.compile(r"\bgz_xe_begin\b\s*(\([^;{]*?,\s*out\s*,\s*&refused\s*\)|\S?[^;\n]*)")
CALLS = sorted([
    (SLOT, "(x, NULL, GZ_XE_WHY_GATE_FAILED, 0, out, &refused)"),
    (SLOT, "(x, NULL, GZ_XE_WHY_HOST_RECOVER, rate, out, &refused)"),
    (SLOT, "(x, NULL, why, 0, out, &refused)"),
    (SLOT, "(x, NULL, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED, 0, out, &refused)"),
])
CONFIRMED = sorted([
    (HEADER, "#define GZ_XE_WHY_CONFIRMED 0x80u"),
    (ENGINE, "#define PERSON_NOW (GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED)"),
    (ENGINE, "if ((reason & GZ_XE_WHY_CONFIRMED) && reason != PERSON_NOW) return GZ_ERR_ARGUMENT;"),
    (ENGINE, "return start(x, plan, reason & (uint8_t)~GZ_XE_WHY_CONFIRMED, rate, out);"),
    (SLOT, "if (why == GZ_XE_WHY_USER && !at_end && begun < x->plan.end_height) why |= GZ_XE_WHY_CONFIRMED;"),
    (SLOT, "if (!gz_xe_may_begin(x, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED)) return np_command_result(out, cmd, 409, \"already_exiting\");"),
    (SLOT, "if ((st = gz_xe_begin(x, NULL, GZ_XE_WHY_USER | GZ_XE_WHY_CONFIRMED, 0, out, &refused)) != GZ_OK) return st;"),
])
START = re.compile(r"(?<![\w>.])start\s*\(|(?:->|\.)started\s*=(?!=)")
STARTS = sorted([
    (ENGINE, "static gz_status_t start(gz_xe_t *x, const gz_xe_plan_t *plan, uint8_t reason, uint32_t rate, gz_action_list_t *out)"),
    (ENGINE, "return start(x, plan, reason & (uint8_t)~GZ_XE_WHY_CONFIRMED, rate, out);"),
    (ENGINE, "if (x->have_held && x->tip >= x->plan.end_height) return start(x, NULL, GZ_XE_WHY_PAYOUT, 0, out);"),
    (ENGINE, "if (!x->started) return start(x, NULL, GZ_XE_WHY_PAYOUT, 0, out);"),
    (ENGINE, "x->started = 1;"),
    (ENGINE, "static gz_status_t start(gz_xe_t *x, const gz_xe_plan_t *plan, uint8_t reason, uint32_t rate, gz_action_list_t *out);"),
    (ENGINE, "if (t->failed || (t->known && confs(x, t) >= 1)) return start(x, NULL, GZ_XE_WHY_HOST_AUTO, auto_rate(x), out);"),
    (ENGINE, "return start(x, NULL, GZ_XE_WHY_HOST_AUTO, auto_rate(x), out);"),
    (ENGINE, "if (ab != 0 && x->tip >= ab) return start(x, NULL, GZ_XE_WHY_HOST_AUTO, auto_rate(x), out);"),
    (ENGINE, "x->started = 1;"),
    (ENGINE, "x->started = 1;"),
    (ENGINE, "out->started = x->started;"),
])
BELOW_E = "if (x->tip < x->plan.end_height && (!x->started || waits_end(x))) return GZ_OK;"
FAULTS = [   # (file, text, its replacement): each must be found
    (SLOT, "/* ---- the factory object", "static void f(gz_xe_t *x, gz_action_list_t *out) { int r; (void)gz_xe_begin(x, NULL, 0x81, 0, out, &r); }\n/* ---- the factory object"),
    (SLOT, "gz_xe_begin(x, NULL, GZ_XE_WHY_GATE_FAILED, 0,", "gz_xe_begin(x, NULL, GZ_XE_WHY_USER | 0x80, 0,"),
    (SLOT, "GZ_XE_WHY_USER && !at_end && begun < x->plan.end_height) why |=", "GZ_XE_WHY_USER) why |="),
    (SLOT, "/* ---- the factory object", "static const void *g(void) { return (const void *)gz_xe_begin; }\n/* ---- the factory object"),
    (SLOT, "/* ---- the factory object", "static void h(gz_xe_t *x) { x->started = 1; }\n/* ---- the factory object"),
    (ENGINE, BELOW_E, "if (x->tip < x->plan.end_height && x->started && waits_end(x)) return GZ_OK;"),
    (ENGINE, "if (x->have_held && x->tip >= x->plan.end_height) return start(", "if (x->have_held) return start("),
]


def code(text):
    """`text` without comments, its line numbers kept."""
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)


def flat(s):
    return re.sub(r"\s+", " ", s).strip()


def lines(files, pattern, only=""):
    return sorted((n, flat(line)) for n, body in files.items() if n.startswith(only)
                  for line in body.split("\n") if pattern.search(line))


def differ(what, got, want):
    return ["%s: %s: not in the list of this check: %s" % (what, n, s) for n, s in got if got.count((n, s)) > want.count((n, s))] + \
           ["%s: %s: in the list of this check, not in the code: %s" % (what, n, s) for n, s in want if want.count((n, s)) > got.count((n, s))]


def findings(files):
    calls = sorted((n, flat(m.group(1))) for n, body in files.items() if not n.startswith("core/exit/")
                   for m in CALL.finditer(body))
    out = differ("a begin", calls, CALLS)
    out += differ("the person's confirm", lines(files, re.compile(r"\bGZ_XE_WHY_CONFIRMED\b")), CONFIRMED)
    out += differ("a start", lines(files, START, "core/exit/exit_engine.c"), STARTS)
    out += ["%s: sets an exit started: %s" % x for x in lines(files, re.compile(r"\bx->started\s*=(?!=)"), "core/node/")]
    if len(re.findall(re.escape(BELOW_E), files.get(ENGINE, ""))) != 1:
        out.append("%s: the solo walk's own start is not held to E" % ENGINE)
    return out


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    raw = {}
    for top in DIRS:
        for d, _, names in os.walk(os.path.join(root, top)):
            for n in names:
                if n.endswith((".c", ".h", ".cc", ".cpp", ".inc")):
                    with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                        raw[os.path.relpath(os.path.join(d, n), root).replace(os.sep, "/")] = f.read()
    files = {n: code(t) for n, t in raw.items() if "gz_xe_" in t or "GZ_XE_" in t}
    bad = findings(files) if files else ["no source file found"]
    for n, old, new in FAULTS if not bad else ():
        if raw[n].count(old) != 1:
            bad.append("%s: this check's own fault does not apply: %s" % (n, old))
        elif not findings(dict(files, **{n: code(raw[n].replace(old, new))})):
            bad.append("%s: this check does not see its own fault: %s" % (n, new))
    for b in bad:
        print(b)
    print("check_begin_callers: %s" % ("FAIL" if bad else "PASS"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
