#!/usr/bin/env python3
"""One place per boundary (spec/diagnostics.md 6.2). Run by check-diag-hooks.sh.

    python3 -I tools/check-diag-hooks.py SOURCE_ROOT
    python3 -I tools/check-diag-hooks.py SOURCE_ROOT --self-test

Source-level, over the C files of program/, ports/, wallet/, signer/ and
tools/ (core/ defines the functions checked; tests/, fuzz/ and sim/ drive the
core directly), comments and string and character literals blanked first, as
check-signer-boundary.sh does. Fails if:

  H1  gz_node_handle is called anywhere but deliver(), gz_node_start anywhere
      but start_node(), gz_runner_submit anywhere but submit(),
      gz_runner_confirm anywhere but confirm_one(), each in program/executor.c
      (the enclosing function found by brace depth); the one exception is
      the journal library's own push mode (ports/storage/journal.c
      flush_once), which the program never uses: H4 requires every program
      open to set .pull = 1; and PENDING_H1, named uses not yet behind the
      boundary (each printed as pending-6.2 at every run; a listed use that
      is gone fails, so each line goes when its use does);
  H2  gzd_begin, gzd_end or gzp_diag_emit is called outside the boundary
      files (program/diag*.c, executor.c, net.c, pchain.c, store_journal.c,
      store_unlock.c, main.c, ports/api/*.c, ports/net/peers.c);
  H3  gz_journal_os_posix or gz_sc_os_posix is referenced outside
      ports/storage/**, program/store_journal.c, program/store_unlock.c and
      test files;
  H4  a gz_journal_open/_open_sealed/_import/_import_sealed/_mark_restored/
      _mark_restored_sealed call outside ports/storage and tests/journal
      passes NULL or 0 as its table (argument 3 of import and mark), or a
      gz_journal_config_t whose .os is not assigned earlier in the same
      function (open and open_sealed), or whose .pull is not set to 1 there
      (the journal's push mode confirms outside confirm_one());
  H5  ports/storage/journal.c falls back from a missing table to POSIX_OS
      (`if (!os)` or `->os ?` followed by POSIX_OS);
  H6  a function of the ports/net public API (gz_peers_*, gz_conn_* as
      declared in ports/net/peers.h and conn.h) is called outside ports/net,
      program/net.c, tools/gz-net, the tower's own binaries (program/tower:
      gz-tower and gz-tower-client, which the wallet program does not link)
      and tests; gz_peers_send_raw anywhere but
      gzp_net_test_raw() and DG-T1's planted bypass gzp_net_test_bypass()
      (program/net.c, test build only);
  H7  in ports/net/peers.c (B15b), q_msg( is called anywhere but q_own(),
      gz_peers_send() and gz_peers_send_raw(); q_own( anywhere but the five
      named sending sites (start_open, send_ping, on_message's pong,
      refuse, on_envelope's warning); or a case of on_message() makes no
      net.frame_own (OWN_IN) and does not pass the message to on_envelope.

Not yet checked here (6.2 asks for them; see the report of DG-6): the
port-table assignment rule and the gz_http_curl_create -> gz_esplora_create
rule.

--self-test plants one violation per rule in a copy of the files concerned
and expects each to be reported.
"""
import fnmatch
import os
import re
import shutil
import sys
import tempfile

SCAN_DIRS = ("program", "ports", "wallet", "signer", "tools")
CORE_CALLS = {
    "gz_node_handle": "deliver",
    "gz_node_start": "start_node",
    "gz_runner_submit": "submit",
    "gz_runner_confirm": "confirm_one",
}
DIAG_CALLS = ("gzd_begin", "gzd_end", "gzp_diag_emit")
DIAG_FILES = ("program/diag*.c", "program/executor.c", "program/net.c", "program/pchain.c",
              "program/store_journal.c", "program/store_unlock.c", "program/main.c", "ports/api/*.c",
              "ports/net/peers.c")
POSIX_TABLES = ("gz_journal_os_posix", "gz_sc_os_posix")
POSIX_OK = ("ports/storage/*", "program/store_journal.c", "program/store_unlock.c")
JOURNAL_TABLE_ARG = {"gz_journal_import": 2, "gz_journal_import_sealed": 2, "gz_journal_mark_restored": 2,
                     "gz_journal_mark_restored_sealed": 2}
JOURNAL_CFG = ("gz_journal_open", "gz_journal_open_sealed")
NET_OK = ("ports/net/*", "program/net.c", "tools/gz-net/*", "program/tower/*")
# H1 uses not yet behind the boundary (pending-6.2). The locked watcher (program/lwatch.c) runs the exit
# engines on a runner of its own while the wallet is locked; what it broadcasts and watches passes
# program/pchain.c's traced boundary, but its runner calls make no node.call entries yet.
PENDING_H1 = {
    ("program/lwatch.c", "x_submit", "gz_runner_submit"),
    ("program/lwatch.c", "x_submit", "gz_runner_confirm"),
}


def is_test(rel):
    parts = rel.split("/")
    base = parts[-1]
    return (parts[0] in ("tests", "fuzz", "sim") or "tests" in parts[:-1] or "fake" in parts[:-1]
            or base.startswith("test_") or base.endswith("_test.c"))


def blank(src):
    """Comments, strings and character literals to spaces; newlines kept; splices joined."""
    src = src.replace("\\\n", "  ")
    out, i, n = [], 0, len(src)
    while i < n:
        c = src[i]
        if src.startswith("/*", i):
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", src[i:j]))
            i = j
        elif src.startswith("//", i):
            j = src.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c in "\"'":
            # a digit separator (1'000) is not a literal
            if c == "'" and i > 0 and src[i - 1].isalnum() and i + 1 < n and src[i + 1].isalnum() and \
                    re.match(r"[0-9]", src[max(0, i - 1)]):
                out.append(c)
                i += 1
                continue
            j = i + 1
            while j < n and src[j] != c and src[j] != "\n":
                j += 2 if src[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(c + " " * (j - i - 2) + c if j - i >= 2 else src[i:j])
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def functions(text):
    """[(name, body_start, body_end)] for the top-level function bodies of blanked text."""
    out, depth, start, name = [], 0, 0, None
    for i, c in enumerate(text):
        if c == "{":
            if depth == 0:
                m = re.search(r"\b([A-Za-z_]\w*)\s*\((?:[^()]|\([^()]*\))*\)\s*$", text[max(0, i - 4000):i])
                name = m.group(1) if m and m.group(1) not in ("if", "for", "while", "switch") else None
                start = i
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                out.append((name, start, i))
            depth = max(depth, 0)
    return out


def enclosing(funcs, pos):
    for name, s, e in funcs:
        if s < pos < e:
            return name
    return None


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


def call_args(text, open_paren):
    """The top-level arguments of the call whose '(' is at open_paren."""
    depth, args, cur = 0, [], []
    for i in range(open_paren, len(text)):
        c = text[i]
        if c in "([{":
            depth += 1
            if depth == 1:
                continue
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                args.append("".join(cur).strip())
                return args
        elif c == "," and depth == 1:
            args.append("".join(cur).strip())
            cur = []
            continue
        cur.append(c)
    return None


def match_any(rel, pats):
    return any(fnmatch.fnmatch(rel, p) for p in pats)


def source_files(root):
    out = []
    for top in SCAN_DIRS:
        for dp, dn, fn in os.walk(os.path.join(root, top)):
            dn[:] = [d for d in dn if not d.startswith(".") and not d.startswith("build")]
            for f in fn:
                if f.endswith((".c", ".h")):
                    out.append(os.path.relpath(os.path.join(dp, f), root).replace(os.sep, "/"))
    return sorted(out)


def net_api(root):
    names = set()
    for h in ("ports/net/peers.h", "ports/net/conn.h"):
        try:
            t = blank(open(os.path.join(root, h), encoding="utf-8", errors="replace").read())
        except OSError:
            continue
        names |= set(re.findall(r"\b(gz_(?:peers|conn)_\w+)\s*\(", t))
    return names


def check(root):
    errors = []
    pending_seen = set()
    api = net_api(root)
    for rel in source_files(root):
        test = is_test(rel)
        try:
            text = blank(open(os.path.join(root, rel), encoding="utf-8", errors="replace").read())
        except OSError as e:
            errors.append("%s: %s" % (rel, e))
            continue
        funcs = functions(text)

        def calls(names):
            for m in re.finditer(r"\b(" + "|".join(map(re.escape, names)) + r")\s*\(", text):
                # a declaration or definition is not a call
                before = text[max(0, m.start() - 200):m.start()]
                if re.search(r"(?:\b[A-Za-z_]\w*[\s\*]+)$", before) and \
                        not re.search(r"(?:\breturn|=|\(|,|!|&&|\|\||\?|:)\s*$", before) and \
                        enclosing(funcs, m.start()) is None:
                    continue
                yield m

        # H1
        if not test:
            for m in calls(tuple(CORE_CALLS)):
                fn = enclosing(funcs, m.start())
                if rel == "ports/storage/journal.c" and fn == "flush_once" and m.group(1) == "gz_runner_confirm":
                    continue  # push mode only; H4 holds the program to pull mode
                if (rel, fn, m.group(1)) in PENDING_H1:
                    pending_seen.add((rel, fn, m.group(1)))
                    continue
                if not (rel == "program/executor.c" and fn == CORE_CALLS[m.group(1)]):
                    errors.append("H1 %s:%d: %s called in %s(); only program/executor.c %s() may" %
                                  (rel, line_of(text, m.start()), m.group(1), fn, CORE_CALLS[m.group(1)]))
        # H2
        if not test and not match_any(rel, DIAG_FILES):
            for m in calls(DIAG_CALLS):
                if enclosing(funcs, m.start()) is None:
                    continue
                errors.append("H2 %s:%d: %s outside the boundary files" % (rel, line_of(text, m.start()), m.group(1)))
        # H3
        if not test and not match_any(rel, POSIX_OK):
            for m in re.finditer(r"\b(" + "|".join(POSIX_TABLES) + r")\b", text):
                errors.append("H3 %s:%d: %s referenced outside the B18 tables" %
                              (rel, line_of(text, m.start()), m.group(1)))
        # H4
        if not rel.startswith("ports/storage/") and not rel.startswith("tests/journal/"):
            for m in re.finditer(r"\b(gz_journal_\w+)\s*\(", text):
                f = m.group(1)
                if f not in JOURNAL_TABLE_ARG and f not in JOURNAL_CFG:
                    continue
                fn_start = None
                for _, s, e in funcs:
                    if s < m.start() < e:
                        fn_start = s
                if fn_start is None:
                    continue
                args = call_args(text, m.end() - 1)
                ln = line_of(text, m.start())
                if args is None:
                    errors.append("H4 %s:%d: cannot read the arguments of %s" % (rel, ln, f))
                    continue
                if f in JOURNAL_TABLE_ARG:
                    k = JOURNAL_TABLE_ARG[f]
                    a = args[k] if k < len(args) else ""
                    if re.fullmatch(r"\(*\s*(?:\(\s*(?:const\s+)?\w+\s*\*\s*\)\s*)?(?:NULL|0|0L|0UL|nullptr)\s*\)*", a):
                        errors.append("H4 %s:%d: %s passes %s as its table" % (rel, ln, f, a))
                else:
                    a = args[1] if len(args) > 1 else ""
                    cm = re.fullmatch(r"&\s*(\w+)", a)
                    if not cm:
                        errors.append("H4 %s:%d: %s: the config %r is not a local whose .os can be seen" %
                                      (rel, ln, f, a))
                        continue
                    pre = text[fn_start:m.start()]
                    om = list(re.finditer(r"\b" + re.escape(cm.group(1)) + r"\s*\.\s*os\s*=(?!=)\s*([^;]*);", pre))
                    if not om:
                        errors.append("H4 %s:%d: %s: %s.os is not assigned before the call" %
                                      (rel, ln, f, cm.group(1)))
                    elif re.fullmatch(r"\s*(?:NULL|0)\s*", om[-1].group(1)):
                        errors.append("H4 %s:%d: %s: %s.os is NULL" % (rel, ln, f, cm.group(1)))
                    pm = list(re.finditer(r"\b" + re.escape(cm.group(1)) + r"\s*\.\s*pull\s*=(?!=)\s*([^;]*);", pre))
                    if not pm or pm[-1].group(1).strip() != "1":
                        errors.append("H4 %s:%d: %s: %s.pull is not set to 1 before the call (push mode)" %
                                      (rel, ln, f, cm.group(1)))
        # H5
        if rel == "ports/storage/journal.c":
            for m in re.finditer(r"if\s*\(\s*!\s*\w+(?:\s*->\s*os)?\s*\)[^;]*POSIX_OS|->\s*os\s*\?[^;]*POSIX_OS", text):
                errors.append("H5 %s:%d: falls back from a missing table to POSIX_OS" %
                              (rel, line_of(text, m.start())))
        # H6
        if not test and api:
            for m in calls(tuple(sorted(api))):
                fn = enclosing(funcs, m.start())
                if fn is None:
                    continue
                ln = line_of(text, m.start())
                plant = fn == "gzp_net_test_bypass" and rel == "program/net.c"
                if m.group(1) == "gz_peers_send_raw" and fn != "gzp_net_test_raw" and not plant and \
                        rel != "ports/net/peers.c":
                    errors.append("H6 %s:%d: gz_peers_send_raw in %s(); only gzp_net_test_raw() may" % (rel, ln, fn))
                elif not match_any(rel, NET_OK):
                    errors.append("H6 %s:%d: %s called outside ports/net and program/net.c" % (rel, ln, m.group(1)))
        # H7
        if rel == "ports/net/peers.c":
            for name, allowed in (("q_msg", ("q_own", "gz_peers_send", "gz_peers_send_raw")),
                                  ("q_own", ("start_open", "send_ping", "on_message", "refuse", "on_envelope"))):
                for m in re.finditer(r"\b%s\s*\(" % name, text):
                    fn = enclosing(funcs, m.start())
                    if fn is None or fn == name:
                        continue  # its definition
                    if fn not in allowed:
                        errors.append("H7 %s:%d: %s in %s(); only %s may queue a message" %
                                      (rel, line_of(text, m.start()), name, fn, ", ".join(allowed)))
            om = [(n, a, b) for n, a, b in funcs if n == "on_message"]
            if not om:
                errors.append("H7 %s: no on_message()" % rel)
            for _, a, b in om:
                body = text[a:b]
                sw = body.find("switch")
                cases = list(re.finditer(r"\bcase\b[^:]*:|\bdefault\s*:", body[sw:])) if sw >= 0 else []
                if not cases:
                    errors.append("H7 %s: on_message() has no cases" % rel)
                for i, c in enumerate(cases):
                    seg = body[sw + c.start():sw + (cases[i + 1].start() if i + 1 < len(cases) else len(body) - sw)]
                    if "OWN_IN(" not in seg and "on_envelope(" not in seg:
                        errors.append("H7 %s:%d: on_message() case %r makes no net.frame_own" %
                                      (rel, line_of(text, a + sw + c.start()), c.group(0).strip()))
    for rel, fn, name in sorted(PENDING_H1):
        if (rel, fn, name) in pending_seen:
            print("pending-6.2: H1 %s: %s in %s()" % (rel, name, fn))
        elif os.path.exists(os.path.join(root, rel)):
            errors.append("H1 %s: %s in %s() is listed pending-6.2 but no longer called there: drop the line" %
                          (rel, name, fn))
    return errors


def self_test(root):
    ok = True
    base = check(root)
    files = ["program/executor.c", "program/net.c", "program/store_journal.c", "program/options.c",
             "ports/storage/journal.c", "ports/net/peers.h", "ports/net/conn.h", "ports/chain/chainw.c",
             "ports/net/peers.c"]
    cases = [
        ("program/executor.c", "\nstatic void submit(", "\nstatic void planted_h1(void *n) { gz_node_handle(n, 0, 0); }\n"
         "static void submit(", "H1 program/executor.c", "planted_h1"),
        ("program/options.c", None, "\nvoid planted_h2(void) { gzd_begin(0, 0); }\n", "H2 program/options.c", "gzd_begin"),
        ("ports/chain/chainw.c", None, "\nconst void *planted_h3(void) { return &gz_sc_os_posix; }\n",
         "H3 ports/chain/chainw.c", "gz_sc_os_posix"),
        ("program/net.c", None, "\nvoid planted_h4(void) { gz_journal_import(\"d\", 0, NULL, 0, 0); }\n",
         "H4 program/net.c", "passes NULL"),
        ("program/net.c", None, "\nvoid planted_h4b(void) { gz_journal_config_t c; gz_journal_open(0, &c); c.os = 0; }\n",
         "H4 program/net.c", "c.os is not assigned"),
        ("program/net.c", None, "\nvoid planted_h4c(gz_journal_os_t *t) { gz_journal_config_t c; c.os = t; "
         "gz_journal_open(0, &c, 0); }\n", "H4 program/net.c", "pull is not set"),
        ("ports/storage/journal.c", None, "\nvoid planted_h5(gz_journal_t *j) { if (!j->os) j->os = &POSIX_OS; }\n",
         "H5 ports/storage/journal.c", "POSIX_OS"),
        ("ports/chain/chainw.c", None, "\nvoid planted_h6(void) { gz_peers_send_raw(0, 0, 0, 0); }\n",
         "H6 ports/chain/chainw.c", "gz_peers_send_raw"),
        ("ports/net/peers.c", None, "\nstatic void planted_h7(gz_peers_t *p, conn_t *c) { q_msg(p, c, 0, 0, 0); }\n",
         "H7 ports/net/peers.c", "planted_h7"),
        ("ports/net/peers.c", None, "\nstatic void planted_h7b(gz_peers_t *p, conn_t *c) { q_own(p, c, 0, 0, 0); }\n",
         "H7 ports/net/peers.c", "planted_h7b"),
        ("ports/net/peers.c", "        OWN_IN(GZ_PEER_OWN_REFUSED, GZ_PEER_WHY_PROTOCOL);\n        refuse(p, c, GZ_PEER_WHY_PROTOCOL, \"second init\");",
         "        refuse(p, c, GZ_PEER_WHY_PROTOCOL, \"second init\");", "H7 ports/net/peers.c", "makes no net.frame_own"),
        ("program/options.c", None, "\nvoid planted_c(void) { /* gz_node_handle(n, 0, 0); */ (void)\"gzd_begin(\"; }\n",
         None, None),
    ]
    for rel, anchor, plant, want_prefix, want_text in cases:
        d = tempfile.mkdtemp(prefix="gz-diaghooks-")
        try:
            for f in set(files) | {rel}:
                os.makedirs(os.path.dirname(os.path.join(d, f)), exist_ok=True)
                shutil.copy(os.path.join(root, f), os.path.join(d, f))
            p = os.path.join(d, rel)
            s = open(p).read()
            if anchor is not None and anchor not in s:
                print("self-test: cannot plant in %s" % rel)
                ok = False
                continue
            open(p, "w").write(s.replace(anchor, plant, 1) if anchor else s + plant)
            e = check(d)
            planted = [x for x in e if "planted" in x or (want_prefix and x.startswith(want_prefix) and
                                                          want_text in x and x not in base)]
            if want_prefix is None:
                if any(x.startswith("H1 program/options.c") or x.startswith("H2 program/options.c") for x in e):
                    print("self-test: a comment or string was taken for a call: %s" % e)
                    ok = False
                else:
                    print("self-test: a call in a comment or string is not reported")
            elif not planted:
                print("self-test: planted %s was not caught" % want_prefix.split()[0])
                ok = False
            else:
                print("self-test: planted %s caught: %s" % (want_prefix.split()[0], planted[0]))
        finally:
            shutil.rmtree(d)
    # the clean minimal tree: the core's one caller in its place is not reported
    d = tempfile.mkdtemp(prefix="gz-diaghooks-")
    try:
        os.makedirs(os.path.join(d, "program"))
        open(os.path.join(d, "program/executor.c"), "w").write(
            "static void deliver(void *ex)\n{\n    if (ex) { gz_node_handle(ex, 0, 0); }\n}\n"
            "static int confirm_one(void *ex)\n{\n    return gz_runner_confirm(ex, 0);\n}\n")
        e = check(d)
        if e:
            print("self-test: the one caller in its place was reported: %s" % e)
            ok = False
        else:
            print("self-test: the one caller in its place is not reported")
    finally:
        shutil.rmtree(d)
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
    e = check(root)
    for x in e:
        print("FAIL: " + x)
    print("check-diag-hooks: %s" % ("FAIL (%d)" % len(e) if e else "PASS"))
    return 1 if e else 0


if __name__ == "__main__":
    sys.exit(main())
