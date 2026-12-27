#!/usr/bin/env python3
"""Generate the rule registry's C files from spec/rules.md (diag-explain.md 2.3).

Standard library only. Writes:
  core/gazpacho/include/gazpacho/rules.h   the numbers, the per-rule helpers
                                           (always return the constant wire
                                           reason; record only when the side
                                           list is set), the lookups, and the
                                           mapping lists of every decision code
  program/diag_rules.c                     names, verdicts and argument names
                                           and kinds, for the trace's writer
                                           and reader

  gen-rules.py            write both files
  gen-rules.py --check    exit 1 if either file differs from what would be written
  gen-rules.py --stdout   print rules.h
The registry is parsed by parse_registry(), shared with check-rules.py.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULES_MD = os.path.join(ROOT, "spec", "rules.md")
OUT_H = os.path.join(ROOT, "core", "gazpacho", "include", "gazpacho", "rules.h")
OUT_IDS = os.path.join(ROOT, "core", "gazpacho", "include", "gazpacho", "rules_ids.h")
OUT_C = os.path.join(ROOT, "program", "diag_rules.c")

VERDICTS = ["acted", "refused", "dropped", "ignored", "waited", "passed", "state"]
V_ENUM = {v: "GZ_V_" + v.upper() for v in VERDICTS}
ARG_KINDS = ["count", "sat", "msat", "height", "fee", "ms", "wall_ms", "enum"]
SUBJECT_KINDS = {"txid": "GZ_X_SUBJECT_TXID", "outpoint": "GZ_X_SUBJECT_OUTPOINT"}
SCOPE_KINDS = {"none": "GZ_X_SCOPE_NONE", "lobby": "GZ_X_SCOPE_LOBBY", "factory": "GZ_X_SCOPE_FACTORY",
               "channel": "GZ_X_SCOPE_CHANNEL"}
NAME_RE = re.compile(r"^[a-z][a-z0-9]*\.[a-z0-9_]+$")
CODE_RE = re.compile(r"^([a-z][a-z0-9_]*):([A-Z][A-Z0-9_]*)$")
ARG_RE = re.compile(r"^([a-z][a-z0-9_]*):([a-z_]+)$")
COLUMNS = ["No.", "Name", "Side", "Spec", "Verdicts", "Wire", "Args", "Gate", "Code", "Reach", "Since", "Retired"]
ENGINE_COLUMNS = ["Engine", "Area", "Scope", "From", "To", "Explained"]
PROFILE_COLUMNS = ["Gate", "Profile", "Value", "Spec"]
GATE_RE = re.compile(r"^([a-z][a-z0-9]*\.[a-z0-9_]+)(?:\s*\(([a-z0-9_, ]+)\))?$")
PROFILE_RE = re.compile(r"^[a-z][a-z0-9_]*$")


class RegistryError(Exception):
    pass


class Engines(dict):
    """The engines table, name -> dict; `.profiles` is the gate-profiles
    table, gate name -> {profile name: value}."""
    profiles = None


def _cells(line):
    line = line.strip()
    if not (line.startswith("|") and line.endswith("|")):
        return None
    return [c.strip() for c in line[1:-1].split("|")]


def _plain(cell):
    cell = cell.strip()
    if cell in ("—", "-", ""):
        return ""
    return cell.replace("`", "").strip()


def parse_registry(text):
    """Return (engines, rows). engines: name -> dict; rows: list of dicts in file order.
    engines.profiles: the gate-profiles table, gate name -> {profile name: value}."""
    engines, rows, profiles = Engines(), [], {}
    header = None
    for n, line in enumerate(text.splitlines(), 1):
        cells = _cells(line)
        if cells is None:
            header = None
            continue
        if header is None:
            header = cells
            if "No." in header and header != COLUMNS:
                raise RegistryError("line %d: a rule table's header must be %r" % (n, COLUMNS))
            continue
        if header not in (COLUMNS, ENGINE_COLUMNS, PROFILE_COLUMNS):
            continue  # another table (the column list)
        if all(set(c) <= set("-: ") for c in cells):
            continue
        if len(cells) != len(header):
            raise RegistryError("line %d: %d cells, header has %d" % (n, len(cells), len(header)))
        if header == PROFILE_COLUMNS:
            g = dict(zip(header, cells))
            gate, prof = _plain(g["Gate"]), _plain(g["Profile"])
            if not NAME_RE.match(gate) or not PROFILE_RE.match(prof):
                raise RegistryError("line %d: gate profile %r %r" % (n, gate, prof))
            try:
                val = int(_plain(g["Value"]))
            except ValueError:
                raise RegistryError("line %d: profile value %r" % (n, g["Value"]))
            if not 0 < val < 256:
                raise RegistryError("line %d: profile value %d (1 to 255)" % (n, val))
            if not _plain(g["Spec"]):
                raise RegistryError("line %d: a profile never lacks a source (Spec)" % n)
            ps = profiles.setdefault(gate, {})
            if prof in ps or val in ps.values():
                raise RegistryError("line %d: profile %s of %s twice" % (n, prof, gate))
            ps[prof] = val
            continue
        if header == ENGINE_COLUMNS:
            e = dict(zip(header, cells))
            name = _plain(e["Engine"])
            if name in engines:
                raise RegistryError("line %d: engine %s twice" % (n, name))
            scope = _plain(e["Scope"])
            if scope not in SCOPE_KINDS:
                raise RegistryError("line %d: scope %r" % (n, scope))
            engines[name] = {"name": name, "area": int(_plain(e["Area"]), 0), "scope": scope,
                             "from": int(_plain(e["From"])), "to": int(_plain(e["To"])),
                             "explained": _plain(e["Explained"]) == "yes", "line": n}
            continue
        r = dict(zip(header, cells))
        row = {"line": n}
        try:
            row["no"] = int(_plain(r["No."]))
        except ValueError:
            raise RegistryError("line %d: No. %r" % (n, r["No."]))
        row["name"] = _plain(r["Name"])
        if not NAME_RE.match(row["name"]):
            raise RegistryError("line %d: name %r" % (n, row["name"]))
        row["engine"] = row["name"].split(".")[0]
        row["side"] = _plain(r["Side"])
        if row["side"] not in ("member", "host", "both"):
            raise RegistryError("line %d: side %r" % (n, row["side"]))
        row["spec"] = _plain(r["Spec"])
        if not row["spec"]:
            raise RegistryError("line %d: a row never lacks a source (Spec)" % n)
        row["verdicts"] = [v.strip() for v in _plain(r["Verdicts"]).split(",") if v.strip()]
        if not row["verdicts"] or any(v not in VERDICTS for v in row["verdicts"]):
            raise RegistryError("line %d: verdicts %r" % (n, r["Verdicts"]))
        wire = _plain(r["Wire"])
        row["wire_text"] = wire
        if wire:
            m = re.match(r"^([a-z_]+) ([0-9]+)$", wire)
            if not m:
                raise RegistryError("line %d: wire %r (message and number)" % (n, wire))
            row["wire"] = int(m.group(2))
            if not 0 < row["wire"] < 65536:
                raise RegistryError("line %d: wire reason %d" % (n, row["wire"]))
        else:
            row["wire"] = 0
        row["args"], row["subject"] = [], ""
        for a in [x.strip() for x in _plain(r["Args"]).split(",") if x.strip()]:
            m = ARG_RE.match(a)
            if not m:
                raise RegistryError("line %d: argument %r" % (n, a))
            if m.group(1) == "subject":
                if m.group(2) not in SUBJECT_KINDS or row["subject"]:
                    raise RegistryError("line %d: subject %r" % (n, a))
                row["subject"] = m.group(2)
                continue
            if m.group(2) not in ARG_KINDS:
                raise RegistryError("line %d: argument kind %r (no bytes, keys, digests or text)" % (n, a))
            if m.group(1) in [x[0] for x in row["args"]] or m.group(1) in ("out", "scope", "item"):
                raise RegistryError("line %d: argument name %r" % (n, a))
            row["args"].append((m.group(1), m.group(2)))
        if len(row["args"]) > 4:
            raise RegistryError("line %d: more than four arguments" % n)
        if "passed" in row["verdicts"] and (not row["args"] or row["args"][0] != ("ran", "count")):
            raise RegistryError("line %d: a passed row's first argument is ran:count" % n)
        if "state" in row["verdicts"] and [a[0] for a in row["args"][:2]] != ["before", "after"]:
            raise RegistryError("line %d: a state row's first arguments are before, after" % n)
        row["gate"], row["profiles"] = "", []
        gcell = _plain(r["Gate"])
        if gcell:
            m = GATE_RE.match(gcell)
            if not m:
                raise RegistryError("line %d: gate %r (name, or name (profile, ...))" % (n, gcell))
            row["gate"] = m.group(1)
            if m.group(2) is not None:
                row["profiles"] = [x.strip() for x in m.group(2).split(",")]
                if not all(PROFILE_RE.match(x) for x in row["profiles"]) or \
                        len(set(row["profiles"])) != len(row["profiles"]):
                    raise RegistryError("line %d: gate profiles %r" % (n, gcell))
        row["codes"] = []
        for c in _plain(r["Code"]).split():
            m = CODE_RE.match(c)
            if not m:
                raise RegistryError("line %d: code %r (map:ENUMERATOR)" % (n, c))
            row["codes"].append((m.group(1), m.group(2)))
        row["reach"] = _plain(r["Reach"])
        row["since"] = _plain(r["Since"])
        row["retired"] = _plain(r["Retired"])
        rows.append(row)
    # Cross-row checks.
    seen_no, seen_name, seen_code = {}, {}, {}
    for row in rows:
        n = row["line"]
        if row["engine"] not in engines:
            raise RegistryError("line %d: engine %s not in the engines table" % (n, row["engine"]))
        e = engines[row["engine"]]
        if not e["from"] <= row["no"] <= e["to"]:
            raise RegistryError("line %d: %d outside %s's range %d-%d" % (n, row["no"], e["name"], e["from"], e["to"]))
        if row["no"] in seen_no:
            raise RegistryError("line %d: number %d reused (line %d)" % (n, row["no"], seen_no[row["no"]]))
        if row["name"] in seen_name:
            raise RegistryError("line %d: name %s twice" % (n, row["name"]))
        seen_no[row["no"]] = n
        seen_name[row["name"]] = n
        for code in row["codes"]:
            if code in seen_code:
                raise RegistryError("line %d: code %s:%s mapped twice" % (n, code[0], code[1]))
            seen_code[code] = n
        if not row["reach"] and not row["retired"]:
            raise RegistryError("line %d: %s has no reach (fail closed, 6.5)" % (n, row["name"]))
    by_name = {r["name"]: r for r in rows}
    for gate, ps in profiles.items():
        g = by_name.get(gate)
        if not g or "passed" not in g["verdicts"]:
            raise RegistryError("gate profiles: %s is not a passed row" % gate)
        if len(g["args"]) < 2 or g["args"][1] != ("profile", "enum"):
            raise RegistryError("line %d: a gate with profiles has profile:enum as its second argument" % g["line"])
    for row in rows:
        if row["gate"]:
            g = by_name.get(row["gate"])
            if not g or "passed" not in g["verdicts"]:
                raise RegistryError("line %d: gate %s is not a passed row" % (row["line"], row["gate"]))
            if row["verdicts"] == ["passed"] and row["gate"] == row["name"]:
                raise RegistryError("line %d: a gate is not its own member" % row["line"])
            ps = profiles.get(row["gate"])
            if ps is None and row["profiles"]:
                raise RegistryError("line %d: gate %s has no profiles" % (row["line"], row["gate"]))
            if ps is not None:
                for x in row["profiles"]:
                    if x not in ps:
                        raise RegistryError("line %d: %s is not a profile of %s" % (row["line"], x, row["gate"]))
                if not row["profiles"] and "acted" not in row["verdicts"]:
                    raise RegistryError("line %d: a check of %s names its profiles" % (row["line"], row["gate"]))
        elif row["profiles"]:
            raise RegistryError("line %d: profiles without a gate" % row["line"])
    engines.profiles = profiles
    return engines, rows


def load():
    with open(RULES_MD, encoding="utf-8") as f:
        return parse_registry(f.read())


def cname(name):
    return name.replace(".", "_").upper()


def gate_members(rows, gate, profile=None):
    """The rows a gate's `registered` count counts: refused or dropped rows naming
    it; for a gate with profiles, those naming `profile`."""
    return [r for r in rows if r["gate"] == gate and not r["retired"] and r["verdicts"] != ["acted"]
            and "acted" not in r["verdicts"] and (profile is None or profile in r["profiles"])]


def helper_list(row):
    """(function name, verdict) for each helper of a row: one per verdict other than acted."""
    vs = [v for v in row["verdicts"] if v != "acted"]
    base = "gz_x_" + row["name"].replace(".", "_")
    if len(vs) == 1:
        return [(base, vs[0])]
    return [(base + "_" + v, v) for v in vs]


def gen_header(engines, rows):
    o = []
    w = o.append
    w("/* GENERATED by tools/gen-rules.py from spec/rules.md. Do not edit: edit the")
    w(" * registry and run the generator; tools/check-rules.py fails on a difference.")
    w(" *")
    w(" * The rule registry (docs/notes/diag-explain.md 2): one number per rule,")
    w(" * permanent, never reused or renamed, and the lookups and decision-code")
    w(" * mappings. No dependency: the tree module includes it alone. The helpers")
    w(" * are rules.h. */")
    w("#ifndef GAZPACHO_RULES_IDS_H")
    w("#define GAZPACHO_RULES_IDS_H")
    w("")
    w("#include <stddef.h>")
    w("#include <stdint.h>")
    w("")
    w("typedef enum {")
    w("    GZ_RULE_NONE = 0,")
    for r in rows:
        w("    GZ_RULE_%s = %d,%s" % (cname(r["name"]), r["no"], " /* retired */" if r["retired"] else ""))
    w("} gz_rule_t;")
    w("")
    w("#define GZ_RULE_COUNT %du" % len(rows))
    w("")
    profiles = engines.profiles
    for e in engines.values():
        w("#define GZ_RULES_%s_FIRST %du" % (e["name"].upper(), e["from"]))
        w("#define GZ_RULES_%s_LAST %du" % (e["name"].upper(), e["to"]))
        w("#define GZ_RULES_%s_BYTES %du /* a bitset of the range, one bit per number */" % (
            e["name"].upper(), (e["to"] - e["from"]) // 8 + 1))
    w("")
    w("/* The profiles of gates that have them (spec/rules.md, gate profiles): the")
    w(" * value a gate's `passed` record carries as its second argument. */")
    for gate, ps in profiles.items():
        for prof, val in ps.items():
            w("#define GZ_RULE_PROFILE_%s_%s %du" % (cname(gate), prof.upper(), val))
    w("")
    w("/* 1 if `rule` is a registered number (retired ones included). */")
    w("static inline int gz_rule_known(uint16_t rule)")
    w("{")
    w("    switch (rule) {")
    for r in rows:
        w("    case %d:" % r["no"])
    w("        return 1;")
    w("    default:")
    w("        return 0;")
    w("    }")
    w("}")
    w("")

    def table_fn(ret, fname, doc, value, default="0"):
        w("/* %s */" % doc)
        w("static inline %s %s(uint16_t rule)" % (ret, fname))
        w("{")
        w("    switch (rule) {")
        groups = {}
        for r in rows:
            v = value(r)
            if v != default:
                groups.setdefault(v, []).append(r)
        for v, rs in groups.items():
            for r in rs:
                w("    case GZ_RULE_%s:" % cname(r["name"]))
            w("        return %s;" % v)
        w("    default:")
        w("        return %s;" % default)
        w("    }")
        w("}")
        w("")

    table_fn("uint16_t", "gz_rule_wire_reason", "The rule's wire reason (the Wire column), 0 for none.",
             lambda r: str(r["wire"]))
    table_fn("uint16_t", "gz_rule_area", "The deciding engine's journal area (the engines table).",
             lambda r: "0x%04xu" % engines[r["engine"]]["area"])
    table_fn("uint8_t", "gz_rule_verdicts", "The verdicts the rule may give: bit (1 << verdict).",
             lambda r: "0x%02xu" % sum(1 << (VERDICTS.index(v) + 1) for v in r["verdicts"]))
    table_fn("uint8_t", "gz_rule_scope_kind", "The kind of scope its records name (GZ_X_SCOPE_*: 1 lobby, 2 factory, 3 channel).",
             lambda r: str({"none": 0, "lobby": 1, "factory": 2, "channel": 3}[engines[r["engine"]]["scope"]]))
    table_fn("uint8_t", "gz_rule_n_args", "How many arguments the rule declares.", lambda r: str(len(r["args"])))
    by_name = {r["name"]: r for r in rows}
    table_fn("uint16_t", "gz_rule_gate", "For a check, the gate it belongs to; for an `acted` row, the gate that "
             "must have passed in the same step and scope (6.3 item 6). 0 for none.",
             lambda r: ("GZ_RULE_%s" % cname(r["gate"])) if r["gate"] else "0")
    table_fn("uint8_t", "gz_rule_is_gate", "1 for a gate (a `passed` row).",
             lambda r: "1" if "passed" in r["verdicts"] else "0")
    table_fn("uint8_t", "gz_rule_gate_n_profiles", "For a gate with profiles, how many (the gate-profiles table); "
             "its `passed` record's second argument names one. 0 otherwise.",
             lambda r: str(len(profiles.get(r["name"], {}))))
    gates = [r for r in rows if "passed" in r["verdicts"]]
    w("/* For a gate, the number of its checks registered for `profile` (2.2): `ran`")
    w(" * must equal it. A gate without profiles ignores `profile`. 0 for a rule that")
    w(" * is not a gate, and for a profile its gate does not have. */")
    w("static inline uint32_t gz_rule_gate_registered(uint16_t rule, uint8_t profile)")
    w("{")
    w("    switch (rule) {")
    for g in gates:
        w("    case GZ_RULE_%s:" % cname(g["name"]))
        ps = profiles.get(g["name"])
        if ps is None:
            w("        (void)profile;")
            w("        return %du;" % len(gate_members(rows, g["name"])))
            continue
        w("        switch (profile) {")
        for prof, val in ps.items():
            w("        case GZ_RULE_PROFILE_%s_%s:" % (cname(g["name"]), prof.upper()))
            w("            return %du;" % len(gate_members(rows, g["name"], prof)))
        w("        default:")
        w("            return 0;")
        w("        }")
    w("    default:")
    w("        return 0;")
    w("    }")
    w("}")
    w("")
    w("/* 1 if `rule` is one of the checks registered for `gate` under `profile`:")
    w(" * the set every pass of the gate must have run, rule by rule. */")
    w("static inline int gz_rule_gate_has(uint16_t gate, uint8_t profile, uint16_t rule)")
    w("{")
    w("    switch (gate) {")
    for g in gates:
        w("    case GZ_RULE_%s:" % cname(g["name"]))
        ps = profiles.get(g["name"])
        def members(lst, ind):
            if not lst:
                w(ind + "(void)rule;")
                w(ind + "return 0;")
                return
            w(ind + "switch (rule) {")
            for r in lst:
                w(ind + "case GZ_RULE_%s:" % cname(r["name"]))
            w(ind + "    return 1;")
            w(ind + "default:")
            w(ind + "    return 0;")
            w(ind + "}")
        if ps is None:
            w("        (void)profile;")
            members(gate_members(rows, g["name"]), "        ")
            continue
        w("        switch (profile) {")
        for prof, val in ps.items():
            w("        case GZ_RULE_PROFILE_%s_%s:" % (cname(g["name"]), prof.upper()))
            members(gate_members(rows, g["name"], prof), "            ")
        w("        default:")
        w("            return 0;")
        w("        }")
    w("    default:")
    w("        return 0;")
    w("    }")
    w("}")
    w("")
    w("/* Explained areas (6.3): the engines whose every decision point and action")
    w(" * is checked in test builds. */")
    ex = [e for e in engines.values() if e["explained"]]
    w("#define GZ_RULES_N_EXPLAINED %du" % len(ex))
    w("#define GZ_RULES_EXPLAINED_AREAS { %s }" % (", ".join("0x%04xu" % e["area"] for e in ex) or "0"))
    w("")
    # Mapping lists.
    maps = {}
    for r in rows:
        for m, code in r["codes"]:
            maps.setdefault(m, []).append((code, r))
    w("/* Decision codes to rules (6.1). Each engine expands its list into a")
    w(" * switch with every value and no default, so a new code without a row")
    w(" * fails the build:  switch (c) { GZ_RULES_MAP_CHK(GZ_RULES_CASE) }  */")
    w("#define GZ_RULES_CASE(code, rule) case code: return rule;")
    for m, lst in maps.items():
        w("#define GZ_RULES_MAP_%s(X) \\" % m.upper())
        for i, (code, r) in enumerate(lst):
            w("    X(%s, GZ_RULE_%s)%s" % (code, cname(r["name"]), " \\" if i + 1 < len(lst) else ""))
    w("")
    w("#endif")
    ids = "\n".join(o) + "\n"
    o.clear()
    w("/* GENERATED by tools/gen-rules.py from spec/rules.md. Do not edit: edit the")
    w(" * registry and run the generator; tools/check-rules.py fails on a difference.")
    w(" *")
    w(" * The per-rule helpers (docs/notes/diag-explain.md 4.1, 6.2). Each records its")
    w(" * explanation only while the side list is set, and ALWAYS returns the rule's")
    w(" * constant wire reason (0 for none), whatever the mode. A helper never returns")
    w(" * a verdict: the engine decides first, then calls it to label the decision")
    w(" * and to get the reason to send. The numbers and lookups are rules_ids.h. */")
    w("#ifndef GAZPACHO_RULES_H")
    w("#define GAZPACHO_RULES_H")
    w("")
    w('#include "gazpacho/action.h"')
    w('#include "gazpacho/explain.h"')
    w('#include "gazpacho/rules_ids.h"')
    w("")
    w("/* A refusal by a rule from a generated mapping (gz_rule_of_chk and the like):")
    w(" * the same as that rule's own helper, without arguments. */")
    w("static inline uint16_t gz_x_refused_by(gz_action_list_t *out, uint16_t rule, const uint8_t *scope, uint32_t item)")
    w("{")
    w("    if (out && out->explain)")
    w("        gz_x_record(out, rule, GZ_V_REFUSED, gz_rule_area(rule), gz_rule_scope_kind(rule), scope, item,")
    w("                    GZ_X_SUBJECT_NONE, NULL, 0, NULL);")
    w("    return gz_rule_wire_reason(rule);")
    w("}")
    w("")
    w("/* ---- the helpers ---- */")
    for r in rows:
        if r["retired"]:
            continue
        e = engines[r["engine"]]
        for fname, verdict in helper_list(r):
            params = ["gz_action_list_t *out", "const uint8_t *scope", "uint32_t item"]
            params += ["uint64_t %s" % a for a, _ in r["args"]]
            if r["subject"]:
                params.append("const gz_outpoint_t *subject")
            w("/* %s (%s): %s%s */" % (r["name"], verdict, r["spec"],
                                     ("; wire " + r["wire_text"]) if r["wire_text"] else ""))
            w("static inline uint16_t %s(%s)" % (fname, ", ".join(params)))
            w("{")
            if r["args"]:
                w("    if (out && out->explain) {")
                w("        const uint64_t a_[%d] = {%s};" % (len(r["args"]), ", ".join(a for a, _ in r["args"])))
                w("        gz_x_record(out, GZ_RULE_%s, %s, 0x%04xu, %s, scope, item, %s, %s, %d, a_);" % (
                    cname(r["name"]), V_ENUM[verdict], e["area"], SCOPE_KINDS[e["scope"]],
                    SUBJECT_KINDS.get(r["subject"], "GZ_X_SUBJECT_NONE"), "subject" if r["subject"] else "NULL",
                    len(r["args"])))
                w("    }")
            else:
                w("    if (out && out->explain)")
                w("        gz_x_record(out, GZ_RULE_%s, %s, 0x%04xu, %s, scope, item, %s, %s, 0, NULL);" % (
                    cname(r["name"]), V_ENUM[verdict], e["area"], SCOPE_KINDS[e["scope"]],
                    SUBJECT_KINDS.get(r["subject"], "GZ_X_SUBJECT_NONE"), "subject" if r["subject"] else "NULL"))
            w("    return %d;" % r["wire"])
            w("}")
            w("")
    w("#endif")
    return ids, "\n".join(o) + "\n"


def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def gen_program(engines, rows):
    o = []
    w = o.append
    w("/* SPDX-License-Identifier: MIT */")
    w("/* GENERATED by tools/gen-rules.py from spec/rules.md. Do not edit.")
    w(" * The rule registry's names, verdicts and argument names and kinds, for the")
    w(" * trace's writer and reader (diag-explain.md 2.3, 3.4: entries are validated")
    w(" * per (type, rule), never per type). */")
    w('#include "diag_rules.h"')
    w("")
    w("#include <stddef.h>")
    w("")
    w("const char *const gzd_verdict_names[GZD_VERDICT_N] = {")
    w('    "none", %s,' % ", ".join(cstr(v) for v in VERDICTS))
    w("};")
    w("")
    w("const char *const gzd_arg_kind_names[GZD_ARG_KIND_N] = {")
    w("    %s," % ", ".join(cstr(k) for k in ARG_KINDS))
    w("};")
    w("")
    w("const gzd_rule_t gzd_rules[] = {")
    for r in rows:
        mask = sum(1 << (VERDICTS.index(v) + 1) for v in r["verdicts"])
        names = [cstr(a) for a, _ in r["args"]] + ["NULL"] * (4 - len(r["args"]))
        kinds = [str(ARG_KINDS.index(k)) for _, k in r["args"]] + ["0"] * (4 - len(r["args"]))
        w("    {%d, %s, 0x%04xu, 0x%02xu, %d, %d, %d, {%s}, {%s}}," % (
            r["no"], cstr(r["name"]), engines[r["engine"]]["area"], mask, len(r["args"]),
            {"": 0, "txid": 1, "outpoint": 2}[r["subject"]], 1 if r["retired"] else 0,
            ", ".join(names), ", ".join(kinds)))
    w("};")
    w("")
    w("const size_t gzd_n_rules = sizeof gzd_rules / sizeof gzd_rules[0];")
    w("")
    w("const gzd_rule_t *gzd_rule_find(uint16_t no)")
    w("{")
    w("    size_t lo = 0, hi = gzd_n_rules;")
    w("    while (lo < hi) {")
    w("        size_t mid = lo + (hi - lo) / 2;")
    w("        if (gzd_rules[mid].no == no) return &gzd_rules[mid];")
    w("        if (gzd_rules[mid].no < no) lo = mid + 1;")
    w("        else hi = mid;")
    w("    }")
    w("    return NULL;")
    w("}")
    return "\n".join(o) + "\n"


def outputs():
    engines, rows = load()
    rows_sorted = sorted(rows, key=lambda r: r["no"])
    ids, helpers = gen_header(engines, rows)
    return {OUT_IDS: ids, OUT_H: helpers, OUT_C: gen_program(engines, rows_sorted)}


def main(argv):
    try:
        outs = outputs()
    except RegistryError as e:
        print("gen-rules: spec/rules.md: %s" % e, file=sys.stderr)
        return 2
    if "--stdout" in argv:
        sys.stdout.write(outs[OUT_IDS] + outs[OUT_H])
        return 0
    bad = 0
    for path, text in outs.items():
        old = open(path, encoding="utf-8").read() if os.path.exists(path) else None
        if "--check" in argv:
            if old != text:
                print("gen-rules: %s differs from spec/rules.md; run tools/gen-rules.py" % os.path.relpath(path, ROOT))
                bad = 1
        elif old != text:
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
