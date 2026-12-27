#!/usr/bin/env python3
"""No silent new types (spec/diagnostics.md 6.4, DG-R13, DG-T16).

    python3 -I tools/check-diag-coverage.py SOURCE_ROOT [--strict]
    python3 -I tools/check-diag-coverage.py SOURCE_ROOT --self-test

1. Every value of the core's enumerations the trace names (GZ_EVENT_*,
   GZ_ACTION_*, gz_chain_kind_t, gz_status_t) has its name in the matching
   list of program/diag_types.c (GZD_E_EVENT, GZD_E_ACTION, GZD_E_CHAIN_KIND,
   GZD_E_STATUS) at the index equal to its C value, and the lists name
   nothing else (index 0 may hold the list's own placeholder: "start" for
   events, "none" for actions and chain kinds). Both ways.
2. Every function-pointer field of the port tables the core or the storage
   layer calls (gz_random_port_t, gz_clock_port_t, gz_key_port_t,
   gz_node_crypto_t, gz_tree_crypto_t, gz_wallet_port_t, gz_storage_reader_t,
   gz_sc_os_t, gz_journal_os_t) is in PORTS below with the boundary that
   traces it. A field missing from PORTS fails; an entry of PORTS naming a
   field that no longer exists fails. An entry marked "traced" names its
   wrapper, which must be defined in the named file and make a trace entry
   (a gzpd_ or gzd_ call, or a write to the step counters of gzpd_current
   or ->dg.); an
   entry marked "null" must be assigned NULL there. Entries marked
   "pending" are boundaries of 5.2 not yet wrapped: listed as warnings, and
   failures with --strict.
--self-test plants a new GZ_ACTION_* enumerator, a new port function field
and a stale mapping in a copy of the headers, and expects each to fail; the
real tree must pass.
"""
import os
import re
import shutil
import sys
import tempfile

CORE = "core/gazpacho/include/gazpacho/"
ENUMS = [
    # (header, enum typedef name, enumerator prefix, diag_types list, placeholder at 0)
    (CORE + "event.h", "gz_event_kind_t", "GZ_EVENT_", "GZD_E_EVENT", "start"),
    (CORE + "action.h", "gz_action_kind_t", "GZ_ACTION_", "GZD_E_ACTION", "none"),
    (CORE + "event.h", "gz_chain_kind_t", "GZ_CHAIN_", "GZD_E_CHAIN_KIND", "none"),
    (CORE + "types.h", "gz_status_t", "GZ_", "GZD_E_STATUS", None),
]
TABLES = [
    (CORE + "ports.h", "gz_random_port_t"),
    (CORE + "ports.h", "gz_clock_port_t"),
    (CORE + "ports.h", "gz_key_port_t"),
    (CORE + "node.h", "gz_node_crypto_t"),
    ("core/tree/include/gazpacho/tree.h", "gz_tree_crypto_t"),
    ("core/funding/include/gazpacho/funding.h", "gz_wallet_port_t"),
    (CORE + "ports.h", "gz_storage_reader_t"),
    ("ports/storage/crypto/include/gz_storage_files.h", "gz_sc_os_t"),
    ("ports/storage/journal.h", "gz_journal_os_t"),
]
EX = "program/executor.c"
# (table, field) -> (boundary, status, file, wrapper)
PORTS = {
    ("gz_random_port_t", "fill"): ("B5", "traced", EX, "port_random"),
    ("gz_clock_port_t", "now_ms"): ("B6", "traced", EX, "port_clock"),
    ("gz_clock_port_t", "mono_ms"): ("B6", "traced", EX, "port_mono"),
    ("gz_key_port_t", "pub"): ("B7", "traced", EX, "port_pub"),
    ("gz_key_port_t", "secret"): ("B7", "traced", EX, "port_secret"),
    ("gz_key_port_t", "host_pub"): ("B7", "traced", EX, "port_host_pub"),
    ("gz_key_port_t", "host_secret"): ("B7", "traced", EX, "port_host_secret"),
    ("gz_key_port_t", "epoch_ok"): ("B7", "null", EX, "cfg.keys.epoch_ok"),
    ("gz_node_crypto_t", "verify"): ("B8", "traced", EX, "port_verify"),
    ("gz_node_crypto_t", "point_ok"): ("B8", "traced", EX, "port_point_ok"),
    ("gz_node_crypto_t", "sign"): ("B8", "traced", EX, "port_sign"),
    ("gz_node_crypto_t", "sign_env"): ("B8", "traced", EX, "port_sign_env"),
    ("gz_node_crypto_t", "forget"): ("B8", "traced", EX, "port_forget"),
    ("gz_tree_crypto_t", "point_valid"): ("B9", "traced", "program/diag_exec.c", "t_point_valid"),
    ("gz_tree_crypto_t", "verify"): ("B9", "traced", "program/diag_exec.c", "t_verify"),
    ("gz_tree_crypto_t", "agg_tweak"): ("B9", "traced", "program/diag_exec.c", "t_agg_tweak"),
    ("gz_storage_reader_t", "next"): ("B12", "traced", EX, "rd_next"),
    ("gz_storage_reader_t", "rewind"): ("B12", "traced", EX, "rd_rewind"),
}
for _f in ("plan", "sign_plan", "adopt", "release", "spend_back", "can_plan", "note_tx", "adopt_plan", "forget"):
    PORTS[("gz_wallet_port_t", _f)] = ("B11", "traced", "program/diag_wallet.c", "w_" + _f)
for _f in ("open", "write", "read", "fsync", "ftruncate", "close", "rename", "unlink"):
    PORTS[("gz_sc_os_t", _f)] = ("B18", "traced", "program/store_unlock.c", "s_" + _f)
for _f in ("open", "close", "pread", "pwrite", "sync", "sync_dir", "truncate", "size", "lock", "link", "rename",
           "unlink", "pread_device", "random"):
    PORTS[("gz_journal_os_t", _f)] = ("B18", "traced", "program/store_journal.c", "o_" + _f)


def read(root, rel):
    with open(os.path.join(root, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def typedef_body(text, kind, name):
    """The body of `typedef KIND [tag] { ... } NAME;`, found from its closing brace back."""
    text = strip_comments(text)
    m = re.search(r"\}\s*" + re.escape(name) + r"\s*;", text)
    if not m:
        return None
    depth, i = 0, m.start()
    while i >= 0:
        if text[i] == "}":
            depth += 1
        elif text[i] == "{":
            depth -= 1
            if depth == 0:
                break
        i -= 1
    if i < 0 or not re.search(r"typedef\s+" + kind + r"\s*\w*\s*$", text[:i]):
        return None
    return text[i + 1:m.start()]


def enum_values(text, name):
    body = typedef_body(text, "enum", name)
    if body is None:
        return None
    out, v = [], -1
    for item in body.split(","):
        item = item.strip()
        if not item:
            continue
        mm = re.match(r"([A-Za-z_]\w*)\s*(?:=\s*(\w+))?$", item)
        if not mm:
            return None
        v = int(mm.group(2), 0) if mm.group(2) else v + 1
        out.append((mm.group(1), v))
    return out


def struct_fields(text, name):
    body = typedef_body(text, "struct", name)
    if body is None:
        return None
    return re.findall(r"\(\s*\*\s*([A-Za-z_]\w*)\s*\)\s*\(", body)


def string_list(text, name):
    m = re.search(r"\b" + re.escape(name) + r"\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;", strip_comments(text), re.S)
    if not m:
        return None
    return re.findall(r'"([^"]*)"', m.group(1))


def enum_name(c, prefix):
    if prefix == "GZ_" and c.startswith("GZ_ERR_"):
        return c[len("GZ_ERR_"):].lower()
    return c[len(prefix):].lower()


def function_body(text, fname):
    m = re.search(r"^[A-Za-z_][\w \t\*]*\b" + re.escape(fname) + r"\s*\([^;{]*\)\s*\{", text, re.M)
    if not m:
        return None
    depth, i = 0, m.end() - 1
    while i < len(text):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[m.end():i]
        i += 1
    return None


def check(root, strict=False, quiet=False):
    errors, warnings = [], []
    try:
        types_c = read(root, "program/diag_types.c")
    except OSError as e:
        return ["cannot read program/diag_types.c: %s" % e], []
    for hdr, ename, prefix, lname, ph in ENUMS:
        vals = enum_values(read(root, hdr), ename)
        lst = string_list(types_c, lname)
        if vals is None:
            errors.append("%s: enum %s not found" % (hdr, ename))
            continue
        if lst is None:
            errors.append("program/diag_types.c: list %s not found" % lname)
            continue
        want = {}
        for c, v in vals:
            want[v] = enum_name(c, prefix)
            if v >= len(lst) or lst[v] != want[v]:
                errors.append("%s = %d has no mapping: %s[%d] should be \"%s\" (it is %s)" %
                              (c, v, lname, v, want[v], '"%s"' % lst[v] if v < len(lst) else "missing"))
        for i, n in enumerate(lst):
            if i in want:
                continue
            if i == 0 and ph is not None and n == ph:
                continue
            errors.append("%s[%d] = \"%s\" names no value of %s" % (lname, i, n, ename))
    present = set()
    for hdr, tname in TABLES:
        fields = struct_fields(read(root, hdr), tname)
        if fields is None:
            errors.append("%s: struct %s not found" % (hdr, tname))
            continue
        for f in fields:
            present.add((tname, f))
            if (tname, f) not in PORTS:
                errors.append("%s.%s (%s) has no trace mapping: add it to PORTS with its boundary and wrapper" %
                              (tname, f, hdr))
    tables = {t for _, t in TABLES}
    for (tname, f), (b, status, rel, wrapper) in sorted(PORTS.items()):
        if tname in tables and (tname, f) not in present:
            errors.append("PORTS names %s.%s, which no longer exists" % (tname, f))
            continue
        try:
            src = read(root, rel)
        except OSError:
            errors.append("%s.%s: %s not found" % (tname, f, rel))
            continue
        if status == "traced":
            body = function_body(strip_comments(src), wrapper)
            if body is None:
                errors.append("%s.%s (%s): wrapper %s not defined in %s" % (tname, f, b, wrapper, rel))
            elif not re.search(r"\bgzp?d_\w+\s*\(|\bgzpf_op\s*\(|\b(?:S_)?TRACE\s*\(|(?:->|\.)dg\.\w+\s*(?:\+\+|=[^=])|\bd->\w+(?:\+\+|\s*=[^=])", body):
                errors.append("%s.%s (%s): wrapper %s makes no trace entry" % (tname, f, b, wrapper))
        elif status == "null":
            if not re.search(re.escape(wrapper) + r"\s*=\s*NULL\s*;", strip_comments(src)):
                errors.append("%s.%s (%s): mapped as unset, but %s is not assigned NULL in %s" %
                              (tname, f, b, wrapper, rel))
        else:
            if wrapper not in src:
                errors.append("%s.%s (%s): %s not found in %s" % (tname, f, b, wrapper, rel))
            (errors if strict else warnings).append("%s.%s: boundary %s not yet wrapped (%s)" % (tname, f, b, rel))
    return errors, warnings


def report(errors, warnings):
    for w in warnings:
        print("pending: " + w)
    for e in errors:
        print("FAIL: " + e)
    return 1 if errors else 0


def self_test(root):
    ok = True
    e, _ = check(root)
    if e:
        print("self-test: the real tree does not pass:")
        report(e, [])
        ok = False
    files = sorted({h for h, *_ in ENUMS} | {h for h, _ in TABLES} | {"program/diag_types.c", EX,
                                                                        "program/wport.c", "program/store_unlock.c",
                                                                        "program/store_journal.c"})

    def copy():
        d = tempfile.mkdtemp(prefix="gz-diagcov-")
        for rel in files:
            os.makedirs(os.path.dirname(os.path.join(d, rel)), exist_ok=True)
            shutil.copy(os.path.join(root, rel), os.path.join(d, rel))
        return d

    def plant(rel, old, new, what, expect):
        nonlocal ok
        d = copy()
        try:
            p = os.path.join(d, rel)
            s = open(p).read()
            if old not in s:
                print("self-test: cannot plant %s" % what)
                ok = False
                return
            open(p, "w").write(s.replace(old, new, 1))
            e, _ = check(d)
            hit = [x for x in e if expect in x]
            if not hit:
                print("self-test: a planted %s was not caught (%s)" % (what, "; ".join(e) or "no failure"))
                ok = False
            else:
                print("self-test: planted %s caught: %s" % (what, hit[0]))
        finally:
            shutil.rmtree(d)

    plant(CORE + "action.h", "GZ_ACTION_BROADCAST_PACKAGE", "GZ_ACTION_BROADCAST_PACKAGE,\n    GZ_ACTION_PLANTED",
          "GZ_ACTION_* enumerator", "GZ_ACTION_PLANTED = 15 has no mapping")
    plant(CORE + "ports.h", "int (*epoch_ok)(void *ctx, uint32_t epoch);",
          "int (*epoch_ok)(void *ctx, uint32_t epoch);\n    int (*planted)(void *ctx);", "port function field", "gz_key_port_t.planted")
    plant("ports/storage/journal.h", "(*pread_device)", "(*pread_device_gone)", "stale port mapping", "gz_journal_os_t.pread_device, which no longer exists")
    plant(CORE + "event.h", "GZ_CHAIN_WATCH_PENDING", "GZ_CHAIN_WATCH_PENDING,\n    GZ_CHAIN_PLANTED",
          "chain kind", "GZ_CHAIN_PLANTED")
    plant("program/diag_types.c", '"broadcast_package", NULL', '"broadcast_package", "planted", NULL',
          "stale list name", '"planted" names no value')
    plant(EX, "gzpd_random(gzpd_current, purpose", "(void)(gzpd_current, purpose", "wrapper making no entry", "port_random makes no trace entry")
    print("self-test: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith("-"):
        print(__doc__)
        return 2
    root = os.path.abspath(args[0])
    if "--self-test" in args:
        return self_test(root)
    e, w = check(root, strict="--strict" in args)
    rc = report(e, w)
    print("check-diag-coverage: %s (%d pending)" % ("FAIL" if rc else "PASS", len(w)))
    return rc


if __name__ == "__main__":
    sys.exit(main())
