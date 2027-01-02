#!/usr/bin/env python3
"""Static rules for the interface's files (web/), spec/local-api.md 5.4, 12.7 and 23.2 item 16.

    python3 -I tests/web/check_static.py

Fails if any file under web/:
  - has an inline script, an inline style or an inline event handler;
  - uses an HTML sink or runs text as code (innerHTML, document.write, eval, ...);
  - names another host: an address with a scheme anywhere but a comment, or a
    protocol-relative address; every script, stylesheet and request is a path
    on the program's own origin;
  - calls fetch() outside js/api.js, or uses EventSource, WebSocket, cookies,
    the console, or page storage beyond the two allowed uses (the session
    token in sessionStorage, in js/api.js; the theme choice in localStorage);
  - says "staking" (the project's wording rule), comments included;
  - shows the word "passphrase" (owner, 2026-11-25: the person's secret is a
    password; in Bitcoin a passphrase is the BIP39 seed extension, which
    Gazpacho does not use): in any string or HTML text outside comments,
    except identifier-shaped strings (lower case, digits, "_" and "/" only:
    the API's field names, error codes and paths, which are protocol);
and if index.html loads a file the server does not embed, the server embeds
a file index.html does not load, or the word lists differ from the program's;
and if js/words.js has no words for a value the program can send: every name
in the exit engine's lists (ports/api/exit_names.c: step kinds, step states,
how an exit ended; the program and the test backend both write from them),
and if the exit engine defines a value those lists do not hold (core/exit and
view.h's GZ_XE_ST_*, GZ_XE_END_*, GZ_VFA_KIND_*, each with its *_LAST or *_MAX),
and every attention code the program sends (program/view.c) or the exit
engine notes (core/exit/exit_engine.c) that the tier table (ports/api/status.c)
holds.
Standard library only.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
WEB = os.path.join(ROOT, "web")

FORBIDDEN = [
    (r"\binnerHTML\b|\bouterHTML\b|insertAdjacentHTML|document\.write|createContextualFragment|\bsrcdoc\b", "an HTML sink"),
    (r"\beval\s*\(|new\s+Function\b|setTimeout\s*\(\s*[\"'`]|setInterval\s*\(\s*[\"'`]", "text run as code"),
    (r"\bEventSource\b|\bWebSocket\b|\bXMLHttpRequest\b|sendBeacon|\bimportScripts\b", "a transport the interface does not use"),
    (r"document\.cookie", "a cookie"),
    (r"\bconsole\s*\.", "the console (a secret could be logged)"),
    (r"\bindexedDB\b|\bcaches\s*\.", "page storage"),
]
SCHEME = re.compile(r"(?i)\b(?:https?|wss?|ftp)://|\b(?:javascript|data|blob):[^\"'\s]")
PROTO_RELATIVE = re.compile(r"[\"'(=]\s*//[A-Za-z0-9]")
BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.S)
LINE_COMMENT = re.compile(r"(?<![:\\])//.*")
STRING = re.compile(r'"(?:[^"\\\n]|\\.)*"' + r"|'(?:[^'\\\n]|\\.)*'|`(?:[^`\\]|\\.)*`")
PROTOCOL_NAME = re.compile(r"[a-z0-9_/]+")


def code_only(text):
    """The text with its comments blanked; line numbers stay."""
    text = BLOCK_COMMENT.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)
    return LINE_COMMENT.sub("", text)


def files():
    out = []
    for base, _, names in os.walk(WEB):
        for n in sorted(names):
            out.append(os.path.relpath(os.path.join(base, n), WEB).replace(os.sep, "/"))
    return sorted(out)


def table_keys(js, name):
    """The keys of `var NAME = { ... };` in words.js (one level, keys as written)."""
    m = re.search(r"var %s = \{(.*?)\n  \};" % re.escape(name), js, re.S)
    if not m:
        return None
    body = re.sub(r'"(?:[^"\\]|\\.)*"|\[[^\]]*\]', '""', m.group(1))   # values out: strings, [..] lists
    return set(re.findall(r"(?:^|[{,\s])([a-z][a-z0-9_]*)\s*:", body))


def program_words():
    """Words for every value the program can send that the interface names."""
    bad = []
    js = code_only(open(os.path.join(WEB, "js", "words.js"), encoding="utf-8").read())
    names = open(os.path.join(ROOT, "ports", "api", "exit_names.c"), encoding="utf-8").read()
    lists = {}
    for m in re.finditer(r"gz_api_exit_(kind|state|ended)\[GZ_API_X[KSE]_N\] = \{(.*?)\};", names, re.S):
        lists[m.group(1)] = set(re.findall(r'"([a-z_]+)"', m.group(2)))
    if set(lists) != {"kind", "state", "ended"}:
        return ["ports/api/exit_names.c: the three exit lists were not found"]
    # every value the engine defines is in the list, and nothing more (second review of #198, R2-M1): the
    # list's names are indexed by the engine's numbers, so its length is the highest value plus one
    raw = {}
    for m in re.finditer(r"gz_api_exit_(kind|state|ended)\[GZ_API_X[KSE]_N\] = \{(.*?)\};", names, re.S):
        raw[m.group(1)] = re.findall(r'"([a-z_]+)"', m.group(2))
    engine_h = {"kind": ("core/gazpacho/include/gazpacho/view.h", "GZ_VFA_KIND_"),
                "state": ("core/exit/include/gazpacho/exit_engine.h", "GZ_XE_ST_"),
                "ended": ("core/exit/include/gazpacho/exit_engine.h", "GZ_XE_END_")}
    for lst, (hdr, prefix) in engine_h.items():
        text = open(os.path.join(ROOT, *hdr.split("/")), encoding="utf-8").read()
        defs = dict((n, int(v, 0)) for n, v in re.findall(r"#define\s+%s(\w+)\s+(\w+)" % prefix, text))
        top = "LAST" if "LAST" in defs else "MAX"        # exit_engine.h names ended_how's highest GZ_XE_END_MAX
        last = defs.pop(top, None)
        values = sorted(defs.values())
        n = len(raw.get(lst, []))
        if last is None:
            bad.append("%s: no %sLAST (or %sMAX)" % (hdr, prefix, prefix))
        elif not values or last != max(values):
            bad.append("%s: %s%s is %s, the highest %s* is %s" % (hdr, prefix, top, last, prefix, max(values) if values else None))
        if values != list(range(1, n)):
            bad.append("%s: the %s* values %s are not exactly 1 to %d, the indexes of ports/api/exit_names.c's %s list "
                       "(add the new value's name there, in api_exit.h and in js/words.js)" % (hdr, prefix, values, n - 1, lst))
    for lst, tables in (("kind", ["exitKinds"]), ("state", ["exitSteps"]), ("ended", ["exitEnded", "leaveEnded"])):
        for t in tables:
            keys = table_keys(js, t)
            if keys is None:
                bad.append("js/words.js: no table %s" % t)
                continue
            for v in sorted(lists[lst] - keys - ({"unknown"} if t == "exitEnded" else set())):
                bad.append("js/words.js: %s has no words for the exit engine's %s %s" % (t, lst, v))
    status = open(os.path.join(ROOT, "ports", "api", "status.c"), encoding="utf-8").read()
    m = re.search(r"ATTENTION\[\]\[2\] = \{(.*?)\n\};", status, re.S)
    codes = set(re.findall(r'\{"([a-z_]+)",\s*"[a-z_]+"\}', m.group(1))) if m else set()
    keys = table_keys(js, "attention") or set()
    if not codes:
        bad.append("ports/api/status.c: the attention tier table was not found")
    # the codes the program sends (program/view.c att_code), and the exit engine's notes that are attention codes
    view = open(os.path.join(ROOT, "program", "view.c"), encoding="utf-8").read()
    m = re.search(r"static const char \*att_code\(.*?\n\}", view, re.S)
    sent = set(re.findall(r'return "([a-z_]+)";', m.group(0))) if m else set()
    engine = open(os.path.join(ROOT, "core", "exit", "exit_engine.c"), encoding="utf-8").read()
    notes = set(w for n in re.findall(r'log_note\(x, out, "([a-z_ ]+)"\)', engine) for w in n.split())
    if not sent or not notes:
        bad.append("program/view.c or core/exit/exit_engine.c: the codes were not found")
    for c in sorted(sent - codes):
        bad.append("ports/api/status.c: no tier for %s, which the program sends" % c)
    for c in sorted(((sent | notes) & codes) - keys):
        bad.append("js/words.js: attention has no words for %s (ports/api/status.c)" % c)
    # factory_exit_only (spec/local-api.md 11.4): an INTERIM factory pays nothing out at its end date, so the text promises
    # no payout there, for any factory; and it says what to do when this version cannot leave
    m = re.search(r'factory_exit_only: "([^"]*)"', js)
    if not m or re.search(r"end date|pays|paid|not lost", m.group(1)) or "install the newest version" not in m.group(1):
        bad.append("js/words.js: factory_exit_only promises a payout, or does not say to install the newest version")
    # a host gets it too, and its leave-alone is refused (409 host_factory); over the node's table of 64 (verstart.h,
    # GZ_VS_MAX) more than the one factory told may be locked
    if m and ("if you host it, use Recover" not in m.group(1) or "more than 64" not in m.group(1)):
        bad.append("js/words.js: factory_exit_only does not tell a host to use Recover, or that the others go on only up to 64")
    # a member whose saved plan or payouts are damaged has no exit here in any version (rev474d M-7, D-fix474a-7)
    if m and "sends nothing to leave that factory" not in m.group(1):
        bad.append("js/words.js: factory_exit_only does not say that a damaged exit cannot be left by this wallet")
    return bad


def queries_tested(listed):
    """Every query the screens send with a fixed `show` value is sent through the real router by
    tests/api/test_server.c (its `sent` list). A value the router refuses fails the screen in every wallet, and
    only a browser test would see it (the second review of #426, High)."""
    bad = []
    server = open(os.path.join(ROOT, "tests", "api", "test_server.c"), encoding="utf-8").read()
    m = re.search(r"static const char \*const sent\[\] = \{(.*?)\};", server, re.S)
    sent = set(re.findall(r'"/api/v1(/[^"]+)"', m.group(1))) if m else set()
    if not sent:
        return ["tests/api/test_server.c: the list `sent` of the screens' queries is not found"]
    for rel in listed:
        if not rel.endswith(".js"):
            continue
        text = code_only(open(os.path.join(WEB, rel), encoding="utf-8").read())
        for q in re.findall(r'"(/[a-z/_-]+\?[a-z_]+=[a-z0-9_=&]+)"', text):
            if "show=" in q and q not in sent:
                bad.append("%s: the query %s is not in the router test's list (tests/api/test_server.c, `sent`)" % (rel, q))
    return bad


def main():
    bad = []
    listed = files()
    for rel in listed:
        text = open(os.path.join(WEB, rel), encoding="utf-8", newline="").read()
        if "\r" in text:
            bad.append("%s: CR line endings" % rel)
        if re.search(r"(?i)staking", text):
            bad.append("%s: the word the project never uses" % rel)
        for n, line in enumerate(code_only(text).split("\n"), 1):
            where = "%s:%d" % (rel, n)
            for pat, what in FORBIDDEN:
                if re.search(pat, line):
                    bad.append("%s: %s" % (where, what))
            if SCHEME.search(line):
                bad.append("%s: an address with a scheme outside a comment" % where)
            if PROTO_RELATIVE.search(line):
                bad.append("%s: a protocol-relative address" % where)
            if re.search(r"\bfetch\s*\(", line) and rel != "js/api.js":
                bad.append("%s: fetch() outside js/api.js" % where)
            if "sessionStorage" in line and rel != "js/api.js":
                bad.append("%s: sessionStorage outside js/api.js" % where)
            if "localStorage" in line and "gz-theme" not in line:
                bad.append("%s: localStorage for anything but the theme" % where)
            if rel.endswith(".html"):
                if re.search(r"(?i)passphrase", line):
                    bad.append("%s: the word passphrase in the page (say password)" % where)
            else:
                for s in STRING.findall(line):
                    if re.search(r"(?i)passphrase", s) and not PROTOCOL_NAME.fullmatch(s[1:-1]):
                        bad.append("%s: the word passphrase in shown text (say password): %s" % (where, s[:60]))
            if rel.endswith(".html"):
                if re.search(r"(?i)\son[a-z]+\s*=", line):
                    bad.append("%s: an inline event handler" % where)
                if re.search(r"(?i)\sstyle\s*=|<style\b", line):
                    bad.append("%s: an inline style" % where)
                if re.search(r"(?i)<script\b(?![^>]*\bsrc=)", line):
                    bad.append("%s: an inline script" % where)
                if re.search(r"(?i)<(?:iframe|object|embed|base|form)\b|<meta[^>]+http-equiv", line):
                    bad.append("%s: an element the pages do not use" % where)
    # index.html and the server's list name the same files
    index = open(os.path.join(WEB, "index.html"), encoding="utf-8").read()
    refs = re.findall(r'(?:src|href)="([^"]+)"', index)
    loaded = set(r.lstrip("/") for r in refs if r.startswith("/"))
    cmake = open(os.path.join(ROOT, "ports", "api", "CMakeLists.txt"), encoding="utf-8").read()
    m = re.search(r"set\(GZ_INTERFACE_FILES\s+([^)]*)\)", cmake)
    embedded = set(m.group(1).split()) if m else set()
    if embedded != set(listed):
        bad.append("ports/api/CMakeLists.txt embeds %s; web/ holds %s" % (sorted(embedded), listed))
    if loaded | {"index.html"} != embedded:
        bad.append("index.html loads %s; the server embeds %s" % (sorted(loaded), sorted(embedded)))
    for ref in refs:
        if ref.startswith("//") or not (ref.startswith("/") or ref.startswith("#")):
            bad.append("index.html: %s is not a path on this origin" % ref)
    bad += program_words()
    bad += queries_tested(listed)
    rc = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "gen-interface-wordlists.py"), "--check"],
                        capture_output=True, text=True)
    if rc.returncode != 0:
        bad.append(rc.stdout.strip() or "the word lists differ from the program's")
    for b in bad:
        print("FOUND " + b)
    if bad:
        print("FAIL: %d finding(s) in web/" % len(bad))
        return 1
    print("PASS: %d interface files keep the static rules" % len(listed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
