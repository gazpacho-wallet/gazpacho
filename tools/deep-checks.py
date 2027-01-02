#!/usr/bin/env python3
"""Helper for .github/workflows/deep-checks.yml (docs/notes/ci.md, "Deep checks").

The workflow checks out the branch under test as SRC and this file from the
workflow's own commit, so a branch made before this file existed can still be
checked. Every command writes into OUT: log.txt (the whole output),
survivors.txt (mutation shards: one surviving mutant per line) and
result.json, which the summary job merges.

  deep-checks.py plan SRC --tools LIST --shards K [--select MODE] [--base SHA]
                 [--names NAMES] [--selection FILE]
      The mutation matrix for the tools present in SRC, as GitHub output lines
      (mutation=<json>, mutation_count=<n>), and the mutants each tool runs,
      written to FILE (selection.json). LIST: "all" or names separated by
      commas. K: shards per tool, 0 for each tool's default. MODE: "all" (every
      mutant), "changed" (the mutants that act on a line changed since SHA, or
      whose list entry changed) or "names" (NAMES: TOOL:NAME, separated by
      commas or spaces). The matrix always begins with the list check.
  deep-checks.py lists SRC OUT
      Every listed mutant still applies: its OLD text occurs exactly once in
      its file, or its Nth occurrence exists; every signing rule's marker and
      text are in place; every lobby named mutant applies once. Exits 1 if
      one does not.
  deep-checks.py mutate SRC TOOL SHARD OF OUT [--budget MIN] [--jobs N] [--selection FILE]
      Prepare and run one shard of one mutation tool. Exits 0 when the tool
      passes, 3 when its only complaint is surviving mutants, 1 otherwise (a
      failed preparation or baseline, a mutant that did not apply or build, a
      crash, a timeout). A failed preparation or baseline is recorded with
      status "broken" in result.json.
  deep-checks.py tests BUILD SHARD OF [--compiled]
      The regular expression that selects this shard's CTest tests (empty if
      none). --compiled: only tests whose program is built in BUILD (the ones
      tools/valgrind-tests.py runs).
  deep-checks.py regtest-tests BUILD SRC
      The regular expression of the CTest tests that run a script of SRC
      reading GZ_BITCOIN_BIN, itself or through a module it imports from its
      own folder (the tests that need a Bitcoin Core node); never an opt-in
      live test (GZ_LIVE_TESTS).
  deep-checks.py queue --repo OWNER/REPO --run-id ID --event EVENT [--minutes M] [--poll S]
      Wait for this run's turn (the plan's first step): one deep-checks run at
      a time, in the order their attempts started. A schedule run (the nightly
      run) never waits; every other run waits for it. Exits 0 when the run may
      start, 1 after M minutes (270) of waiting. Uses gh (GH_TOKEN).
  deep-checks.py run NAME OUT [--budget MIN] -- COMMAND...
      Run any command with a log and a result.json.
  deep-checks.py summary DIR OUT [--needs JSON] [--jobs JSONL] [--event EVENT]
      Merge every result.json and survivors.txt under DIR into OUT/summary.md
      and OUT/survivors.txt. --needs: the workflow's needs context as a file;
      --jobs: the run's jobs from GitHub, one {name, conclusion, failed} a
      line (failed: the names of its failed steps); --event: the run's event.
      Every job the plan asked for that failed, was cancelled, timed out or
      did not start is named, and makes the summary exit 1, even if it wrote
      no result.json; a job the plan did not ask for is listed as not due. A
      broken runner (a shard whose tool ran no mutant: its
      preparation or its unmutated baseline failed) is named first, as an
      error annotation too, and makes the summary exit 1 as well.

A tool's list is its main file, then the *.txt files of the folder named
after it (tests/exit/exit_mutants.txt, then tests/exit/exit_mutants.d/*.txt in
sorted order; list_files below, tools/mutant_lists.py for the tools).

Standard library only. Builds nothing on its own except what a mutation tool
needs before it starts.
"""
import fnmatch
import importlib.util
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

# One entry per mutation tool.
#   script: the tool; list: its mutant list (None: the tool generates its
#   mutants); sep: the list's field separator; base: the folder FILE is
#   relative to; esc: how OLD is written ("module": the tool's own unescape,
#   "nl": only \n is a newline, "nt": \n and \t); shards: the default number
#   of shards; prep: what the tool needs before it starts (None, "secp",
#   "full", "configure", or a list of CMake targets); cmd: its arguments
#   ({src}, {work}, {build}, {jobs} filled in; the shard's mutant names
#   follow); survivor: the regular expression of an untriaged survivor in its
#   output (group 1: the name; a triaged survivor never matches); generated:
#   the tool makes its own operator mutants, so one that does not compile is
#   an ordinary result, not a broken list.
TOOLS = {
    # First: the matrix runs in this order, and the rule-removed run is the one
    # a signing change most needs.
    "signing-rules": dict(script="tools/signing-mutants.py", list=None, shards=8, prep="signing",
                          survivor=r"^(?:SURVIVOR|MISSING) (.+)$"),
    "tree": dict(script="tools/mutate-tree.py", list="tests/tree/mutants.txt", sep="\t", base="", esc="module",
                 shards=6, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"],
                 survivor=r"^\s*SURVIVOR, NOT TRIAGED: (\S+)"),
    "node": dict(script="tools/mutate-node.py", list="tests/node/mutants.txt", sep="\t", base="", esc="module",
                 shards=4, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"], survivor=r"^SURVIVED (\S+)\s*$",
                 own_shard=True),
    "api": dict(script="tools/mutate-api.py", list="tests/api/mutants.txt", sep="\t", base="", esc="module",
                shards=3, prep=None, cmd=["{src}", "-j", "{jobs}"], survivor=r"^(\S+)\s+SURVIVED\b"),
    "chain-watch": dict(script="tools/mutate-chain-watch.py", list="ports/chain/tests/watch_mutants.txt", sep=" ## ",
                        base="ports/chain", esc="nl", shards=2, prep=None, cmd=["-j", "{jobs}"],
                        survivor=r"^SURVIVED\s+(\S+)"),
    "net": dict(script="tools/mutate-net.py", list="tests/net/mutants.txt", sep="\t", base="", esc="module",
                shards=8, prep="secp", cmd=["--first", "{src}", "{build}"], survivor=r"^SURVIVED\s+(\S+)"),
    "storage": dict(script="tools/mutate-storage.py", list="ports/storage/crypto/tests/mutants.txt", sep="\t",
                    base="ports/storage/crypto", esc="module", shards=4, prep="full", cmd=["{src}", "{build}"],
                    survivor=r"^SURVIVED\s+(\S+)"),
    "keys": dict(script="tools/mutate-keys.py", list="tests/program/keys_mutants.txt", sep="\t", base="", esc="module",
                 shards=3, prep=None, cmd=["{src}", "{work}"], survivor=r"^(\S+)\s+SURVIVED\b"),
    "s5s6": dict(script="tools/mutate-s5s6.py", list="tools/mutants-s5s6.txt", sep="\t", base="", esc="nt",
                 shards=3, prep="configure", cmd=["{src}", "{build}", "{work}"],
                 survivor=r"^\d+ mutants, \d+ survived: (.+)$", split=True),
    # exit: the engine's mutants link test_exit_engine's object, the forcing scheduler's (h2-*,
    # exit_force.c) test_exit_force's, the host's climb (exit_cycle.c) test_exit_cycle's, test_exit_hostpath's and test_exit_engine's, the host's path (exit_hostpath.c) test_exit_hostpath's, the solo tree's payout procedure (xso4-*, exit_solo.c) test_exit_solo's, and the engine's test_exit_solo_walk's too (cfg keys obj,
    # force_obj, cycle_obj, hostpath_obj, solo_obj, solo_walk_obj, solo_bundle_obj); all are built first. A cfg key whose target is missing here
    # leaves its object unbuilt and every mutant of it "no-link" (tools/check-mutant-lists.py checks the match).
    "exit": dict(script="tools/mutate-exit.py", list="tests/exit/exit_mutants.txt", sep=" ## ", base="core/exit",
                 esc="nl", shards=2, prep=["test_exit_engine", "test_exit_force", "test_exit_cycle", "test_exit_hostpath",
                                           "test_exit_solo", "test_exit_request", "test_exit_drain",
                                           "test_exit_solo_walk", "test_exit_solo_bundle", "test_exit_hostrec", "test_exit_tdl",
                                           "test_exit_sweep"],
                 cmd=["--cfg", "{build}/core/exit/exit_mutants.cfg", "-j", "{jobs}"],
                 survivor=r"^(\S+)\s+SURVIVED\b"),
    "funding": dict(script="tools/mutate-funding.py", list="tests/funding/funding_mutants.txt", sep=" ## ",
                    base="core/funding", esc="nl", shards=3, prep=None, cmd=["-j", "{jobs}"],
                    survivor=r"^(\S+)\s+SURVIVED\b"),
    "lock": dict(script="tools/mutate-lock.py", list="tests/lock/lock_mutants.txt", sep=" ## ", base="core/lock",
                 esc="nl", shards=1, prep=None, cmd=["-j", "{jobs}"], survivor=r"^(\S+)\s+SURVIVED\b"),
    "lock-program": dict(script="tools/mutate-lock-program.py", list="tests/lock/lock_program_mutants.txt", sep="\t",
                         base="", esc="nt", shards=2, prep="configure", cmd=["{src}", "{build}", "{work}"],
                         survivor=r"^\d+ mutants, \d+ survived: (.+)$", split=True),
    "signer": dict(script="tools/mutate-signer.py", list="signer/tests/mutants.txt", sep="\t", base="", esc="module",
                   shards=3, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"], survivor=r"^SURVIVED (\S+)"),
    "tower": dict(script="tools/mutate-tower.py", list="tests/tower/tower_mutants.txt", sep=" ## ", base="",
                  esc="nl", shards=2, prep=["test_tower_store", "test_tower_member", "test_tower_verify"],
                  cmd=["--build", "{build}", "-j", "{jobs}"],
                  survivor=r"^SURVIVED\s+(\S+)"),
    # tower-chan: a channel's blobs (core/tower/chan.c, SL2-B7); the mutated file is relinked into
    # test_channel_blob from the build's own link line.
    "tower-chan": dict(script="tools/mutate-tower-chan.py", list="tests/tower/tower_chan_mutants.txt", sep=" ## ",
                       base="", esc="nl", shards=1, prep=["test_channel_blob"],
                       cmd=["--build", "{build}", "-j", "{jobs}"], survivor=r"^(\S+)\s+SURVIVED\b"),

    "onion": dict(script="tools/mutate-onion.py", list="tests/onion/onion_mutants.txt", sep="\t", base="", esc="module",
                  shards=2, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"], survivor=r"^SURVIVED (\S+)\s*$"),
    # discovery: the listing module (core/discovery, spec/discovery.md 5 and 9).
    "discovery": dict(script="tools/mutate-discovery.py", list="tests/discovery/listing_mutants.txt", sep="\t", base="",
                      esc="module", shards=1, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"],
                      survivor=r"^SURVIVED (\S+)\s*$"),
    "lobby": dict(script="tools/lobby-mutate.py", list=None, shards=6, prep="secp", survivor=r"^SURVIVED (.+?) \| ",
                  generated=True),
    "journal": dict(script="tests/journal/mutate.py", list=None, shards=1, prep="full", whole=True,
                    survivor=r"^SURVIVED (\d+ line \d+: .*)$", generated=True),
    "signing": dict(script="tools/signing-mutants.py", list=None, shards=16, prep="signing",
                    survivor=r"^(?:SURVIVOR|MISSING) (.+)$", generated=True),
}
# The tests each tool runs (globs over SRC). select=changed: a changed test can
# no longer kill what it killed, so a change to one of these files selects the
# tool's whole list (the list file itself is handled entry by entry).
TEST_FILES = {
    "signing-rules": ["tests/signing/*"],
    "signing": ["tests/signing/*"],
    "tree": ["tests/tree/*"],
    "node": ["tests/node/*"],
    "api": ["tests/api/*"],
    "chain-watch": ["ports/chain/tests/*"],
    "net": ["tests/net/*"],
    "storage": ["ports/storage/crypto/tests/*"],
    "keys": ["tests/program/*keys*", "tools/keys-vectors.py", "tools/keys_ref.py"],
    "s5s6": ["tests/journal/*", "ports/storage/crypto/tests/*", "tests/program/*unlock*", "tests/program/*storage*",
             "tests/program/*journal*"],
    "exit": ["tests/exit/*"],
    "funding": ["tests/funding/*"],
    "lock": ["tests/lock/*"],
    "lock-program": ["tests/lock/*", "tests/program/test_factories.c", "tests/program/test_factories_api.c",
                     "tests/program/test_wport.c", "tests/api/test_status.c",
                     "tests/program/test_chain_real.c", "tests/program/chain_backlog.py", "tests/program/b10_restart.py", "tests/program/composite.py", "tests/program/idle_lock.py", "tests/program/idle_memory.py",
                     "tests/program/journal_sparse.py", "tests/program/run_clock.py", "tests/program/version_watch.py", "tests/program/test_solo_locked.c",
                     "tests/program/lwatch_probe.c", "tests/program/lwatch_probe.h", "tests/exit/solo_walk_world.h", "tests/hostile/hh_auto.py",
                     "tests/payment/test_payment_lock.c", "tests/payment/sim_pay.h"],
    "signer": ["signer/tests/*", "tests/tools/test_check_*"],
    "tower": ["tests/tower/test_tower_*"],
    "tower-chan": ["tests/channel/test_channel_blob.c", "tests/channel/sim_channel.h", "tests/channel/ch_world.h",
                   "tests/tower/tw_sg.h"],

    "onion": ["tests/onion/*", "tests/onion/electrum/*"],
    "discovery": ["tests/discovery/*"],
    "lobby": ["tests/lobby/*"],
    "journal": ["tests/journal/*", "tools/gz-journal.c"],
}
MAX_SHARDS = 16     # per tool; a matrix holds at most 256 jobs
MAX_MATRIX = 256

# Used only if the targets cannot be read from tools/signing-mutants.py.
SIGNING_TARGETS = ["test_signing", "test_signing_wb", "test_round_msg", "test_bip341", "test_bip327", "test_c7_audit"]
CONFIGURE = ["-DCMAKE_BUILD_TYPE=Release", "-DGZW_BREAK_CHECKS=OFF", "-DGZ_MUTATION_BUILD=ON"]
SIGNING_FILE = "core/signing/signing.c"


def out_line(key, value):
    path = os.environ.get("GITHUB_OUTPUT")
    line = "%s=%s\n" % (key, value)
    if path:
        with open(path, "a") as f:
            f.write(line)
    sys.stdout.write(line)


def load_module(path, name, argv=None):
    """Load a tool as a module. argv: what sys.argv holds while it loads (for
    the tools that read it at the top)."""
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    saved = sys.argv
    if argv is not None:
        sys.argv = argv
    try:
        spec.loader.exec_module(mod)
    finally:
        sys.argv = saved
    return mod


# --- mutant lists ------------------------------------------------------------

def unescaper(src, tool):
    esc = TOOLS[tool]["esc"]
    if esc == "nl":
        return lambda t: t.replace("\\n", "\n")
    if esc == "nt":
        return lambda t: t.replace("\\n", "\n").replace("\\t", "\t")
    mod = load_module(os.path.join(src, TOOLS[tool]["script"]), "mut_" + tool.replace("-", "_"))
    return mod.unescape


def list_dir(lst):
    """The per-feature folder of a list (from SRC): its name less .txt, plus .d."""
    return os.path.splitext(lst)[0] + ".d"


def list_files(src, lst):
    """[LST, then the *.txt files of its folder in sorted order], from SRC.
    Anything else in the folder raises ValueError: its mutants would never
    run. The tools read their lists the same way (tools/mutant_lists.py,
    which this file cannot import: the workflow checks it out alone)."""
    d = list_dir(lst)
    full = os.path.join(src, d)
    if not os.path.isdir(full):
        return [lst]
    out = [lst]
    for name in sorted(os.listdir(full)):
        if not name.endswith(".txt") or name.startswith(".") or not os.path.isfile(os.path.join(full, name)):
            raise ValueError("%s: only *.txt list files belong here, not %r" % (d, name))
        out.append(d + "/" + name)
    return out


def list_entries(src, tool):
    """Every entry of a tool's list: dicts with name, path (from SRC), old,
    nth (0: OLD must occur once), list (the list file, from SRC) and line (in
    that file), or error."""
    t = TOOLS[tool]
    un = unescaper(src, tool)
    out = []
    for lst in list_files(src, t["list"]):
        with open(os.path.join(src, lst), encoding="utf-8") as f:
            for no, line in enumerate(f, 1):
                line = line.rstrip("\n")
                if not line.strip() or line.startswith("#"):
                    continue
                parts = line.split(t["sep"])
                if tool == "storage" and len(parts) == 3:   # NEW empty: the mutant deletes OLD
                    parts.append("")
                if len(parts) not in (4, 5) or (len(parts) == 5 and not parts[4].strip().isdigit()):
                    out.append(dict(name=parts[0].strip(), list=lst, line=no,
                                    error="malformed line (%d fields)" % len(parts)))
                    continue
                out.append(dict(name=parts[0].strip(), path=os.path.join(t["base"], parts[1].strip()) if t["base"]
                                else parts[1].strip(), old=un(parts[2]), nth=int(parts[4]) if len(parts) == 5 else 0,
                                list=lst, line=no))
    return out


def locate(src, path, old, nth):
    """(first line, last line) of the occurrence a mutant changes, or an error
    string: OLD must occur exactly once, or its Nth occurrence must exist."""
    try:
        with open(os.path.join(src, path), encoding="utf-8") as f:
            text = f.read()
    except OSError as e:
        return "cannot read %s: %s" % (path, e.strerror)
    if not old:
        return "OLD is empty"
    count = text.count(old)
    if nth == 0 and count != 1:
        return "OLD occurs %d times in %s, not once" % (count, path)
    if nth and count < nth:
        return "OLD occurs %d times in %s, occurrence %d wanted" % (count, path, nth)
    pos = -1
    for _ in range(nth or 1):
        pos = text.index(old, pos + 1)
    first = text.count("\n", 0, pos) + 1
    return first, first + old.count("\n")


def lobby_jobs(src):
    """lobby-mutate.py's own job list, in its order. The tool runs main() when
    loaded, so its text is run without that last call."""
    path = os.path.join(src, TOOLS["lobby"]["script"])
    code = open(path, encoding="utf-8").read()
    body = re.sub(r"\nmain\(\)\s*$", "\n", code)
    if body == code:
        sys.exit("lobby-mutate.py no longer ends with main(): update tools/deep-checks.py")
    saved = sys.argv
    sys.argv = [path, src, "-", "-", "-"]
    try:
        g = {"__name__": "lobby_mutate_plan", "__file__": path}
        exec(compile(body, path, "exec"), g)
        jobs = list(g["named_mutants"](None))
        for f in g["FILES"]:
            with open(os.path.join(src, "core", "lobby", f), encoding="utf-8") as fh:
                jobs.extend(g["mutants"](f, fh.read()))
    finally:
        sys.argv = saved
    return jobs


def lobby_key(j):
    return "%s:%d %s" % (j[0], j[1] + 1, j[2])


def signing_module(src):
    return load_module(os.path.join(src, TOOLS["signing"]["script"]), "signing_mutants")


def journal_mutants(src):
    """[(name, line)] of tests/journal/mutate.py's generated mutants, numbered
    as the tool numbers them."""
    path = os.path.join(src, TOOLS["journal"]["script"])
    mod = load_module(path, "journal_mutate", argv=[path, src, src, src])
    with open(os.path.join(src, "ports/storage/journal.c"), encoding="utf-8") as f:
        text = f.read()
    return [("%04d line %d" % (n, i + 1), i + 1) for n, (i, _) in enumerate(mod.mutants(text))]


def mutant_places(src, tool):
    """[(name, path, first, last, list_path, list_line)]: where in SRC each
    mutant acts and where it is defined. A place that cannot be found is
    (name, None, ...): the list check reports it; a changed run includes it."""
    t = TOOLS[tool]
    out = []
    if t["list"]:
        for e in list_entries(src, tool):
            where = None if "error" in e else locate(src, e["path"], e["old"], e["nth"])
            if isinstance(where, tuple):
                out.append((e["name"], e["path"], where[0], where[1], e["list"], e["line"]))
            else:
                out.append((e["name"], None, 0, 0, e["list"], e["line"]))
    elif tool == "signing":
        for name, rel, _ in signing_module(src).mutant_variants(src):
            m = re.match(r"^(\S+):(\d+) ", name)
            out.append((name, m.group(1), int(m.group(2)), int(m.group(2)), None, 0))
    elif tool == "signing-rules":
        mod = signing_module(src)
        lines = open(os.path.join(src, SIGNING_FILE), encoding="utf-8").read().split("\n")
        defs = open(os.path.join(src, t["script"]), encoding="utf-8").read().split("\n")
        for name in mod.RULES:
            at = [i + 1 for i, l in enumerate(lines) if re.search(r"RULE:" + re.escape(name) + r"\b", l)]
            d = [i + 1 for i, l in enumerate(defs) if '"%s":' % name in l]
            out.append((name, SIGNING_FILE if len(at) == 1 else None, at[0] if at else 0, at[0] if at else 0,
                        t["script"], d[0] if d else 0))
    elif tool == "lobby":
        defs = open(os.path.join(src, t["script"]), encoding="utf-8").read().split("\n")
        for j in lobby_jobs(src):
            path = "core/lobby/" + j[0]
            if j[1] >= 0:
                out.append((lobby_key(j), path, j[1] + 1, j[1] + 1, None, 0))
                continue
            what = j[2][len("named: "):]
            where = locate(src, path, j[3][0], 0)
            d = [i + 1 for i, l in enumerate(defs) if '"%s"' % what in l]
            if isinstance(where, tuple):
                out.append((lobby_key(j), path, where[0], where[1], t["script"], d[0] if d else 0))
            else:
                out.append((lobby_key(j), None, 0, 0, t["script"], d[0] if d else 0))
    elif tool == "journal":
        for name, line in journal_mutants(src):
            out.append((name, "ports/storage/journal.c", line, line, None, 0))
    return out


def list_names(src, tool):
    """Every mutant of a tool, in the tool's own order (duplicates dropped)."""
    t = TOOLS[tool]
    if t["list"]:
        names = [e["name"] for e in list_entries(src, tool)]
    elif tool == "signing":
        names = [v[0] for v in signing_module(src).mutant_variants(src)]
    elif tool == "signing-rules":
        names = list(signing_module(src).RULES)
    elif tool == "lobby":
        names = [lobby_key(j) for j in lobby_jobs(src)]
    elif tool == "journal":
        names = [n for n, _ in journal_mutants(src)]
    seen, out = set(), []
    for n in names:
        if n not in seen:
            seen.add(n)
            out.append(n)
    return out


def shard_of(items, shard, of):
    return [x for i, x in enumerate(items) if i % of == shard]


# --- what changed ----------------------------------------------------------------

def changed_lines(src, base):
    """{path: set of line numbers} changed in HEAD since BASE (new side; a
    pure deletion marks the lines on both sides of it)."""
    diff = subprocess.run(["git", "-C", src, "diff", "-U0", "--no-color", "--no-ext-diff", "--no-renames",
                           base, "HEAD"], check=True, capture_output=True, text=True, errors="replace").stdout
    out, path = {}, None
    for line in diff.splitlines():
        if line.startswith("+++ "):
            path = line[6:] if line.startswith("+++ b/") else None
            continue
        m = re.match(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,(\d+))? @@", line)
        if m and path:
            start, count = int(m.group(1)), int(m.group(2) if m.group(2) is not None else 1)
            lines = range(start, start + count) if count else (start, start + 1)
            out.setdefault(path, set()).update(lines)
    return out


def tests_changed(tool, changed):
    """The changed files among the tests TOOL runs (its list files excluded:
    the main list and everything in its folder, handled entry by entry)."""
    lst = TOOLS[tool].get("list")
    def is_list(p):
        return lst is not None and (p == lst or p.startswith(list_dir(lst) + "/"))
    return sorted(p for p in changed
                  if not is_list(p) and any(fnmatch.fnmatch(p, g) for g in TEST_FILES.get(tool, [])))


def select_changed(src, tool, changed):
    if tests_changed(tool, changed):
        return list_names(src, tool)
    names = []
    for name, path, first, last, lpath, lline in mutant_places(src, tool):
        hit = path is None   # a mutant that no longer applies: run it, so it is reported
        if path and changed.get(path, set()) & set(range(first, last + 1)):
            hit = True
        if lpath and lline and lline in changed.get(lpath, set()):
            hit = True
        if hit and name not in names:
            names.append(name)
    if TOOLS[tool].get("whole") and names:
        return list_names(src, tool)
    return names


# --- plan ----------------------------------------------------------------------

def cmd_plan(args):
    pos, o = parse_opts(args, {"tools": "all", "shards": "0", "select": "all", "base": "", "names": "",
                               "selection": ""})
    src = pos[0]
    want = o["tools"].strip() or "all"
    shards = int(o["shards"] or "0")
    if not 0 <= shards <= MAX_SHARDS:
        sys.exit("--shards must be 0 to %d" % MAX_SHARDS)
    mode = o["select"]
    if mode not in ("all", "changed", "names"):
        sys.exit("--select must be all, changed or names")
    names = list(TOOLS) if want == "all" else [n.strip() for n in want.split(",") if n.strip()]
    unknown = [n for n in names if n not in TOOLS]
    if unknown:
        sys.exit("unknown mutation tools: %s (known: %s)" % (", ".join(unknown), ", ".join(TOOLS)))
    asked = {}
    if mode == "names":
        for item in o["names"].split(","):
            item = item.strip()
            if not item:
                continue
            tool, _, name = item.partition(":")
            tool, name = tool.strip(), name.strip()
            if tool not in TOOLS or not name:
                sys.exit("--names wants TOOL:NAME items; bad item %r" % item)
            asked.setdefault(tool, []).append(name)
        if not asked:
            sys.exit("--select names needs --names")
        if want == "all":
            names = list(TOOLS)
        outside = [n for n in asked if n not in names]
        if outside:
            sys.exit("--names names tools not in --tools: %s" % ", ".join(outside))
        names = [n for n in names if n in asked]
    changed = None
    if mode == "changed":
        if not o["base"]:
            sys.exit("--select changed needs --base")
        changed = changed_lines(src, o["base"])
        print("changed since %s: %d files" % (o["base"], len(changed)))
    matrix = [{"tool": "lists", "shard": 0, "of": 1}]
    selection = {"mode": mode, "base": o["base"], "tools": {}}
    chosen_by, every_by = {}, {}
    for tool in names:
        t = TOOLS[tool]
        if not os.path.exists(os.path.join(src, t["script"])) or (t["list"] and
                                                                   not os.path.exists(os.path.join(src, t["list"]))):
            print("::notice::%s is not on this ref; mutation tool %s skipped" % (t["script"], tool))
            continue
        if mode == "names" and t.get("whole"):
            sys.exit("%s generates and runs its mutants as one set: no names" % tool)
        try:
            every = list_names(src, tool)
            chosen = select_changed(src, tool, changed) if mode == "changed" else every
            if mode == "changed" and tests_changed(tool, changed):
                print("%s: its tests changed (%s): every mutant" % (tool, ", ".join(tests_changed(tool, changed))))
        except (SystemExit, Exception) as e:   # a broken list: reported by the list check and the shard
            print("::warning::%s: cannot list its mutants (%s); one shard of everything" % (tool, e))
            every, chosen = [None], None
        if mode == "names":
            if chosen is None:
                sys.exit("%s: cannot list its mutants, so no names can be chosen" % tool)
            missing = [n for n in asked[tool] if n not in every]
            if missing:
                sys.exit("%s has no mutant named: %s" % (tool, ", ".join(missing)))
            chosen = [n for n in every if n in asked[tool]]
        chosen_by[tool], every_by[tool] = chosen, every
    # A signing rule only the node tests can kill counts as killed only if its
    # node mutant runs in the same run and is killed (the summary checks): so
    # the node mutants of the chosen rules are chosen too.
    if chosen_by.get("signing-rules") and os.path.exists(os.path.join(src, TOOLS["node"]["script"])):
        try:
            covered = signing_rule_covered(src)
        except Exception as e:
            print("::warning::cannot match signing rules with node mutants (%s)" % e)
            covered = {}
        need = [covered[r] for r in chosen_by["signing-rules"] if r in covered]
        if need:
            if "node" not in chosen_by:
                chosen_by["node"], every_by["node"] = [], list_names(src, "node")
            have = chosen_by["node"]
            if have is not None:
                add = [n for n in need if n not in have]
                chosen_by["node"] = [n for n in every_by["node"] if n in have or n in add]
                if add:
                    print("node: added %s, the node mutants that kill signing rules" % ", ".join(add))
    for tool in [n for n in TOOLS if n in chosen_by]:
        t, chosen, every = TOOLS[tool], chosen_by[tool], every_by[tool]
        if chosen is not None and not chosen:
            print("%s: no mutant selected" % tool)
            continue
        selection["tools"][tool] = chosen
        count = len(chosen) if chosen is not None else 1
        if t.get("whole"):
            n = 1
        else:
            # A shard of a selection is as large as a shard of the whole list.
            per = max(1, math.ceil(len(every) / (shards or t["shards"])))
            n = max(1, min(shards or t["shards"], math.ceil(count / per)))
        for s_ in range(n):
            matrix.append({"tool": tool, "shard": s_, "of": n})
        print("%s: %d of %d mutants, %d shards" % (tool, count, len(every), n))
    if len(matrix) > MAX_MATRIX:
        sys.exit("%d mutation jobs: GitHub runs at most %d in one matrix; lower --shards" % (len(matrix), MAX_MATRIX))
    if o["selection"]:
        with open(o["selection"], "w") as f:
            json.dump(selection, f, indent=1)
    out_line("mutation", json.dumps({"include": matrix}, separators=(",", ":")))
    out_line("mutation_count", str(len(matrix)))


# --- the list check ------------------------------------------------------------

def signing_rule_covered(src):
    """{rule: node mutant}: the signing rules whose exact text is also a
    mutant of tests/node/mutants.txt that is not triaged there, so a node test
    must kill it (tools/signing-mutants.py says so for such a rule: the
    signing tests cannot see it)."""
    mod = signing_module(src)
    node = os.path.join(src, TOOLS["node"]["list"])
    if not os.path.exists(node):
        return {}
    triaged = set()
    for lst in list_files(src, TOOLS["node"]["list"]):
        for line in open(os.path.join(src, lst), encoding="utf-8"):
            m = re.match(r"^# (?:equivalent|untested) ([^:\s]+):", line)
            if m:
                triaged.add(m.group(1))
    out = {}
    entries = [e for e in list_entries(src, "node") if "error" not in e]
    for rule, (old, new) in mod.RULES.items():
        for e in entries:
            if e["path"] == SIGNING_FILE and e["old"] == old and e["name"] not in triaged:
                out[rule] = e["name"]
    return out


def cmd_lists(args):
    src, out = os.path.abspath(args[0]), os.path.abspath(args[1])
    os.makedirs(out, exist_ok=True)
    start = time.time()
    bad, checked, lines = [], 0, []
    for tool, t in TOOLS.items():
        if not os.path.exists(os.path.join(src, t["script"])):
            lines.append("%-14s not on this ref" % tool)
            continue
        n0 = len(bad)
        try:
            if t["list"]:
                if not os.path.exists(os.path.join(src, t["list"])):
                    lines.append("%-14s no list on this ref" % tool)
                    continue
                entries = list_entries(src, tool)
                seen = {}
                for e in entries:
                    checked += 1
                    if "error" in e:
                        bad.append((tool, e["name"], "%s:%d: %s" % (e["list"], e["line"], e["error"])))
                        continue
                    if e["name"] in seen:
                        bad.append((tool, e["name"], "%s:%d: the name is used again (first at %s)" %
                                    (e["list"], e["line"], seen[e["name"]])))
                    seen.setdefault(e["name"], "%s:%d" % (e["list"], e["line"]))
                    where = locate(src, e["path"], e["old"], e["nth"])
                    if not isinstance(where, tuple):
                        bad.append((tool, e["name"], "%s:%d: %s" % (e["list"], e["line"], where)))
                lines.append("%-14s %d listed, %d do not apply" % (tool, len(entries), len(bad) - n0))
            elif tool == "signing-rules":
                variants = signing_module(src).rule_variants(src)
                for name, rel, _ in variants:
                    checked += 1
                    if rel is None:
                        bad.append((tool, name, "its RULE: marker is not on exactly one line of %s, or the line "
                                    "lacks the rule's text" % SIGNING_FILE))
                covered = signing_rule_covered(src)
                lines.append("%-14s %d rules, %d do not apply; killed at node level only: %s" % (
                    tool, len(variants), len(bad) - n0,
                    ", ".join("%s (node mutant %s)" % kv for kv in sorted(covered.items())) or "none"))
            elif tool == "lobby":
                try:
                    named = [j for j in lobby_jobs(src) if j[1] < 0]
                except SystemExit as e:   # the tool's own check: a named mutant that does not apply once
                    bad.append((tool, "named", str(e.code)))
                    named = []
                checked += len(named)
                lines.append("%-14s %d named mutants, %d do not apply" % (tool, len(named), len(bad) - n0))
            else:
                lines.append("%-14s generates its mutants from the code" % tool)
        except Exception as e:
            bad.append((tool, "-", "cannot read its mutants: %s: %s" % (type(e).__name__, e)))
            lines.append("%-14s cannot read its mutants" % tool)
    for b in bad:
        lines.append("NOT APPLIED %s %s: %s" % b)
    lines.append("%d listed mutants checked, %d do not apply" % (checked, len(bad)))
    text = "\n".join(lines) + "\n"
    print(text, end="")
    with open(os.path.join(out, "log.txt"), "w") as f:
        f.write(text)
    open(os.path.join(out, "survivors.txt"), "w").close()
    write_result(out, name="lists (every listed mutant applies)", kind="mutation", tool="lists", shard=0, of=1,
                 status="ok" if not bad else "failed", exit=0 if not bad else 1, mutants=checked, survivors=0,
                 seconds=round(time.time() - start))
    return 0 if not bad else 1


# --- running with a log and a deadline -----------------------------------------

def run_logged(cmd, log, deadline, cwd=None, env=None):
    """Run cmd, copying its output to the console and to log. Returns its exit
    code, or None if it was stopped at the deadline."""
    log.write("$ %s\n" % " ".join(cmd))
    log.flush()
    p = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         start_new_session=True)

    def pump():
        for line in iter(p.stdout.readline, b""):
            sys.stdout.buffer.write(line)
            sys.stdout.flush()
            log.write(line.decode(errors="replace"))
            log.flush()

    reader = threading.Thread(target=pump, daemon=True)
    reader.start()
    try:
        p.wait(timeout=max(1, deadline - time.time()))
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        reader.join(10)
        log.write("\nSTOPPED: the shard's time budget ran out\n")
        log.flush()
        return None
    reader.join()
    return p.returncode


def write_result(out, **fields):
    with open(os.path.join(out, "result.json"), "w") as f:
        json.dump(fields, f, indent=1, sort_keys=True)


def parse_opts(args, opts):
    rest, pos = list(args), []
    while rest:
        a = rest.pop(0)
        if a == "--":
            pos.extend(rest)
            break
        if a.startswith("--") and a[2:] in opts:
            kind = opts[a[2:]]
            opts[a[2:]] = True if kind is False else type(kind)(rest.pop(0))
        else:
            pos.append(a)
    return pos, opts


# --- the queue: one deep-checks run at a time ------------------------------------

def queue_ahead(runs, me, event):
    """The open deep-checks runs run ME (of EVENT) waits for, from RUNS (gh run
    list --json databaseId,status,event,headBranch,startedAt).

    The nightly run has a lane of its own: a schedule run waits for no one, so
    it always runs, beside at most the one run already going. Every other run
    waits for any open schedule run, and for every open run whose attempt
    started before its own (startedAt, then the run id). startedAt is the
    start of the run's latest attempt, so a re-run of an old run queues as a
    new run would, behind the runs already waiting. The order is total and
    the schedule run waits for nothing, so no two runs wait for each other.
    Raises ValueError if ME is not in RUNS."""
    if event == "schedule":
        return []
    mine = [r for r in runs if r.get("databaseId") == me]
    if not mine:
        raise ValueError("run %s is not among the deep-checks runs listed" % me)
    key = (mine[0].get("startedAt") or "", me)
    return [r for r in runs
            if r.get("databaseId") != me and r.get("status") != "completed"
            and (r.get("event") == "schedule" or ((r.get("startedAt") or "", r.get("databaseId")) < key))]


def list_runs(repo):
    """The latest 200 deep-checks runs, or None if gh fails."""
    r = subprocess.run(["gh", "run", "list", "-R", repo, "--workflow", "deep-checks.yml", "--limit", "200",
                        "--json", "databaseId,status,event,headBranch,startedAt"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        return None
    try:
        return json.loads(r.stdout)
    except ValueError:
        return None


def cmd_queue(args):
    _, o = parse_opts(args, {"repo": "", "run-id": "", "event": "", "minutes": 270, "poll": 60})
    me, event = int(o["run-id"]), o["event"]
    if event == "schedule":
        print("the nightly run's own lane: it does not wait (every other run waits for it)")
        return 0
    errors, start, ahead, last = 0, time.time(), [], None
    while True:
        runs = list_runs(o["repo"])
        try:
            ahead = None if runs is None else queue_ahead(runs, me, event)
        except ValueError as e:
            print(e)
            ahead = None
        if ahead is None:
            errors += 1
            if errors >= 10:
                print("::warning::cannot list the deep-checks runs (10 tries); starting without waiting")
                return 0
        else:
            errors = 0
            if not ahead:
                waited = round((time.time() - start) / 60)
                print("no earlier deep-checks run is open" + (" (waited %d min)" % waited if waited else ""))
                step = os.environ.get("GITHUB_STEP_SUMMARY")
                if step and waited:
                    with open(step, "a") as f:
                        f.write("Waited %d min for the earlier deep-checks runs\n" % waited)
                return 0
            line = "waiting for the earlier deep-checks runs: " + ", ".join(
                "%s %s %s %s" % (r.get("databaseId"), r.get("event"), r.get("headBranch"), r.get("status"))
                for r in ahead)
            if line != last:   # only when the queue ahead changes
                print(line, flush=True)
                last = line
        if time.time() - start >= o["minutes"] * 60:
            print("::error::earlier deep-checks runs still open after %d min (%s); dispatch this one again later" % (
                o["minutes"], ", ".join(str(r.get("databaseId")) for r in ahead or [])))
            return 1
        time.sleep(o["poll"])


def cmd_run(args):
    pos, o = parse_opts(args, {"budget": 330})
    name, out, cmd = pos[0], pos[1], pos[2:]
    os.makedirs(out, exist_ok=True)
    start = time.time()
    with open(os.path.join(out, "log.txt"), "a") as log:
        rc = run_logged(cmd, log, start + o["budget"] * 60)
    status = "timeout" if rc is None else ("ok" if rc == 0 else "failed")
    write_result(out, name=name, kind="run", status=status, exit=rc, seconds=round(time.time() - start))
    return 0 if rc == 0 else 1


# --- mutation shards --------------------------------------------------------------

def prepare(src, work, kind, log, deadline, jobs):
    """Returns the build directory the tool needs (or None)."""
    if kind is None:
        return None
    build = os.path.join(work, "build")
    if run_logged(["cmake", "-S", src, "-B", build] + CONFIGURE, log, deadline) != 0:
        sys.exit("configure failed")
    if kind == "secp":
        target = ["--target", "secp256k1"]
    elif kind == "full":
        target = []
    elif isinstance(kind, list):
        target = ["--target"] + kind
    else:
        return build
    if run_logged(["cmake", "--build", build, "-j", str(jobs)] + target, log, deadline) != 0:
        sys.exit("the build the tool needs failed")
    return build


def signing_runs(src):
    """The targets tools/signing-mutants.py rebuilds for each variant, and the
    programs it runs, as it names them."""
    text = open(os.path.join(src, TOOLS["signing"]["script"]), encoding="utf-8").read()
    m = re.search(r'"cmake", "--build", build, "--target",((?:\s*"[\w.-]+",?)+)\s*\]', text)
    targets = re.findall(r'"([\w.-]+)"', m.group(1)) if m else []
    m = re.search(r"for exe, a in \((.*?)\):", text, re.S)
    exes = re.findall(r'\("([\w.-]+)",', m.group(1)) if m else []
    return targets or SIGNING_TARGETS, exes or targets or SIGNING_TARGETS


def prepare_signing(src, work, log, deadline, jobs):
    """One copy of SRC and one build per worker, as signing-mutants-run.sh
    makes them; then the unmutated tests must pass (otherwise every variant
    would count as killed)."""
    targets, exes = signing_runs(src)
    builds, secp = [], None
    for i in range(1, jobs + 1):
        w = os.path.join(work, "w%d" % i)
        wsrc, wbuild = os.path.join(w, "src"), os.path.join(w, "build")
        shutil.copytree(src, wsrc, ignore=shutil.ignore_patterns(".git", "build*"), symlinks=True)
        cfg = ["cmake", "-S", wsrc, "-B", wbuild] + CONFIGURE
        if secp:
            cfg.append("-DFETCHCONTENT_SOURCE_DIR_SECP256K1-ZKP=" + secp)
        if run_logged(cfg, log, deadline) != 0:
            sys.exit("configure failed")
        if not secp:
            secp = os.path.join(wbuild, "_deps", "secp256k1-zkp-src")
        if run_logged(["cmake", "--build", wbuild, "-j", str(jobs), "--target"] + targets, log, deadline) != 0:
            sys.exit("the signing tests do not build")
        builds.append(wbuild)
    env = dict(os.environ, GZ_STOP_ON_FAIL="1")
    for exe in exes:
        rc = run_logged([os.path.join(builds[0], exe)], log, deadline, env=env)
        if rc != 0:
            sys.exit("baseline: %s fails before any variant (exit %s)" % (exe, rc))
    log.write("baseline: every test passes (%s)\n" % ", ".join(exes))
    return builds


def survivors_of(tool, text):
    t = TOOLS[tool]
    rx = re.compile(t["survivor"])
    out = []
    for line in text.splitlines():
        m = rx.match(line)
        if not m:
            continue
        for name in (m.group(1).split() if t.get("split") else [m.group(1).strip()]):
            if name not in out:
                out.append(name)
    return out


def read_selection(path, tool):
    """The names the plan chose for TOOL (None: every mutant)."""
    if not path:
        return None
    with open(path) as f:
        sel = json.load(f)
    if tool not in sel.get("tools", {}):
        sys.exit("the selection has no entry for %s" % tool)
    return sel.get("mode", "all"), sel["tools"][tool]


def cmd_mutate(args):
    pos, o = parse_opts(args, {"budget": 330, "jobs": os.cpu_count() or 2, "selection": ""})
    if pos[1] == "lists":
        return cmd_lists([pos[0], pos[4]])
    tool, shard, of, out = pos[1], int(pos[2]), int(pos[3]), os.path.abspath(pos[4])
    start = time.time()
    try:
        return mutate(os.path.abspath(pos[0]), tool, shard, of, out, o)
    except (SystemExit, Exception) as e:   # preparation failed (or the list cannot be read): still a result
        if isinstance(e, SystemExit) and e.code in (None, 0):
            raise
        code = e.code if isinstance(e, SystemExit) else "%s: %s" % (type(e).__name__, e)
        e = SystemExit(code)
        print("FAILED before the run: %s" % e.code)
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, "log.txt"), "a") as log:
            log.write("\nFAILED before the run: %s\n" % e.code)
        open(os.path.join(out, "survivors.txt"), "a").close()
        write_result(out, name="%s %d/%d" % (tool, shard + 1, of), kind="mutation", tool=tool, shard=shard, of=of,
                     status="broken", exit=None, mutants=None, survivors=0, seconds=round(time.time() - start),
                     note="the runner ran no mutant: FAILED before the run: %s" % e.code)
        return 1


def mutate(src, tool, shard, of, out, o):
    jobs = o["jobs"]
    os.makedirs(out, exist_ok=True)
    start = time.time()
    deadline = start + o["budget"] * 60
    work = os.path.join(os.environ.get("RUNNER_TEMP", "/tmp"), "mut-%s-%d" % (tool, shard))
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    py = [sys.executable, "-I"]
    if tool not in TOOLS:
        sys.exit("unknown mutation tool %s" % tool)
    t = TOOLS[tool]
    env = dict(os.environ)
    survivors_file = None
    sel = read_selection(o["selection"], tool)
    mode, chosen = sel if sel else ("all", None)
    every = list_names(src, tool)
    if chosen is None:
        chosen = every
    names = shard_of(chosen, shard, of) if not t.get("whole") else list(chosen)
    if not names:
        write_result(out, name="%s %d/%d" % (tool, shard + 1, of), kind="mutation", tool=tool, shard=shard,
                     of=of, status="ok", exit=0, mutants=0, survivors=0, seconds=0)
        open(os.path.join(out, "survivors.txt"), "w").close()
        print("no mutants in this shard")
        return 0
    # The tool's own full-run checks (node: triage lines with no mutant) hold
    # only when it is given no names: a full run shards with its own --shard.
    own_shard = t.get("own_shard") and mode == "all" and chosen == every
    script = os.path.join(src, t["script"])
    with open(os.path.join(out, "log.txt"), "w") as log:
        log.write("%s shard %d of %d: %d mutants (%s)\n" % (tool, shard + 1, of, len(names), mode))
        if tool in ("signing", "signing-rules"):
            builds = prepare_signing(src, work, log, deadline, jobs)
            nf = os.path.join(work, "names.txt")
            with open(nf, "w") as f:
                f.write("".join(n + "\n" for n in names))
            cmd = py + [script, "rules" if tool == "signing-rules" else "mutants", src] + builds + ["--names", nf]
        elif tool == "lobby":
            build = prepare(src, work, "secp", log, deadline, jobs)
            keep = set(names)
            again = os.path.join(work, "shard.txt")
            with open(again, "w") as f:
                for j in lobby_jobs(src):
                    if lobby_key(j) in keep:
                        f.write("SURVIVED %s | -\n" % lobby_key(j))
            env["MUT_AGAIN"] = again
            outdir = os.path.join(work, "out")
            secp_src = os.path.join(build, "_deps", "secp256k1-zkp-src")
            secp_lib = os.path.join(build, "_deps", "secp256k1-zkp-build", "src", "libsecp256k1.a")
            cmd = py + [script, src, secp_src, secp_lib, outdir, str(jobs)]
            survivors_file = os.path.join(outdir, "results.txt")
        elif tool == "journal":
            build = prepare(src, work, "full", log, deadline, jobs)
            wdir = os.path.join(work, "w")
            cmd = py + [script, src, build, wdir, str(jobs)]
            survivors_file = None   # it prints its survivors; results.txt is kept below
        else:
            build = prepare(src, work, t["prep"], log, deadline, jobs)
            fill = {"{src}": src, "{work}": os.path.join(work, "w"), "{build}": build or "", "{jobs}": str(jobs)}
            cmd = py + [script] + [a.replace("{build}", build or "") if "{build}/" in a else fill.get(a, a)
                                   for a in t["cmd"]]
            cmd += ["--shard", "%d/%d" % (shard, of)] if own_shard else names
        rc = run_logged(cmd, log, deadline, cwd=work, env=env)
    if tool == "journal" and os.path.exists(os.path.join(work, "w", "results.txt")):
        shutil.copy(os.path.join(work, "w", "results.txt"), os.path.join(out, "results.txt"))
    log_text = open(os.path.join(out, "log.txt"), errors="replace").read()
    text = log_text
    if survivors_file:
        if os.path.exists(survivors_file):
            shutil.copy(survivors_file, os.path.join(out, "results.txt"))
            text = open(survivors_file, errors="replace").read()
        else:
            text = ""
    surv = survivors_of(tool, text)
    note = ""
    if tool == "signing-rules":
        # A rule only the node tests can kill is set aside only if its node
        # mutant is chosen in this run; the summary then requires a node shard
        # to have killed it (covered.txt), and counts the rule a survivor if not.
        covered = signing_rule_covered(src)
        sel_tools = {}
        if o["selection"]:
            with open(o["selection"]) as f:
                sel_tools = json.load(f).get("tools", {})
        running = (lambda m: "node" in sel_tools and (sel_tools["node"] is None or m in sel_tools["node"]))
        aside = [x for x in surv if x in covered and running(covered[x])]
        if aside:
            note = "killed at node level only, if the node shard kills it: " + ", ".join(
                "%s (node mutant %s)" % (x, covered[x]) for x in aside)
            log_text += "\n" + note + "\n"
            with open(os.path.join(out, "log.txt"), "a") as log:
                log.write("\nNOTE " + note + "\n")
            with open(os.path.join(out, "covered.txt"), "w") as f:
                f.write("".join("%s\t%s\n" % (x, covered[x]) for x in aside))
        surv = [x for x in surv if x not in aside]
    with open(os.path.join(out, "survivors.txt"), "w") as f:
        f.write("".join("%s\t%s\n" % (tool, s) for s in surv))
    problems = other_problems(log_text + "\n" + text, t.get("generated", False))
    # A tool that passes may still print untriaged survivors (one that only
    # reports them, such as signing-mutants.py or the journal's).
    broken = None
    if rc is not None and rc != 0 and not surv:
        broken = broken_runner(log_text + "\n" + text) or broken_runner(tool_output(log_text), names)
    if broken:
        note = ("the runner ran no mutant: " + broken + ("; " + note if note else ""))
    if rc is None:
        status = "timeout"
    elif broken:
        status = "broken"
    elif problems or (rc != 0 and not surv):
        status = "failed"
    elif surv:
        status = "survivors"
    else:
        status = "ok"
    write_result(out, name="%s %d/%d" % (tool, shard + 1, of), kind="mutation", tool=tool, shard=shard, of=of,
                 status=status, exit=rc, mutants=len(names), survivors=len(surv), seconds=round(time.time() - start),
                 note=note)
    return {"ok": 0, "survivors": SURVIVORS_ONLY}.get(status, 1)


# A mutation tool's lines that report something other than a survivor: a
# mutant that did not apply or build, a failing baseline, a crash. The
# patterns are the tools' own verdict words (see each tool's prints). For a
# tool that makes its own operator mutants, one that does not compile is an
# ordinary result (GENERATED_OK).
PROBLEMS = re.compile(
    r"^\s*(BAD\b|BROKEN\b|NOBUILD\b|NO BUILD\b|NO-COMPILE\b|BAD-LIST\b|INVALID\b|NOT APPLIED\b|not applicable:|"
    r"MISSING\b|BASELINE FAILS|baseline:|Traceback|FAIL:|configure failed|the unmutated|STOPPED:|invalid |"
    r"ORPHAN\b|STALE\b|COMPILE\b|FAILED before)"
    r"|\b(BAD MUTANT|no build|BAD-MUTANT|does-not-compile|no-compile|marker-missing|bad-list|no-link|"
    r"does not apply|does not compile|fails before any mutant)\b|\b[1-9][0-9]* not applied\b",
    re.M)
GENERATED_OK = ("no-compile", "build-error", "invalid")
# A runner that ran no mutant at all: its preparation failed, or the unmutated
# code does not build or pass (each tool's own words). Such a shard is
# "broken", not "failed": it proves nothing about any mutant, and the summary
# names it at the top and fails (job storagefix: the storage runner's baseline
# stopped linking on 2026-12-09 and its red shards went unseen for a week
# among the nightly run's other failures, while the summary job stayed green).
BROKEN = re.compile(
    r"^\s*(?:FAILED before the run|FAIL: the unmutated|FAIL: cannot read|BASELINE FAILS|baseline build failed|"
    r"baseline: test .* fails without any mutant|baseline: .* does not (?:build|link|compile))"
    r"|\bthe unmutated (?:code|tests?|tree|build|journal) (?:does not|do not|fails?)\b"
    r"|\bfails on the unmutated\b", re.M)


def broken_runner(text, names=None):
    """The first line of TEXT saying the runner ran no mutant (BROKEN), or
    None. With NAMES (the shard's mutants) and TEXT the tool's own output, a
    crash (a Python traceback) before any of them was named counts too: the
    journal tool once died compiling its common objects."""
    m = BROKEN.search(text)
    if m:
        end = text.find("\n", m.start())
        return text[text.rfind("\n", 0, m.start()) + 1:end if end >= 0 else len(text)].strip()[:300]
    if names and "Traceback (most recent call last)" in text and not any(n in text for n in names):
        last = [l.strip() for l in text.splitlines() if l.strip()]
        return ("crashed before any mutant: " + (last[-1] if last else "?"))[:300]
    return None


def tool_output(log_text):
    """The part of a shard's log the tool itself wrote: after the last
    command line run_logged wrote ("$ ...")."""
    i = log_text.rfind("\n$ ")
    if i < 0:
        return log_text if log_text.startswith("$ ") else ""
    j = log_text.find("\n", i + 1)
    return log_text[j + 1:] if j >= 0 else ""
SURVIVORS_ONLY = 3


def other_problems(text, generated=False):
    for m in PROBLEMS.finditer(text):
        line = text[text.rfind("\n", 0, m.start()) + 1:text.find("\n", m.start())]
        if line.startswith("baseline: every test passes"):
            continue
        if generated and m.group(0).strip() in GENERATED_OK:
            continue
        return True
    return False


# --- CTest shards -------------------------------------------------------------------

def ctest_info(build):
    return json.loads(subprocess.run(["ctest", "--test-dir", build, "--show-only=json-v1"], check=True,
                                     capture_output=True, text=True).stdout)


def cmd_tests(args):
    pos, o = parse_opts(args, {"compiled": False})
    build, shard, of = os.path.abspath(pos[0]), int(pos[1]), int(pos[2])
    names = []
    for t in ctest_info(build).get("tests", []):
        cmd = t.get("command") or []
        if o["compiled"] and (not cmd or not os.path.abspath(cmd[0]).startswith(build + os.sep)):
            continue
        names.append(t["name"])
    mine = shard_of(sorted(names), shard, of)
    print("^(%s)$" % "|".join(re.escape(n) for n in mine) if mine else "")


IMPORT_RX = re.compile(r"^[ \t]*(?:from[ \t]+([A-Za-z_][\w.]*)[ \t]+import\b|import[ \t]+([A-Za-z_][\w., \t]*))", re.M)


def needs_node(script, src, seen=None):
    """1 if test script `script` (a .py under src) needs a Bitcoin Core node: it reads GZ_BITCOIN_BIN itself, or
    a module it imports from its own folder does (tower_regtest_late reads it through regtest_tower; recoverfix).
    0 for an opt-in live test (GZ_LIVE_TESTS: the public signet, never a regtest run), and for anything else."""
    seen = set() if seen is None else seen
    path = os.path.abspath(script)
    if path in seen or not path.startswith(src + os.sep) or not os.path.isfile(path):
        return 0
    seen.add(path)
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    if "GZ_LIVE_TESTS" in text:
        return 0
    if "GZ_BITCOIN_BIN" in text:
        return 1
    for m in IMPORT_RX.finditer(text):
        names = [m.group(1)] if m.group(1) else [x.strip().split()[0] for x in m.group(2).split(",") if x.strip()]
        for n in names:
            if needs_node(os.path.join(os.path.dirname(path), n.split(".")[0] + ".py"), src, seen):
                return 1
    return 0


def regtest_names(tests, src):
    """The names of the ctest tests (ctest_info's list) whose .py script needs a node (needs_node), sorted."""
    names = []
    for t in tests:
        if any(a.endswith(".py") and needs_node(a, src) for a in t.get("command") or []):
            names.append(t["name"])
    return sorted(names)


def cmd_regtest_tests(args):
    build, src = os.path.abspath(args[0]), os.path.abspath(args[1])
    names = regtest_names(ctest_info(build).get("tests", []), src)
    print("^(%s)$" % "|".join(re.escape(n) for n in names) if names else "")


# --- summary ----------------------------------------------------------------------------

# Every job the summary waits for: its id in the workflow, how GitHub names it
# (a matrix job's name goes on after the prefix), and the plan's output that
# asks for it. tests/tools/test_deep_checks_summary.py holds this table to the
# workflow, so a job added there cannot be left out here.
SUMMARY_JOBS = (
    ("plan", "plan", None),
    ("fuzz-build", "fuzz (build)", "run_fuzz"),
    ("fuzz", "fuzz (", "run_fuzz"),
    ("onion-diff", "onion differential", "run_fuzz"),
    ("mutation", "mutation (", "mutation_count"),
    ("valgrind-ctime", "valgrind (constant time)", "run_valgrind"),
    ("valgrind", "valgrind (", "run_valgrind"),
    ("openssl-msan", "msan (OpenSSL)", "run_msan"),
    ("msan", "msan (", "run_msan"),
    ("tsan", "sanitizers (chain workers under TSan)", "run_sanitizers"),
    ("sanitizers", "sanitizers (", "run_sanitizers"),
    ("regtest", "regtest (", "run_regtest"),
    ("diag-overhead", "diag overhead (", "report"),
    ("diag-off-wallclock", "diag OFF wall clock (", "report"),
)
DEADLINE_STEP = "The nightly run's deadline"   # the first step of every timed job: it refuses to start late


def job_id(name):
    """The workflow's id of the job GitHub calls NAME (the more exact names come first), or None."""
    for jid, prefix, _ in SUMMARY_JOBS:
        if name == prefix or (prefix.endswith("(") and name.startswith(prefix)):
            return jid
    return None


def job_due(jid, plan, event):
    """Did the plan ask for this job? Only its plain "no" counts: anything unknown is due."""
    key = {j: k for j, _, k in SUMMARY_JOBS}.get(jid)
    if key == "report":   # the two diagnostic reports: every nightly run, and a dispatch of everything
        return event != "pull_request" and (event != "workflow_dispatch" or plan.get("suite") == "all")
    return plan.get(key) not in ("false", "0") if key else True


def job_verdicts(needs, jobs, results, event):
    """(red, not_due): the due jobs that did not succeed as (name, why), and the names of those not due.
    NEEDS decides (GitHub's own result of each job id); JOBS names a matrix's shards and says why. A red
    job id that JOBS does not explain is named by its id, so a failed lookup hides nothing."""
    plan = needs.get("plan", {}).get("outputs") or {}
    planned = needs.get("plan", {}).get("result") == "success"
    shards = {"mutation (%s %s)" % (r.get("tool"), r.get("shard")): r for r in results if r.get("kind") == "mutation"}
    red, not_due, explained = [], [], set()
    for j in jobs:
        name, end, failed = j.get("name", ""), j.get("conclusion"), j.get("failed") or []
        jid = job_id(name)
        if name == "summary" or end in ("success", "skipped"):   # a skipped job: by its id, below
            continue
        r = shards.get(name, {})
        if any(f.startswith(DEADLINE_STEP) for f in failed):
            why = "did not start: the nightly deadline was near"
        elif r.get("status") == "survivors":
            why = "failed: %s of %s mutants survived" % (r.get("survivors"), r.get("mutants"))
        elif r.get("status") == "timeout":
            why = "failed: its time budget ran out before its %s mutants were done" % r.get("mutants")
        elif end == "failure":
            why = "failed" + (": " + "; ".join(failed) if failed else "")
        else:
            why = {"cancelled": "cancelled", "timed_out": "timed out", None: "did not finish"}.get(end, str(end))
        red.append((name, why))
        explained.add(jid)
    for jid, v in needs.items():
        end = v.get("result")
        if end == "success" or jid in explained:
            continue
        if end != "skipped":
            red.append((jid, {"failure": "failed", "cancelled": "cancelled"}.get(end, str(end))))
        elif not planned:
            red.append((jid, "did not start: the plan did not succeed"))
        elif job_due(jid, plan, event):
            red.append((jid, "did not start: skipped, though the plan asked for it"))
        else:
            not_due.append(jid)
    return red, not_due


def cmd_summary(args):
    pos, o = parse_opts(args, {"needs": "", "jobs": "", "event": ""})
    src, out = pos[0], pos[1]
    os.makedirs(out, exist_ok=True)
    needs = {}
    if o["needs"]:
        with open(o["needs"]) as f:
            needs = json.load(f)
    jobs = []
    if o["jobs"] and os.path.exists(o["jobs"]):
        with open(o["jobs"]) as f:
            jobs = [json.loads(l) for l in f if l.strip()]
    results, survivors, covered, node_killed = [], [], [], set()
    for root, _, files in os.walk(src):
        if "covered.txt" in files:
            with open(os.path.join(root, "covered.txt")) as f:
                covered.extend(tuple(l.rstrip("\n").split("\t")) for l in f if l.strip())
        if "log.txt" in files and os.path.basename(root).startswith("deep-mutation-node-"):
            with open(os.path.join(root, "log.txt"), errors="replace") as f:
                node_killed.update(m.group(1) for m in re.finditer(r"^killed\s+(\S+)", f.read(), re.M))
        if "result.json" in files:
            with open(os.path.join(root, "result.json")) as f:
                r = json.load(f)
            r["artifact"] = os.path.relpath(root, src)
            results.append(r)
        if "survivors.txt" in files:
            with open(os.path.join(root, "survivors.txt"), errors="replace") as f:
                survivors.extend(l.rstrip("\n") for l in f if l.strip())
    unproven = [(r, m) for r, m in covered if m not in node_killed]
    for r, m in unproven:
        survivors.append("signing-rules\t%s (its node mutant %s was not killed in this run)" % (r, m))
    results.sort(key=lambda r: (r.get("kind", ""), r.get("tool", ""), r.get("name", "")))
    bad = [r for r in results if r.get("status") != "ok"]
    red, not_due = job_verdicts(needs, jobs, results, o["event"])
    lines = ["# Deep checks", ""]
    only = [r for r in bad if r.get("status") == "survivors"]
    broken = [r for r in results if r.get("status") == "broken"]
    if broken:
        tools = sorted({r.get("tool") or r.get("name") for r in broken})
        lines += ["**BROKEN RUNNERS: %s ran no mutant at all.** Their lists are untested until the runner is fixed "
                  "(the summary fails):" % ", ".join(tools), ""]
        lines += ["- %s: %s" % (r.get("name"), r.get("note") or "no reason recorded") for r in broken] + [""]
        for t in tools:   # an annotation on the run's page, not only in the table
            first = next(r for r in broken if (r.get("tool") or r.get("name")) == t)
            print("::error title=broken mutation runner %s::%s" % (t, (first.get("note") or "")[:200]))
    lines.append("%d shards: %d ok, %d with surviving mutants only, %d failed or stopped (%d of them broken "
                 "runners); %d surviving mutants." % (len(results), len(results) - len(bad), len(only),
                                                      len(bad) - len(only), len(broken), len(survivors)))
    if red:
        lines += ["", "**RED: %d jobs that were due did not succeed** (the summary fails):" % len(red), ""]
        lines += ["- %s: %s" % x for x in red]
        print("::error title=%d due jobs did not succeed::%s" % (len(red), ", ".join(n for n, _ in red)[:900]))
    if not_due:
        lines += ["", "Not due %s: %s." % ("tonight" if o["event"] == "schedule" else "in this run", ", ".join(not_due))]
    lines += ["", "| Shard | Status | Exit | Mutants | Survivors | Minutes |", "|---|---|---|---|---|---|"]
    for r in results:
        lines.append("| %s | %s | %s | %s | %s | %.0f |" % (
            r.get("name"), r.get("status"), r.get("exit"), "" if r.get("mutants") is None else r.get("mutants"),
            "" if r.get("kind") != "mutation" else r.get("survivors"), (r.get("seconds") or 0) / 60.0))
    notes = [r for r in results if r.get("note")]
    if notes:
        lines += ["", "## Notes", ""] + ["- %s: %s" % (r.get("name"), r.get("note")) for r in notes]
    if covered:
        lines += ["", "## Signing rules killed only by node tests", ""] + [
            "- %s: node mutant %s %s" % (r, m, "killed" if m in node_killed else "**not killed in this run: a survivor**")
            for r, m in covered]
    if survivors:
        lines += ["", "## Surviving mutants", "", "```"] + sorted(survivors) + ["```"]
    if needs:
        lines += ["", "## Jobs", ""] + ["- %s: %s" % (k, v.get("result")) for k, v in needs.items()]
    text = "\n".join(lines) + "\n"
    with open(os.path.join(out, "summary.md"), "w") as f:
        f.write(text)
    with open(os.path.join(out, "survivors.txt"), "w") as f:
        f.write("".join(s + "\n" for s in sorted(survivors)))
    with open(os.path.join(out, "results.json"), "w") as f:
        json.dump(results, f, indent=1, sort_keys=True)
    step = os.environ.get("GITHUB_STEP_SUMMARY")
    if step:
        with open(step, "a") as f:
            f.write(text)
    print(text)
    return 1 if unproven or broken or red else 0


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, args = sys.argv[1], sys.argv[2:]
    fn = {"plan": cmd_plan, "lists": cmd_lists, "mutate": cmd_mutate, "tests": cmd_tests,
          "regtest-tests": cmd_regtest_tests, "run": cmd_run, "summary": cmd_summary,
          "queue": cmd_queue}.get(cmd)
    if not fn:
        sys.exit(__doc__)
    return fn(args) or 0


if __name__ == "__main__":
    sys.exit(main())
