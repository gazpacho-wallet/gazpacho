#!/usr/bin/env python3
"""Helper for .github/workflows/deep-checks.yml (docs/notes/ci.md, "Deep checks").

The workflow checks out the branch under test as SRC and this file from the
workflow's own commit, so a branch made before this file existed can still be
checked. Every command writes into OUT: log.txt (the whole output),
survivors.txt (mutation shards: one surviving mutant per line) and
result.json, which the summary job merges.

  deep-checks.py plan SRC --tools LIST --shards K [--select MODE] [--base SHA]
                 [--names NAMES] [--selection FILE] [--nightly FILE]
      The mutation matrix for the tools present in SRC, as GitHub output lines
      (mutation=<json>, mutation_count=<n>), and the mutants each tool runs,
      written to FILE (selection.json). LIST: "all" or names separated by
      commas. K: shards per tool, 0 for each tool's default. MODE: "all" (every
      mutant), "changed" (the mutants that act on a line changed since SHA, or
      whose list entry changed) or "names" (NAMES: TOOL:NAME, separated by
      commas or spaces). The matrix always begins with the list check.
      --nightly: only the shards FILE (nightly.json) picked, in its order.
  deep-checks.py nightly --repo OWNER/REPO --run-id ID --out DIR
      The nightly run's turn (the plan's first step on a schedule run): which
      half of the suites runs tonight, and behind the first half's fuzz targets
      which mutation shards, the one finished longest ago first, from the nights
      before as GitHub recorded them. Writes
      DIR/nightly.json and the plan's outputs. Only reads GitHub (gh, GH_TOKEN).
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
      status "broken" in result.json, a tool that ended before its closing
      line with "crashed".
  deep-checks.py tests BUILD SHARD OF [--compiled]
      The regular expression that selects this shard's CTest tests (empty if
      none). --compiled: only tests whose program is built in BUILD (the ones
      tools/valgrind-tests.py runs).
  deep-checks.py regtest-tests BUILD SRC [PART OF] [--budget MIN]
      The regular expression of the CTest tests that run a script of SRC
      reading GZ_BITCOIN_BIN, itself or through a module it imports from its
      own folder (the tests that need a Bitcoin Core node); never an opt-in
      live test (GZ_LIVE_TESTS). PART OF: those of part PART of OF (from 1),
      split by time (tools/regtest-weights.json), each test in exactly one
      part; a part planned above 70 % of --budget is a warning.
  deep-checks.py regtest-times LOG...
      The "tests" of tools/regtest-weights.json, from the logs of regtest
      jobs: the larger time of each test outside the hostile-host suite.
  deep-checks.py tonight --repo OWNER/REPO --run-id ID --cron CRON --last-cron CRON --out DIR
      Does this nightly run go (the plan's first step on a schedule run)?
      Output go=yes or go=no. No if the night's other run already ran; no, put
      off, while merge-queue runs wait for a runner, unless this is the
      night's last time (CRON is LAST-CRON), nights before ran nothing or the
      run was started again by hand. It never waits. Writes DIR/carried.json,
      the nights since the last one that ran anything.
  deep-checks.py run NAME OUT [--budget MIN] -- COMMAND...
      Run any command with a log and a result.json.
  deep-checks.py summary DIR OUT [--needs JSON] [--jobs JSONL] [--event EVENT]
      Merge every result.json and survivors.txt under DIR into OUT/summary.md
      and OUT/survivors.txt. --needs: the workflow's needs context as a file;
      --jobs: the run's jobs from GitHub, one {name, conclusion, failed} a
      line (failed: the names of its failed steps); --event: the run's event.
      Every job the plan asked for that failed, was cancelled, timed out or
      did not start is named, and makes the summary exit 1, even if it wrote
      no result.json; a job the plan did not ask for is listed as not due. In
      the nightly run a job its deadline refused or cut short with nothing
      printed is "not run": it has a heading of its own, apart from the
      failures, and the summary exits 1 for it too. Each suite's age in nights
      is told, and a suite not finished for more than STALE_NIGHTS nights is
      red, as is a job with no result; what was red when it last ran and did
      not run again is listed, and a survivor that was not there when its shard
      last finished is named first as new. A
      broken runner (a shard whose tool ran no mutant: its
      preparation or its unmutated baseline failed) is named first, as an
      error annotation too, and makes the summary exit 1 as well.

A tool's list is its main file, then the *.txt files of the folder named
after it (tests/exit/exit_mutants.txt, then tests/exit/exit_mutants.d/*.txt in
sorted order; list_files below, tools/mutant_lists.py for the tools).

Standard library only. Builds nothing on its own except what a mutation tool
needs before it starts.
"""
import datetime
import fnmatch
import hashlib
import heapq
import importlib.util
import json
import math
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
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
#   output (group 1: the name; a triaged survivor never matches); live: the
#   same in the line the tool prints as each mutant ends, where that differs
#   (the list at its end names the untriaged ones, and a stopped shard never
#   reached it), or None if it prints no survivor before its end; generated:
#   the tool makes its own operator mutants, so one that does not compile is
#   an ordinary result, not a broken list.
TOOLS = {
    # First: the matrix runs in this order, and the rule-removed run is the one
    # a signing change most needs.
    "signing-rules": dict(script="tools/signing-mutants.py", list=None, shards=8, prep="signing",
                          survivor=r"^(?:SURVIVOR|MISSING) (.+)$", live=r"^(\S+) +(?:survived|marker-missing)\s*$"),
    "tree": dict(script="tools/mutate-tree.py", list="tests/tree/mutants.txt", sep="\t", base="", esc="module",
                 shards=6, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"],
                 survivor=r"^\s*SURVIVOR, NOT TRIAGED: (\S+)", live=r"^SURVIVED +(\S+)\s*$"),
    "node": dict(script="tools/mutate-node.py", list="tests/node/mutants.txt", sep="\t", base="", esc="module",
                 shards=16, prep=None, cmd=["{src}", "{work}", "-j", "{jobs}"], survivor=r"^SURVIVED (\S+)\s*$",
                 own_shard=True),   # 4 shards took over 280 minutes each on 2026-12-31: no night could finish one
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
                 survivor=r"^\d+ mutants, \d+ survived: (.+)$", split=True, live=r"^(\S+) SURVIVED\s*$"),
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
                         base="", esc="nt", shards=6, prep="configure", cmd=["{src}", "{build}", "{work}"],
                         survivor=r"^\d+ mutants, \d+ survived: (.+)$", split=True, live=r"^(\S+) SURVIVED\s*$"),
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
                    survivor=r"^SURVIVED (\d+ line \d+: .*)$", live=None, generated=True),
    # 16 shards took 76 to 223 minutes: one might not fit behind the night's fuzz targets
    "signing": dict(script="tools/signing-mutants.py", list=None, shards=32, prep="signing",
                    survivor=r"^(?:SURVIVOR|MISSING) (.+)$", live=r"^(core/\S+:\d+ .*?) +survived\s*$", generated=True),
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
MAX_SHARDS = 16     # per tool, as asked for by hand; a matrix holds at most 256 jobs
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


def identities(src, tool, names):
    """{name: what stays the same of that mutant when the code around it or the list changes}: its name, or, where the
    tool makes the name from a line number (signing, lobby, journal), the file, the line's text and the change."""
    out, files = {}, {}
    for n in names:
        m = re.match(r"^(\S+?):(\d+) (.*)$", n, re.S) if tool in ("signing", "lobby") else \
            re.match(r"^(\d+) line (\d+): (.*)$", n, re.S) if tool == "journal" else None
        if not m:
            out[n] = n
            continue
        path = {"lobby": "core/lobby/" + m.group(1), "journal": "ports/storage/journal.c"}.get(tool, m.group(1))
        if path not in files:
            try:
                with open(os.path.join(src, path), encoding="utf-8") as f:
                    files[path] = f.read().split("\n")
            except OSError:
                files[path] = []
        at = int(m.group(2)) - 1
        out[n] = "%s\n%s\n%s" % (path, files[path][at].strip() if at < len(files[path]) else "", m.group(3))
    return out


def kept_shard(src, tool, names, shard, of):
    """The mutants of SHARD in the nightly run: by a hash of each one's identity, never by its place in the list. The
    shards of a tool run on different nights, so a mutant that changed its shard whenever another was added could be
    missed for weeks while every shard looked fresh."""
    ids = identities(src, tool, names)
    return [n for n in names if int(hashlib.sha256(ids[n].encode()).hexdigest(), 16) % of == shard]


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
                               "selection": "", "nightly": ""})
    src = pos[0]
    turn = None
    if o["nightly"]:
        with open(o["nightly"]) as f:
            turn = [u.split(" ") for u in json.load(f)["picked"] if " " in u]   # ["tree", "0/6"]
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
    selection = {"mode": mode, "base": o["base"], "tools": {}, "nightly": turn is not None}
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
        elif turn and any(tool == x for x, _ in turn):
            n = t["shards"]   # the shards the night's turn counts, an empty one too
        else:
            # A shard of a selection is as large as a shard of the whole list.
            per = max(1, math.ceil(len(every) / (shards or t["shards"])))
            n = max(1, min(shards or t["shards"], math.ceil(count / per)))
        for s_ in range(n):
            matrix.append({"tool": tool, "shard": s_, "of": n})
        print("%s: %d of %d mutants, %d shards" % (tool, count, len(every), n))
    if turn is not None:   # in the turn's order; a node shard chosen for a signing rule stays
        at = {(x, shard): i for i, (x, shard) in enumerate(turn)}
        mine = {x for x, _ in turn}
        place = lambda m: -1 if m["tool"] not in mine else at.get((m["tool"], "%d/%d" % (m["shard"], m["of"])))
        matrix = sorted((m for m in matrix if place(m) is not None), key=place)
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

STOPPED = "STOPPED: the shard's time budget ran out"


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
        log.write("\n" + STOPPED + "\n")
        log.flush()
        return None
    reader.join()
    return p.returncode


def at_deadline():
    """True if the nightly run's deadline has come: a check stopped now was cut short by it, not by its own limit."""
    d = os.environ.get("GZ_DEADLINE", "")
    return d.isdigit() and time.time() >= int(d) - 90   # the budget is in whole minutes


# A failure a check stopped at the deadline had already printed: ctest's and valgrind-tests.py's words for a test,
# a sanitizer's or libFuzzer's report. Such a check is red, not merely cut short.
FOUND = re.compile(r"\*\*\*(?!Skipped)\w|^\S+ +FAIL|^FAIL|ERROR: (?:\w*Sanitizer|libFuzzer)|runtime error:", re.M)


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

def cmd_run(args):
    pos, o = parse_opts(args, {"budget": 330})
    name, out, cmd = pos[0], pos[1], pos[2:]
    os.makedirs(out, exist_ok=True)
    start = time.time()
    with open(os.path.join(out, "log.txt"), "a") as log:
        rc = run_logged(cmd, log, start + o["budget"] * 60)
    cut = rc is None and at_deadline()
    with open(os.path.join(out, "log.txt"), errors="replace") as log:
        text = log.read()
    found = bool((cut or (rc or 0) < 0) and FOUND.search(text))
    # killed from outside (out of memory, say) with no failure printed: it did not run to its end
    status = "timeout" if rc is None else "ok" if rc == 0 else "crashed" if rc < 0 and not found else "failed"
    write_result(out, name=name, kind="run", status=status, exit=rc, seconds=round(time.time() - start), cut=cut,
                 found=found)
    return 0 if rc == 0 else 1


# --- mutation shards --------------------------------------------------------------

class Stopped(SystemExit):
    """The time limit stopped a shard's preparation."""


def prepared(cmd, log, deadline, why, **kw):
    """Run one step of a shard's preparation; WHY it failed, if it does."""
    rc = run_logged(cmd, log, deadline, **kw)
    if rc is None:
        raise Stopped("the time limit came during the preparation (%s)" % " ".join(cmd)[:120])
    if rc != 0:
        sys.exit(why.replace("{rc}", str(rc)))


def prepare(src, work, kind, log, deadline, jobs):
    """Returns the build directory the tool needs (or None)."""
    if kind is None:
        return None
    build = os.path.join(work, "build")
    prepared(["cmake", "-S", src, "-B", build] + CONFIGURE, log, deadline, "configure failed")
    if kind == "secp":
        target = ["--target", "secp256k1"]
    elif kind == "full":
        target = []
    elif isinstance(kind, list):
        target = ["--target"] + kind
    else:
        return build
    prepared(["cmake", "--build", build, "-j", str(jobs)] + target, log, deadline, "the build the tool needs failed")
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
        prepared(cfg, log, deadline, "configure failed")
        if not secp:
            secp = os.path.join(wbuild, "_deps", "secp256k1-zkp-src")
        prepared(["cmake", "--build", wbuild, "-j", str(jobs), "--target"] + targets, log, deadline,
                 "the signing tests do not build")
        builds.append(wbuild)
    env = dict(os.environ, GZ_STOP_ON_FAIL="1")
    for exe in exes:
        prepared([os.path.join(builds[0], exe)], log, deadline, "baseline: %s fails before any variant (exit {rc})" % exe, env=env)
    log.write("baseline: every test passes (%s)\n" % ", ".join(exes))
    return builds


# The line each tool prints once its last mutant has ended (tests/tools/test_deep_checks_nightly.py holds every tool to
# it). A tool that ended without it, or died after it, left mutants or survivors untold.
TOOL_END = re.compile(r"^(?:RESULT: )?(?:\d+ mutants[:,] |mutants \d+: |mutants: \d+[; ]|total \d+: |SUMMARY )", re.M)


def crashed(rc, text):
    """Did a tool that ended by itself with RC after printing TEXT die half way: killed, or before its closing line, or
    with a traceback after it?"""
    ends = [m.start() for m in TOOL_END.finditer(text)]
    return rc < 0 or not ends or text.rfind("Traceback (most recent call last)") > ends[-1]


def survivors_of(tool, text, stopped=False):
    """The survivors TEXT, TOOL's output, names. STOPPED: the tool never printed its list at the end, so the lines it
    printed as each mutant ended are read (TOOLS, live)."""
    t = TOOLS[tool]
    if stopped and "live" in t:
        return list(dict.fromkeys(m.group(1).strip() for m in re.finditer(t["live"], text, re.M))) if t["live"] else []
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
    """(mode, the names the plan chose for TOOL (None: every mutant), is it the nightly run's), or None."""
    if not path:
        return None
    with open(path) as f:
        sel = json.load(f)
    if tool not in sel.get("tools", {}):
        sys.exit("the selection has no entry for %s" % tool)
    return sel.get("mode", "all"), sel["tools"][tool], bool(sel.get("nightly"))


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
        stopped = isinstance(e, Stopped)
        code = e.code if isinstance(e, SystemExit) else "%s: %s" % (type(e).__name__, e)
        e = SystemExit(code)
        print("FAILED before the run: %s" % e.code)
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, "log.txt"), "a") as log:
            log.write("\nFAILED before the run: %s\n" % e.code)
        open(os.path.join(out, "survivors.txt"), "a").close()
        cut = stopped and at_deadline()   # no fault of the runner's; any other failure is, however late it comes
        write_result(out, name="%s %d/%d" % (tool, shard + 1, of), kind="mutation", tool=tool, shard=shard, of=of,
                     status="timeout" if cut else "broken", exit=None, mutants=None, survivors=0,
                     seconds=round(time.time() - start), cut=cut, found=False,
                     note="the runner ran no mutant: " + ("the nightly deadline came first" if cut else
                                                          "FAILED before the run: %s" % e.code))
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
    mode, chosen, nightly = sel if sel else ("all", None, False)
    every = list_names(src, tool)
    if chosen is None:
        chosen = every
    kept = nightly and chosen == every and not t.get("whole")
    names = (list(chosen) if t.get("whole") else kept_shard(src, tool, chosen, shard, of) if kept else
             shard_of(chosen, shard, of))
    if not names:
        write_result(out, name="%s %d/%d" % (tool, shard + 1, of), kind="mutation", tool=tool, shard=shard,
                     of=of, status="ok", exit=0, mutants=0, survivors=0, seconds=0, kept=kept)
        open(os.path.join(out, "survivors.txt"), "w").close()
        print("no mutants in this shard")
        return 0
    # The tool's own full-run checks (node: triage lines with no mutant) hold
    # only when it is given no names: a full run shards with its own --shard.
    # In the nightly run it gets names (kept_shard); it still prints an orphaned
    # triage line, which fails the shard (PROBLEMS).
    own_shard = t.get("own_shard") and mode == "all" and chosen == every and not kept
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
    cut = rc is None and at_deadline()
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
    died = rc is not None and crashed(rc, tool_output(log_text))
    surv = survivors_of(tool, text, stopped=rc is None or died)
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
    same = identities(src, tool, surv)
    problems = other_problems(log_text + "\n" + text, t.get("generated", False))
    # A tool that passes may still print untriaged survivors (one that only
    # reports them, such as signing-mutants.py or the journal's).
    if died:
        note = "; ".join(x for x in (note, "the tool ended (exit %d) before its last line: some of its mutants did not run" % rc) if x)
    if (rc is None or died) and "live" in t:
        told = ("its survivors are not known: the tool prints them only at its end" if not t["live"] else
                "the survivors it had printed may include triaged ones: the tool tells them apart only at its end" if surv else "")
        note = "; ".join(x for x in (note, "stopped before its end" + (", " + told if told else "")) if x)
    broken = None
    if rc is not None and rc != 0 and not surv:
        broken = broken_runner(log_text + "\n" + text) or broken_runner(tool_output(log_text), names)
    if broken:
        note = ("the runner ran no mutant: " + broken + ("; " + note if note else ""))
    if rc is None:
        status = "timeout"
    elif broken:
        status = "broken"
    elif died:
        status = "crashed"
    elif problems or (rc != 0 and not surv):
        status = "failed"
    elif surv:
        status = "survivors"
    else:
        status = "ok"
    write_result(out, name="%s %d/%d" % (tool, shard + 1, of), kind="mutation", tool=tool, shard=shard, of=of,
                 status=status, exit=rc, mutants=len(names), survivors=len(surv), seconds=round(time.time() - start),
                 note=note, cut=cut, found=bool(surv or other_problems(
                     (log_text + "\n" + text).replace(STOPPED, ""), t.get("generated", False))),
                 unknown=(rc is None or died) and t.get("live", 1) is None,
                 known_by={s: hashlib.sha256(same[s].encode()).hexdigest()[:16] for s in surv}, partial=len(chosen) != len(every), kept=kept)
    return {"ok": 0, "survivors": SURVIVORS_ONLY}.get(status, 1)


# A mutation tool's lines that report something other than a survivor: a
# mutant that did not apply or build, a failing baseline, a crash. The
# patterns are the tools' own verdict words (see each tool's prints). For a
# tool that makes its own operator mutants, one that does not compile is an
# ordinary result (GENERATED_OK). A verdict is a word of its own, never a part
# of a mutant's name: until 2027-01-01 the killed tree mutant
# d2-rebuild-no-link made its shard "failed" (run 52970889969, tree 0).
PROBLEMS = re.compile(
    r"^\s*(BAD\b|BROKEN\b|NOBUILD\b|NO BUILD\b|NO-COMPILE\b|BAD-LIST\b|INVALID\b|NOT APPLIED\b|not applicable:|"
    r"MISSING\b|BASELINE FAILS|baseline:|Traceback|FAIL:|configure failed|the unmutated|STOPPED:|invalid |"
    r"ORPHAN\b|STALE\b|COMPILE\b|FAILED before)"
    r"|(?<![\w-])(BAD MUTANT|no build|BAD-MUTANT|does-not-compile|no-compile|marker-missing|bad-list|no-link|"
    r"does not apply|does not compile|fails before any mutant)(?![\w-])|\b[1-9][0-9]* not applied\b",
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


REGTEST_WEIGHTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "regtest-weights.json")
REGTEST_JOBS = 2       # the tests ctest runs at once in the regtest job (its -j)
REGTEST_SHARE = 0.7    # a part planned above this share of its budget is told


def regtest_parts(names, of):
    """[(part's names, its planned minutes)] of NAMES in OF parts: by time (time_shards.split, which proves each name in
    exactly one part). The minutes are the most its tests can take on REGTEST_JOBS places in any order: ctest may start
    the longest one last."""
    here = os.path.dirname(os.path.abspath(__file__))
    if here not in sys.path:
        sys.path.append(here)   # tools/time_shards.py, under python3 -I too
    from time_shards import load_weights, split
    weights, default = load_weights(REGTEST_WEIGHTS)
    parts, _ = split(names, of, weights, default)
    took = [[weights.get(n, default) for n in p] for p in parts]
    return [(sorted(p), (sum(t) + (REGTEST_JOBS - 1) * max(t, default=0)) / REGTEST_JOBS / 60) for p, t in zip(parts, took)]


def cmd_regtest_tests(args):
    pos, o = parse_opts(args, {"budget": 0})
    build, src = os.path.abspath(pos[0]), os.path.abspath(pos[1])
    names = regtest_names(ctest_info(build).get("tests", []), src)
    if len(pos) > 2:
        part, of = int(pos[2]), int(pos[3])
        if not 1 <= part <= of:
            sys.exit("no part %d of %d" % (part, of))
        every = len(names)
        names, minutes = regtest_parts(names, of)[part - 1]
        print("part %d of %d: %d of the %d tests, planned %.0f minutes" % (part, of, len(names), every, minutes), file=sys.stderr)
        if o["budget"] and minutes > REGTEST_SHARE * o["budget"]:
            print("::warning title=regtest part %d of %d::planned %.0f of its %d minutes: give the regtest job another part" % (
                part, of, minutes, o["budget"]), file=sys.stderr)
    print("^(%s)$" % "|".join(re.escape(n) for n in names) if names else "")


def cmd_regtest_times(args):
    out = {}
    for path in args:
        with open(path, errors="replace") as f:
            for name, took in re.findall(r"Test +#\d+: (\S+) \.+ *(?:Passed|\*\*\*\S+) +([\d.]+) sec", f.read().split("Total Test time", 1)[0]):
                out[name] = max(out.get(name, 0), math.ceil(float(took)))
    print(json.dumps(dict(sorted(out.items())), indent=1))


# --- the nightly run's turn -------------------------------------------------------------

# Two halves, one a night in turn (since 2027-01-01): the sanitizers, the fuzz targets and regtest, then
# mutation in the time left; valgrind and msan the other night. So each of those suites runs every second night, as
# before, and mutation takes the longer turn. A unit is a whole suite, or one shard of a mutation tool (the signing tool
# alone is about 33 runner-hours: no night could finish it whole).
SUITES = {   # suite: (the half it runs in, the plan's output that asks for it, its jobs in the workflow: {id: their names})
    "sanitizers": ("first", "run_sanitizers", {"sanitizers": ["sanitizers (%s %d)" % (c, i) for c in ("gcc", "clang") for i in range(3)],
                                               "tsan": ["sanitizers (chain workers under TSan)"]}),
    "valgrind": ("second", "run_valgrind", {"valgrind": ["valgrind (%d)" % i for i in range(6)],
                                            "valgrind-ctime": ["valgrind (constant time)"]}),
    "msan": ("second", "run_msan", {"openssl-msan": ["msan (OpenSSL)"], "msan": ["msan (%d)" % i for i in range(5)]}),
    "fuzz": ("first", "run_fuzz", {"fuzz-build": ["fuzz (build)"], "fuzz": None,   # one a target, as the build says
                                   "onion-diff": ["onion differential"]}),
    "regtest": ("first", "run_regtest", {"regtest": ["regtest (%d of 2, Bitcoin Core 29.2)" % i for i in (1, 2)]}),
}
MATRICES = ("sanitizers", "valgrind", "msan", "fuzz", "mutation")
NO_RESULT = ("plan", "fuzz-build", "openssl-msan", "tsan", "diag-overhead", "diag-off-wallclock")   # they upload no result.json
# The runners each matrix of the nightly run gets (max-parallel, by the plan's output). The first half holds 5 until the
# sanitizers are done and 3 then, the second 4 until msan is done; regtest, the onion differential and the minutes-long
# jobs take one more each.
RUNNERS = {"par_sanitizers": 2, "par_long": 3, "par_valgrind": 3, "par_msan": 1}
# Runner-minutes of a unit: its last finished run's, and at least these (the job times of 2026-12-28 to 2027-01-01,
# rounded up: a suite last finished weeks ago has grown since).
COST = {"sanitizers": 330, "valgrind": 720, "msan": 160, "fuzz": 345, "regtest": 135, "signing": 70, "node": 90,
        "lock-program": 75, "signing-rules": 40, "tree": 40, "journal": 70}
COST_ELSE = 30
NIGHT_MINUTES = 330       # the work given to one night, wall clock: its 390-minute deadline less an hour's margin
# Each job of a matrix also waits for a runner, while the merge queue holds them: a mean of 0 to 11 minutes a job in the 18
# nights from 2026-12-16 to 2027-01-01. The turn counts the second worst mean of its last WAIT_NIGHTS nights, or WAIT_ELSE:
# with the worst, one bad night would halve the mutation work of the next six (docs/notes/ci.md has the figures).
WAIT_NIGHTS = 6
WAIT_ELSE = 8
TRY_AGAIN = 20            # nights: see pick
RUN_MINUTES = 8 * 60      # a job started later than this after its run's plan was run again by hand ("Re-run failed jobs")
# A suite not finished for more nights than this is red. The suites of the two halves are due every second night: red at
# the third turn lost in a row. A mutation shard comes round in about 20 nights, the last ones in up to 40 if nothing is
# lost, later if something is (the bounds, and what they assume: tests/tools/test_deep_checks_nightly.py).
STALE_NIGHTS = {"suite": 5, "mutation": 50}
LOOK_BACK = 60            # nights read at most: their summaries are kept 90 days
CARRY_BACK = 10           # nights looked back for the last that ran anything
DUE = 5 * 3600 + 17 * 60  # the run is due at 05:17 UTC
# The mutation suites every merge group runs whole (ci.yml's heavy tier: the same tool on the same list), so a green
# CI run of a commit of main counts as that suite's run: the name of its job, and of its shards before " (shard".
CI_SUITES = {"node": "node mutants", "signer": "signer mutants"}


def night_of(created):
    """The night a run GitHub made at CREATED (ISO, UTC) belongs to: the days since 1970 of the time it was due."""
    t = datetime.datetime.fromisoformat(created.replace("Z", "+00:00")).timestamp()
    return int((t - DUE) // 86400)


def units():
    """Every unit of the nightly run, in table order: the suites, then TOOL SHARD/OF."""
    return list(SUITES) + ["%s %d/%d" % (t, i, d["shards"]) for t, d in TOOLS.items() for i in range(d["shards"])]


def suite_of(unit):
    return unit.split(" ")[0]


def minutes_of(job):
    a, b = job.get("started_at"), job.get("completed_at")
    if not a or not b:
        return 0
    a, b = (datetime.datetime.fromisoformat(x.replace("Z", "+00:00")) for x in (a, b))
    return max(0, (b - a).total_seconds() / 60)


def waits_of(jobs):
    """Minutes each matrix job of one run waited for a runner: from when GitHub made it or, if later, the place it took
    in its matrix came free (its places: the most of its jobs that ever ran at once)."""
    at = lambda x: datetime.datetime.fromisoformat(x.replace("Z", "+00:00")).timestamp() / 60
    lanes, out = {}, []
    for j in jobs:
        jid = job_id(j.get("name", ""))
        if jid in MATRICES and j.get("conclusion") != "skipped" and j.get("created_at") and j.get("started_at") and j.get("completed_at"):
            lanes.setdefault(jid, []).append((at(j["started_at"]), at(j["completed_at"]), at(j["created_at"])))
    for lane_ in lanes.values():
        now = most = 0
        for _, step in sorted([(s, 1) for s, _, _ in lane_] + [(max(s, e), -1) for s, e, _ in lane_]):
            now += step
            most = max(most, now)
        free = [0] * max(1, most)   # a job cancelled in the second it started takes no place
        for s, e, made in sorted(lane_):
            out.append(max(0, s - max(made, heapq.heappop(free))))
            heapq.heappush(free, e)
    return out


def expected_wait(nights):
    """The minutes to count for each matrix job's wait for a runner: the second worst night's mean of the last
    WAIT_NIGHTS that show any (NIGHTS: newest first, with their "waits")."""
    means = sorted([sum(n["waits"]) / len(n["waits"]) for n in nights if n.get("waits")][:WAIT_NIGHTS], reverse=True)
    return means[1] if len(means) > 1 else max(means + [WAIT_ELSE])


def refused(job):
    return any(f.startswith(DEADLINE_STEP) for f in job.get("failed") or [])


def results_of(job, results):
    """The result.json entries job JOB uploaded (by its artifact's name)."""
    name = job.get("name", "")
    jid = job_id(name)
    arg = name[name.find("(") + 1:-1].replace(" ", "-") if name.endswith(")") else ""
    want = {"valgrind-ctime": "deep-valgrind-ctime", "regtest": "deep-regtest-" + arg.split("-")[0],
            "onion-diff": "deep-onion-diff"}.get(jid, "deep-%s-%s" % (jid, arg))
    return [r for r in results if (r.get("artifact") or "").split("/")[0] == want]


def no_result(job, results):
    """Did JOB, which GitHub calls a success, leave no result.json though its kind uploads one?"""
    jid = job_id(job.get("name", ""))
    return (job.get("conclusion") == "success" and not job.get("failed") and jid is not None and jid not in NO_RESULT
            and not results_of(job, results))


def settled(jobs, results):
    """JOBS of a nightly run, one GitHub calls a success counted as failed if a step of it failed, a result.json of it
    is not ok or it has none: what GitHub shows for a failed job with continue-on-error is not documented, so it is
    not relied on. RESULTS None: none could be read, so only the steps tell."""
    return [dict(j, conclusion="failure") if j.get("conclusion") == "success" and
            (j.get("failed") or (results is not None and (
                no_result(j, results) or any(r.get("status") != "ok" for r in results_of(j, results)))))
            else j for j in jobs]


def tsan_failed(job):
    """Did the TSan job's own check fail? It is one step and leaves no result.json."""
    return (job_id(job.get("name", "")) == "tsan" and job.get("conclusion") == "failure"
            and any(f.startswith(TSAN_STEP) for f in job.get("failed") or []))


def judged_red(job, results):
    """Did JOB find a failure (and not only fail to run to its end)? RESULTS decide; without them only GitHub's own
    time limit is known to be one. A timeout recorded before 2027 does not say whether the deadline did it."""
    mine = results_of(job, results)
    return job.get("conclusion") == "timed_out" or tsan_failed(job) or any(
        r.get("found") or r.get("status") in ("failed", "survivors", "broken", "crashed") or
        (r.get("status") == "timeout" and "cut" in r and not r["cut"]) for r in mine)


def reached_end(job, results):
    """Did JOB run its check to the end, whatever the verdict? A failed job only if its results say so; one that was
    refused or cut short, that crashed or whose runner broke, did not. A failed regtest job skips its later parts."""
    if job.get("conclusion") == "success":
        return True
    if tsan_failed(job):
        return True
    mine = results_of(job, results)
    return (job.get("conclusion") == "failure" and not refused(job) and job_id(job["name"]) != "regtest"
            and bool(mine) and all(r.get("status") in ("ok", "failed", "survivors") for r in mine))


def short_of(suite, jobs, targets=None):
    """The job ids of SUITE of which JOBS lacks one the workflow makes: [(id, those missing, how many it makes)], each by
    its own name, so a stranger never stands in for it. TARGETS: the fuzz targets, if known."""
    out, listed = [], {j.get("name", "") for j in jobs if j.get("conclusion") != "skipped"}
    for jid, names in SUITES[suite][2].items():
        if names is None:
            names = ["fuzz (%s)" % t for t in targets or []] or [n for n in listed if job_id(n) == jid] or ["fuzz (any)"]
        gone = [n for n in names if n not in listed]
        if gone:
            out.append((jid, gone, len(names)))
    return out


def plan_start(jobs):
    """When the plan job of a run started, or None. The night of a run is its plan's: "Re-run all jobs" plans again, while
    "Re-run failed jobs" keeps the plan and every job that passed, which GitHub then lists under the new attempt."""
    return next((j.get("started_at") for j in jobs if j.get("name") == "plan"), None)


REGTEST_WHOLE = "regtest (Bitcoin Core 29.2)"   # one job until 2027-01-02


def regtest_split(jobs, results):
    """(JOBS, RESULTS) of a night before the regtest job became two: its one job ran what both parts run, so it stands for
    each of them, and its results with it."""
    parts = SUITES["regtest"][2]["regtest"]
    if not any(j.get("name") == REGTEST_WHOLE for j in jobs):
        return jobs, results
    jobs = [dict(j, name=n) for j in jobs for n in (parts if j.get("name") == REGTEST_WHOLE else [j.get("name", "")])]
    more = [dict(r, artifact=(r["artifact"] + "/").replace("deep-regtest/", "deep-regtest-%d/" % (i + 1), 1).rstrip("/"))
            for r in results or [] if (r.get("artifact") or "").split("/")[0] == "deep-regtest" for i in range(len(parts))]
    return jobs, results and results + more


def own_night(job, plan):
    """The night JOB ran in, if it was run again on a later one than that of its run, whose plan started at PLAN; or None."""
    if not plan or not job.get("started_at") or minutes_of({"started_at": plan, "completed_at": job["started_at"]}) <= RUN_MINUTES:
        return None
    return night_of(job["started_at"])


def read_night(jobs, results):
    """{unit: {"tried", "finished", "ok", "red", "minutes"}} of one nightly run, from its jobs and results.json; a
    suite has its "parts" too, {job: the same less "parts"}, and "whole", whether GitHub listed all of them. A job run again on
    a later night has that "night"; a mutation shard with survivors has them as "known_by" ({name: identity}, None: not recorded). A mutation
    unit has the run's own number of shards, which the table may no longer have, and a "p" after it if the shards were
    cut by place in the list (before kept_shard). A night with no result left at all (they are kept 90 days) is read
    from its jobs alone."""
    out, plan = {}, plan_start(jobs)
    jobs, results = regtest_split(jobs, results)
    jobs = [j for j in settled(jobs, results or None) if j.get("conclusion") != "skipped"]
    def told(mine):
        again = own_night(mine[0], plan) if len(mine) == 1 else None
        return {**({"night": again} if again is not None else {}),
                     "tried": any(not refused(j) for j in mine), "finished": all(reached_end(j, results) for j in mine),
                     "ok": all(j.get("conclusion") == "success" for j in mine),
                     "red": any(judged_red(j, results) for j in mine), "minutes": round(sum(map(minutes_of, mine)))}
    for suite, (_, _, jids) in SUITES.items():
        mine = [j for j in jobs if job_id(j.get("name", "")) in jids]
        if mine:
            whole = not short_of(suite, mine)
            out[suite] = dict(told(mine), parts={j["name"]: told([j]) for j in mine}, whole=whole)
            out[suite]["finished"] &= whole
    shards = {}
    for j in jobs:
        m = re.match(r"^mutation \((\S+) (\d+)\)$", j.get("name", ""))
        if m and m.group(1) != "lists":
            shards.setdefault(m.group(1), {})[int(m.group(2))] = j
    for tool, mine in shards.items():
        for i, j in mine.items():
            r = (results_of(j, results) or [{}])[0]
            if r.get("partial"):   # a few node mutants run for a signing rule are not the node suite
                continue
            n = TOOLS.get(tool, {}).get("shards")
            old = not r.get("kept") if r else not results   # a job with no result in a night that has some: a lost runner
            unit = "%s %d/%s%s" % (tool, i, r.get("of") or n, "p" if old and (r.get("of") or n) != 1 else "")
            out[unit] = told([j])
            if not out[unit]["ok"]:
                out[unit]["known_by"] = r.get("known_by")
            if not r and set(mine) != set(range(n or 0)):   # no result, so how many shards it was one of is not known
                out[unit]["finished"] = False
    return out


def read_ci(jobs):
    """The suites of CI_SUITES one CI run ran whole and green: every shard of it passed (a skipped shard did not run),
    and so did the job that checks that the shards ran each mutant once."""
    out = set()
    for tool, label in CI_SUITES.items():
        end = {re.sub(r"^checks / ", "", j.get("name") or ""): j.get("conclusion") for j in jobs}   # ci-nightly.yml calls ci.yml as "checks"
        shards = [re.match(re.escape(label) + r" \(shard (\d+) of (\d+)\)$", n or "") for n in end]
        shards = [m for m in shards if m and end[m.group(0)] == "success"]
        ofs = {int(m.group(2)) for m in shards}
        if end.get(label) == "success" and len(ofs) == 1 and {int(m.group(1)) for m in shards} == set(range(ofs.pop())):
            out.add(tool)
    return out


def add_night(last, units_, night, run):
    """LAST with one more night's UNITS_ (read_night's) counted: {unit: its newest finish {"night", "run", "ok",
    "minutes"}}, a mutation shard's with its "survivors" (their identities; None: not recorded). A suite is as old as its oldest job, each job as old as its own newest finish ("parts", None for one
    never finished), so a lost runner costs its own job a turn and not the suite. Its jobs are those of the newest night
    GitHub listed them all (a fuzz target that is gone is forgotten)."""
    out = dict(last)
    for u, x in units_.items():
        if "parts" not in x:
            at = x.get("night", night)
            if x["finished"] and at >= (finished_in(out, u) or 0):
                out[u] = {"night": at, "run": run, "ok": x["ok"], "minutes": x["minutes"],
                          "survivors": [] if x["ok"] else None if x.get("known_by") is None else sorted(x["known_by"].values())}
            continue
        old = (last.get(u) or {}).get("parts") or {}
        parts = {n: old.get(n) for n in (x["parts"] if x["whole"] else list(dict.fromkeys([*old, *x["parts"]])))}
        for n, j in x["parts"].items():
            at = j.get("night", night)
            if j["finished"] and at >= ((parts.get(n) or {}).get("night") or 0):
                parts[n] = {"night": at, "run": run, "ok": j["ok"], "minutes": j["minutes"]}
        known = [f for f in parts.values() if f]
        oldest = min(known, key=lambda f: f["night"]) if known and len(known) == len(parts) else {"night": None, "run": None}
        out[u] = {"night": oldest["night"], "run": oldest["run"], "ok": all(f["ok"] for f in known), "parts": parts,
                  "minutes": sum(f["minutes"] for f in known), "listed": x["whole"] or bool((last.get(u) or {}).get("listed"))}
        if not out[u]["listed"]:   # which jobs it has is not known yet
            out[u].update(night=None, run=None)
    return out


def finished_in(last, unit):
    """The night UNIT last finished, or None."""
    return (last.get(unit) or {}).get("night")


def last_finished(nights, before=None):
    """LAST (add_night's) after NIGHTS, newest first: [{"night", "run", "units"}], on top of BEFORE, an older LAST. When a tool's shards were cut
    another way, the old shards' oldest finish stands for all of its new ones."""
    seen = dict(before or {})
    for n in reversed(nights):
        seen = add_night(seen, n["units"], n["night"], n["run"])
    out = {u: dict(seen[u]) for u in units() if u in seen}
    for tool in TOOLS:
        whole = []
        for cut in {u.split("/")[1] for u in seen if u.startswith(tool + " ")} - {str(TOOLS[tool]["shards"])}:
            old = [seen.get("%s %d/%s" % (tool, i, cut)) for i in range(int(cut.rstrip("p")))]
            if all(old):
                ids = [f.get("survivors") for f in old]
                whole.append((dict(min(old, key=lambda f: f["night"]), survivors=None if None in ids else sorted(sum(ids, []))),
                              sum(f["minutes"] for f in old), len(old)))
        if whole:
            f, total, was = max(whole, key=lambda w: w[0]["night"])
            n = TOOLS[tool]["shards"]
            for i in range(n):
                u = "%s %d/%d" % (tool, i, n)
                if u not in out or out[u]["night"] < f["night"]:
                    out[u] = dict(f, minutes=round(total / n) + (8 if n > was else 0))   # each shard builds first
    return out


def tries_of(nights):
    """{unit: [the last night that started it, how many times in a row it was started and did not finish]}, from NIGHTS,
    newest first. A night still running counts as started ("open")."""
    out, done = {}, set()
    for n in nights:
        for u, x in n["units"].items():
            if not x["tried"]:
                continue
            t = out.setdefault(u, [x.get("night", n["night"]), 0])
            if x["finished"]:
                done.add(u)
            elif u not in done and not n.get("open"):
                t[1] += 1
    return out


def lane(minutes, runners, start=0):
    """When jobs of these MINUTES end, each in turn on the next free one of RUNNERS runners from START: [minute]."""
    free = [start] * runners
    for m in minutes:
        heapq.heappush(free, heapq.heappop(free) + m)
    return sorted(free)


def suite_lane(suite, last, runners, wait):
    """lane() of a suite's jobs by their last measured times, at least COST in all, each after WAIT minutes for a runner:
    the build first, then its matrix; its single job beside the matrix is short and not counted."""
    parts = {n: (f or {}).get("minutes") or 0 for n, f in ((last.get(suite) or {}).get("parts") or {}).items()}
    grown = max(1, COST[suite] / (sum(parts.values()) or COST[suite]))
    main = suite   # the matrix has the suite's own name
    first = sum(m * grown + wait for n, m in parts.items() if job_id(n) in ("fuzz-build", "openssl-msan"))
    jobs = [m * grown + wait for n, m in parts.items() if job_id(n) == main]
    if not jobs:   # never listed: about 30 jobs in fuzz, 6 in the others
        return [COST[suite] / runners + wait * math.ceil((30 if suite == "fuzz" else 6) / runners)] * runners
    return lane(jobs, runners, first)


def pick(last, tried, covered, night, wait=WAIT_ELSE):
    """Tonight's units. First the half whose suites were started longest ago: strictly in turn, so nothing that hangs,
    fails or is cut short in one half takes a night from the other; a night GitHub never ran moves both by one. Then,
    in the first half, the mutation shards that still fit behind the fuzz targets on their runners, the one finished
    longest ago first (never: before all; ties turn with the night). LAST: last_finished's; TRIED: tries_of's;
    COVERED: the tools a CI run already ran on tonight's commit; WAIT: expected_wait's. The first shard is taken whatever it costs, so the
    head of the line always gets its turn. One that was started and did not finish stands in the line as if finished
    TRY_AGAIN nights before that, TRY_AGAIN / 2 after two such nights in a row, and so on: one lost runner is soon
    made good, and one that never finishes holds no other up."""
    halves = {}
    for suite, (half, _, _) in SUITES.items():
        halves.setdefault(half, []).append(suite)
    at_ = lambda u: -1 if finished_in(last, u) is None else finished_in(last, u)
    picked = list(min(halves.values(), key=lambda h: (max(tried.get(u, [-1])[0] for u in h), min(map(at_, h)))))
    if "fuzz" not in picked:
        return picked
    every = [u for u in units() if u not in SUITES and suite_of(u) not in covered]
    at = {u: i for i, u in enumerate(every)}
    def since(u):
        night_, times = tried.get(u, [-1, 0])
        return max(at_(u), night_ - TRY_AGAIN // times if times else -1)
    free, mine = suite_lane("fuzz", last, RUNNERS["par_long"], wait), []
    heapq.heapreplace(free, free[0] + wait + 1)   # the list check, a minute, goes first
    for u in sorted(every, key=lambda u: (since(u), (at[u] - 17 * night) % len(every))):
        # the plan gives a signing-rules shard the node mutants it needs, as a selection of their own
        clash = {"node": "signing-rules", "signing-rules": "node"}.get(suite_of(u))
        cost = wait + max((last.get(u) or {}).get("minutes") or 0, COST.get(suite_of(u), COST_ELSE if u not in last else 0))
        if any(suite_of(p) == clash for p in mine) or (mine and free[0] + cost > NIGHT_MINUTES):
            continue
        mine.append(u)
        heapq.heapreplace(free, free[0] + cost)
    return picked + mine


def too_long(picked, last, wait=WAIT_ELSE):
    """The suites of PICKED that by their last times and WAIT do not end in NIGHT_MINUTES on the runners they get."""
    out = []
    for suite, par in (("sanitizers", "par_sanitizers"), ("valgrind", "par_valgrind"), ("msan", "par_msan"), ("fuzz", "par_long")):
        end = suite_lane(suite, last, RUNNERS[par], wait)[-1] if suite in picked else 0
        if end > NIGHT_MINUTES:
            out.append("%s takes about %d minutes on its %d runners by its last times: more than the night's %d" % (
                suite, end, RUNNERS[par], NIGHT_MINUTES))
    return out


def gh_json(args, tries=3):
    """gh's answer, one JSON value a line, or None if it fails TRIES times."""
    for i in range(tries):
        r = subprocess.run(["gh"] + args, capture_output=True, text=True)
        if r.returncode == 0:
            try:
                return [json.loads(l) for l in r.stdout.splitlines() if l.strip()]
            except ValueError:
                pass
        if i + 1 < tries:
            time.sleep(float(os.environ.get("GZ_GH_PAUSE", "10")))
    return None


JOB_FIELDS = (".jobs[] | {name, conclusion, created_at, started_at, completed_at, "
              "failed: [.steps[]? | select(.conclusion == \"failure\") | .name]}")


def run_jobs(repo, run):
    return gh_json(["api", "--paginate", "repos/%s/actions/runs/%s/jobs?filter=latest&per_page=100" % (repo, run),
                    "--jq", JOB_FIELDS])


def run_results(repo, run, tries=3):
    """(every result.json of a nightly run, each with its artifact's name; what to tell if there is none): from its
    summary, or, if that is gone, from the jobs' own artifacts (kept 14 days). A download that fails otherwise than for want
    of the artifact is tried TRIES times."""
    gone = True
    for i in range(tries):
        for pick_ in (["-n", "summary"], ["-p", "deep-*"]):
            with tempfile.TemporaryDirectory() as t:
                r = subprocess.run(["gh", "run", "download", str(run), "-R", repo, "-D", t] + pick_, capture_output=True, text=True)
                if r.returncode != 0:
                    gone = gone and bool(re.search(r"no artifact matches|no valid artifacts", r.stderr))
                    continue
                try:
                    if os.path.exists(os.path.join(t, "results.json")):
                        with open(os.path.join(t, "results.json")) as f:
                            return json.load(f), None
                    out = []
                    for root, _, files in os.walk(t):
                        if "result.json" in files:
                            with open(os.path.join(root, "result.json")) as f:
                                out.append(dict(json.load(f), artifact=os.path.relpath(root, t)))
                    if out:
                        return out, None
                except (OSError, ValueError):
                    gone = False
        if gone:
            return [], "run %s has no results left: it is read from its jobs alone" % run
        if i + 1 < tries:
            time.sleep(float(os.environ.get("GZ_GH_PAUSE", "10")))
    return [], "the results of run %s could not be read: it is read from its jobs alone" % run


def started(run):
    """When RUN's plan started, where its jobs had to be read for it (read_history), else when its attempt did."""
    return run.get("planned") or run.get("run_started_at") or run["created_at"]


def run_turn(repo, run):
    """A nightly run's turn (its nightly.json), or None."""
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(["gh", "run", "download", str(run), "-R", repo, "-D", t, "-n", "deep-nightly"], capture_output=True)
        try:
            with open(os.path.join(t, "nightly.json")) as f:
                turn = json.load(f)
            return turn if isinstance(turn.get("picked"), list) and isinstance(turn.get("last"), dict) else None
        except (OSError, ValueError, AttributeError):
            return None


def nightly_runs(repo):
    """The nightly runs of main, two pages of them (a night has up to two runs), or None if they cannot be listed."""
    out = {}
    for page in (1, 2):
        got = gh_json(["api", "repos/%s/actions/workflows/deep-checks.yml/runs?event=schedule&branch=main&per_page=100&page=%d"
                       % (repo, page), "--jq", ".workflow_runs[] | {id, created_at, run_started_at, run_attempt, status}"])
        if got is None and page == 1:
            return None
        out.update({r["id"]: r for r in got or []})
        if len(got or []) < 100:
            break
    return list(out.values())


def ran_any(jobs):
    """Did a nightly run with these JOBS start any check? One that was put off, or whose plan failed, has only its plan."""
    return any(j.get("conclusion") != "skipped" and j.get("started_at") and job_id(j.get("name", "")) not in (None, "plan") for j in jobs)


def planned_again(repo, runs):
    """{run id: its jobs} of RUNS that were run again by hand, each run given "planned", when its plan started: "Re-run failed
    jobs" keeps the plan, so the attempt's own start would move the run to a night it did not plan."""
    read = {}
    for r in runs:
        if (r.get("run_attempt") or 1) > 1:
            read[r["id"]] = run_jobs(repo, r["id"])
            r["planned"] = plan_start(read[r["id"]] or []) or r["created_at"]
    return read


def date_of(night):
    return datetime.datetime.fromtimestamp(night * 86400 + DUE, datetime.timezone.utc).strftime("%Y-%m-%d")


def nights_lost(repo, runs, night):
    """[{"night", "why"}]: the nights before NIGHT, back to the last one of which a run started a check, newest first.
    RUNS: nightly_runs's. A night before the first run on record is no night lost; one whose jobs cannot be read counts as
    run, and is told by read_history."""
    by, out = {}, []
    for r in runs:
        by.setdefault(night_of(started(r)), []).append(r)
    for n in range(night - 1, max(night - 1 - CARRY_BACK, min(by, default=night) - 1), -1):
        why = "GitHub started no run"
        for r in by.get(n, []):
            jobs = run_jobs(repo, r["id"])
            if not jobs or ran_any(jobs):
                return out
            plan = next((j.get("conclusion") for j in jobs if j.get("name") == "plan"), None)
            why = "run %s %s" % (r["id"], "was put off for the merge queue" if plan == "success" else "has a plan that ended %s" % plan)
        out.append({"night": n, "why": why})
    return out


def cmd_tonight(args):
    _, o = parse_opts(args, {"repo": "", "run-id": "0", "cron": "", "last-cron": "", "out": ""})
    repo, me = o["repo"], int(o["run-id"])
    os.makedirs(o["out"], exist_ok=True)
    runs, lost = nightly_runs(repo), []
    mine = next((r for r in runs or [] if r["id"] == me), None)
    if not mine:   # not in the list, or no list: what this run is not sure of never stops it
        go, why = True, "the nightly runs could not be listed"
        print("::warning::%s: this one runs" % why)
    else:
        night = night_of(started(mine))
        others = [r for r in runs if r["id"] != me]
        planned_again(repo, others)
        lost = nights_lost(repo, others, night)
        twin = next((r["id"] for r in others if night_of(started(r)) == night and ran_any(run_jobs(repo, r["id"]) or [])), None)
        if (mine.get("run_attempt") or 1) > 1:
            go, why = True, "started again by hand"
        elif twin:
            go, why = False, "run %s already ran tonight's turn" % twin
        elif lost:
            go, why = True, "%d nights before this one ran nothing: this one does not stand back for the merge queue" % len(lost)
        elif o["cron"] == o["last-cron"]:
            go, why = True, "the night's last time: it runs whatever the merge queue holds"
        else:
            waits = gh_json(["api", "repos/%s/actions/runs?event=merge_group&status=queued&per_page=50" % repo,
                             "--jq", ".workflow_runs[] | {id}"])
            go = not waits
            why = ("the merge queue could not be looked up" if waits is None else "no merge-queue run waits for a runner" if go else
                   "put off: %d merge-queue runs wait for runners. The night's next run comes at %s (cron, UTC) and runs whatever "
                   "the queue holds" % (len(waits), o["last-cron"]))
            if not go:
                print("::warning title=nightly deep checks put off::" + why)
    with open(os.path.join(o["out"], "carried.json"), "w") as f:
        json.dump(lost, f)
    out_line("go", "yes" if go else "no")
    step = os.environ.get("GITHUB_STEP_SUMMARY")
    if step:
        with open(step, "a") as f:
            f.write("**%s:** %s\n\n" % ("The nightly run goes" if go else "Nothing runs now", why))
    print(why)
    return 0


def read_history(repo, me, night):
    """(nights, before, problems): the nightly runs of main before run ME, newest first, until every unit's last finish
    is known or LOOK_BACK nights are read, and the newest turn's own LAST, for what is older than GitHub keeps. What cannot be read makes a suite look older, never younger."""
    runs = nightly_runs(repo)
    if not runs:
        return [], {}, ["the nightly runs before this one could not be listed" + ("" if runs is None else ": GitHub names none")]
    nights, before, problems = [], None, []
    runs = [r for r in runs if r["id"] != me]
    read = planned_again(repo, runs)
    for r in sorted(runs, key=started, reverse=True):
        if night_of(started(r)) > night:
            continue
        if len(nights) >= LOOK_BACK:
            break
        if r["status"] != "completed":   # two nights at once: what that one took is taken
            got = run_turn(repo, r["id"])
            if got is None:
                problems.append("run %s is still going and its turn could not be read" % r["id"])
            else:
                nights.append({"night": night_of(started(r)), "run": r["id"], "open": True, "units": {
                    u: {"tried": True, "finished": False, "ok": False, "red": False, "minutes": 0} for u in got["picked"]}})
            continue
        jobs = read[r["id"]] if r["id"] in read else run_jobs(repo, r["id"])
        if not jobs:
            problems.append("the jobs of run %s could not be read" % r["id"] + ("" if jobs is None else ": GitHub names none"))
            continue
        if not ran_any(jobs):   # put off, or its plan failed: no turn taken (nights_lost tells of it)
            continue
        results, told = run_results(repo, r["id"])
        problems += [told] if told else []
        nights.append({"night": night_of(started(r)), "run": r["id"], "units": read_night(jobs, results),
                       "waits": [] if r["id"] in read else waits_of(jobs)})   # a job kept from an earlier attempt looks made later
        if before is None:
            before = (run_turn(repo, r["id"]) or {}).get("last")
        last = last_finished(nights)
        if all(finished_in(last, u) is not None for u in units() if suite_of(u) not in CI_SUITES):
            break
    return nights, before or {}, problems


def read_ci_runs(repo, sha):
    """({tool: {"night", "run", "sha"}}, problems): for each of CI_SUITES, the newest CI run of a commit of main up to
    SHA that ran it whole and green. Main only moves to a merge group's own commit, so the merge queue's run of a
    commit is found by that commit's id."""
    out, problems, runs = {}, [], []
    for file, event in (("ci.yml", "merge_group"), ("ci-nightly.yml", "schedule")):
        got = gh_json(["api", "repos/%s/actions/workflows/%s/runs?event=%s&per_page=30" % (repo, file, event), "--jq",
                       ".workflow_runs[] | {id, created_at, head_sha, status}"])
        if got is None:
            problems.append("CI's %s runs could not be listed" % event)
        runs += got or []
    for r in sorted(runs, key=lambda r: (r["head_sha"] == sha, r["created_at"]), reverse=True):   # tonight's commit first
        if len(out) == len(CI_SUITES):
            break
        if r["status"] != "completed":
            continue
        if r["head_sha"] != sha:
            on_main = gh_json(["api", "repos/%s/compare/%s...%s" % (repo, r["head_sha"], sha), "--jq", "{status}"])
            if not on_main or on_main[0]["status"] != "ahead":   # a group that never merged
                continue
        for tool in read_ci(run_jobs(repo, r["id"]) or []):
            out.setdefault(tool, {"night": night_of(r["created_at"]), "run": r["id"], "sha": r["head_sha"]})
    return out, problems


def cmd_nightly(args):
    _, o = parse_opts(args, {"repo": "", "run-id": "0", "out": ""})
    repo, me = o["repo"], int(o["run-id"])
    os.makedirs(o["out"], exist_ok=True)
    head = gh_json(["api", "repos/%s/commits/main" % repo, "--jq", "{sha}"])
    if not head or not re.fullmatch(r"[0-9a-f]{40}", head[0].get("sha") or ""):
        sys.exit("::error::cannot read main's head commit")
    sha = head[0]["sha"]
    made = gh_json(["api", "repos/%s/actions/runs/%d" % (repo, me), "--jq", "{created_at, run_started_at}"])
    # the night the run was due, whenever GitHub started it and however long the plan waited
    night = night_of(started(made[0]) if made else datetime.datetime.now(datetime.timezone.utc).isoformat())
    nights, before, problems = read_history(repo, me, night)
    ci, more = read_ci_runs(repo, sha)
    last = last_finished(nights, before)
    for tool, r in ci.items():
        for u in units():
            if suite_of(u) == tool and (finished_in(last, u) is None or last[u]["night"] <= r["night"]):
                last[u] = {"night": r["night"], "run": r["run"], "ok": True, "survivors": [],
                           "minutes": last[u]["minutes"] if u in last else COST.get(tool, COST_ELSE)}
    covered = {t: r["run"] for t, r in ci.items() if r["sha"] == sha}
    red, seen = {}, set()
    for n in nights:   # newest first: the last night that judged each unit, if it was red
        for u, x in n["units"].items():
            if u not in seen and (x["finished"] or x["red"]):
                seen.add(u)
                if x["red"] or not x["ok"]:
                    red[u] = {"night": x.get("night", n["night"]), "run": n["run"]}
    red = {u: f for u, f in red.items() if suite_of(u) not in ci or ci[suite_of(u)]["night"] < f["night"]}
    wait = expected_wait(nights)
    picked = pick(last, tries_of(nights), covered, night, wait)
    turn = {"night": night, "sha": sha, "picked": picked, "last": last, "red": red, "covered": covered, "units": units(),
            "problems": problems + more + too_long(picked, last, wait), "wait": round(wait, 1), "carried": []}
    if os.path.exists(os.path.join(o["out"], "carried.json")):   # cmd_tonight's
        with open(os.path.join(o["out"], "carried.json")) as f:
            turn["carried"] = json.load(f)
    with open(os.path.join(o["out"], "nightly.json"), "w") as f:
        json.dump(turn, f, indent=1, sort_keys=True)
    tools = [t for t in TOOLS if any(suite_of(u) == t for u in picked)]
    out_line("sha", sha)
    out_line("tools", ",".join(tools) or "all")
    for suite, (_, key, _) in SUITES.items():
        out_line(key, "true" if suite in picked else "false")
    out_line("run_mutation", "true" if tools else "false")
    for key, n in RUNNERS.items():
        out_line(key, str(n))
    lines = ["Tonight's turn: " + ", ".join(picked), "Counted for each job's wait for a runner: %.1f minutes" % wait]
    lines += ["%s: not run again tonight, CI run %s ran it whole on this commit" % x for x in sorted(covered.items())]
    for p in turn["problems"]:
        print("::warning::" + p)
    step = os.environ.get("GITHUB_STEP_SUMMARY")
    if step:
        with open(step, "a") as f:
            f.write("".join(l + "\n\n" for l in lines))
    print("\n".join(lines))
    return 0


def known_red(turn, tonight):
    """{suite: {unit: its last verdict's {"night", "run"}}} of what was red when last judged and was not judged
    tonight. A shard under an old number of shards is forgotten once every shard of today's has finished since."""
    last, out = add_night(turn["last"], tonight, turn["night"], 0), {}
    for u, f in turn.get("red", {}).items():
        x = tonight.get(u, {})
        mine = [v for v in turn["units"] if suite_of(v) == suite_of(u)]
        if x.get("finished") or x.get("red") or (u not in mine and all((finished_in(last, v) or -1) > f["night"] for v in mine)):
            continue
        out.setdefault(suite_of(u), {})[u] = f
    return out


def new_survivors(turn, results):
    """([(result, [names])], [result]): the survivors of tonight's shards that were not among those of the shard's last
    finish, and the shards whose last finish left no list to compare with. By identity, so a moved line is no news; of
    several alike on one identity all are named when there are more than there were. A shard stopped before its end is
    left out if its tool tells a triaged survivor apart only at its end."""
    new, untold = [], []
    for r in results:
        if not r.get("known_by") or (r.get("status") in ("timeout", "crashed") and "live" in TOOLS.get(r.get("tool"), {})):
            continue
        old = turn["last"].get("%s %s/%s" % (r.get("tool"), r.get("shard"), r.get("of")))
        if old is None or old.get("survivors") is None:
            untold.append(r)
            continue
        count = lambda ids, i: list(ids).count(i)
        names = [n for n, i in r["known_by"].items() if count(r["known_by"].values(), i) > count(old["survivors"], i)]
        if names:
            new.append((r, names))
    return new, untold


def suite_ages(turn, tonight, run):
    """[(suite, units picked, of them finished, units, nights since the last finish or None, last run, its verdict)]:
    a suite is as old as its oldest part, tonight's finishes counted. TONIGHT: read_night's of this run."""
    last = add_night(turn["last"], tonight, turn["night"], run)
    rows, known = [], known_red(turn, tonight)
    for suite in list(SUITES) + list(TOOLS):
        mine = [u for u in turn["units"] if suite_of(u) == suite]
        picked = [u for u in turn["picked"] if u in mine]
        done = [u for u in picked if tonight.get(u, {}).get("finished")]
        oldest = None if any(finished_in(last, u) is None for u in mine) else min((last[u] for u in mine), key=lambda f: f["night"])
        ok = suite not in known and all(last[u]["ok"] for u in mine if u in last) and not any(
            tonight.get(u, {}).get("red") for u in mine)
        rows.append((suite, len(picked), len(done), len(mine), None if oldest is None else turn["night"] - oldest["night"],
                     oldest and oldest["run"], "green" if ok else "red"))
    return rows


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

TSAN_STEP = "Chain worker and program chain worker"   # the check's step in the TSan job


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


UPSTREAM = {"fuzz": "fuzz-build", "msan": "openssl-msan"}   # skipped when this one did not run


def cut_short(job, results):
    """Was JOB stopped by the nightly deadline alone, having printed no failure and no survivor?"""
    mine = results_of(job, results)
    return any(r.get("cut") for r in mine) and all(r.get("status") == "ok" or (r.get("cut") and not r.get("found"))
                                                   for r in mine)


def job_verdicts(needs, jobs, results, event, turn=None):
    """(red, not_run, not_due): the due jobs that did not succeed as (name, why); in the nightly run, those its
    deadline refused or cut short with nothing found, the same way; and the names of those not due.
    NEEDS decides (GitHub's own result of each job id); JOBS names a matrix's shards and says why. A red
    job id that JOBS does not explain is named by its id, so a failed lookup hides nothing. In the nightly run
    the timed jobs have continue-on-error, so NEEDS shows them green whatever they did and JOBS decides: a unit
    of TURN (nightly.json) with no job in JOBS is red, and so are a result that is not ok with no job there and a job
    shown green that left no result."""
    plan = needs.get("plan", {}).get("outputs") or {}
    planned = needs.get("plan", {}).get("result") == "success"
    shards = {"mutation (%s %s)" % (r.get("tool"), r.get("shard")): r for r in results if r.get("kind") == "mutation"}
    red, not_run, not_due, explained = [], [], [], set()
    nightly = event == "schedule"
    silent = set()
    if nightly:
        silent = {j.get("name") for j in jobs if no_result(j, results)}
        jobs = settled(jobs, results)
    for j in jobs:
        name, end, failed = j.get("name", ""), j.get("conclusion"), j.get("failed") or []
        jid = job_id(name)
        if name == "summary" or end in ("success", "skipped"):   # a skipped job: by its id, below
            continue
        r = shards.get(name, {})
        late = nightly and (refused(j) or (end == "failure" and cut_short(j, results)))
        if refused(j):
            why = "did not start: the nightly deadline was near"
        elif late:
            why = "cut short at the nightly deadline" + (
                "; its survivors are not known: the tool prints them only at its end"
                if any(x.get("unknown") for x in results_of(j, results)) else ", nothing printed so far")
        elif nightly and r.get("cut") and r.get("survivors"):
            why = "failed: %s survivors printed before the nightly deadline cut it short%s" % (
                r["survivors"], "; some may be triaged" if "live" in TOOLS.get(r.get("tool"), {}) else "")
        elif nightly and any(x.get("cut") and x.get("found") for x in results_of(j, results)):
            why = "failed: it had printed a failure when the nightly deadline cut it short"
        elif any(x.get("status") == "crashed" for x in results_of(j, results) or [r]):
            why = "failed: it crashed before its end, so some of its checks did not run%s" % (
                "; %s survivors printed by then" % r["survivors"] if r.get("survivors") else "")
        elif r.get("status") == "survivors":
            why = "failed: %s of %s mutants survived" % (r.get("survivors"), r.get("mutants"))
        elif r.get("status") == "timeout":
            why = "failed: its time budget ran out before its %s mutants were done" % r.get("mutants")
        elif nightly and name in silent:
            why = "shown green, but it left no result"
        elif end == "failure":
            why = "failed" + (": " + "; ".join(failed) if failed else "")
        else:
            why = {"cancelled": "cancelled", "timed_out": "timed out", None: "did not finish"}.get(end, str(end))
        (not_run if late else red).append((name, why))
        explained.add(jid)
    late_ids = {job_id(n) for n, _ in not_run}
    for jid, v in needs.items():
        end = v.get("result")
        if end == "success" or jid in explained:
            continue
        if end != "skipped":
            red.append((jid, {"failure": "failed", "cancelled": "cancelled"}.get(end, str(end))))
        elif not planned:
            red.append((jid, "did not start: the plan did not succeed"))
        elif UPSTREAM.get(jid) in late_ids:
            not_run.append((jid, "did not start: %s did not run" % UPSTREAM[jid]))
        elif job_due(jid, plan, event):
            red.append((jid, "did not start: skipped, though the plan asked for it"))
        else:
            not_due.append(jid)
    if nightly and planned:
        if turn is None:
            red.append(("plan", "left no record of tonight's turn (nightly.json)"))
        listed = {j.get("name") for j in jobs}
        whole = {job_id(j.get("name") or "") for j in jobs if j.get("conclusion") == "skipped"}   # a skipped matrix is one job
        try:
            built = json.loads(((needs.get("fuzz-build") or {}).get("outputs") or {}).get("targets") or "[]")
        except ValueError:
            built = []
        for u in (turn or {}).get("picked", []):
            tool, _, shard = u.partition(" ")
            if shard and "mutation (%s %s)" % (tool, shard.split("/")[0]) not in listed:
                red.append((u, "was due, and GitHub's list of the run's jobs does not have it"))
            for jid, gone, want in [] if shard else short_of(u, jobs, built):
                if jid not in whole:
                    red.append((jid, "was due, and GitHub's list of the run's jobs has %d of its %d, not %s" % (
                        want - len(gone), want, ", ".join(gone))))
    if nightly:   # the list of jobs is not the only witness
        seen = [r for j in jobs for r in results_of(j, results)]
        red += [(r.get("name") or r.get("artifact"), "its result says %s, and GitHub's list of the run's jobs does not have it"
                 % r.get("status")) for r in results if r.get("status") != "ok" and not any(r is x for x in seen)]
    return red, not_run, not_due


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
    turn = None
    if o["event"] == "schedule" and os.path.exists(os.path.join(src, "deep-nightly", "nightly.json")):
        with open(os.path.join(src, "deep-nightly", "nightly.json")) as f:
            turn = json.load(f)
    red, not_run, not_due = job_verdicts(needs, jobs, results, o["event"], turn)
    tonight = read_night(settled(jobs, results), results) if turn else {}
    ages = suite_ages(turn, tonight, int(os.environ.get("GITHUB_RUN_ID", "0"))) if turn else []
    known = known_red(turn, tonight) if turn else {}
    new, untold = new_survivors(turn, results) if turn else ([], [])
    limit = lambda suite: STALE_NIGHTS["suite" if suite in SUITES else "mutation"]
    stale = [a for a in ages if a[4] is None or a[4] > limit(a[0])]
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
    if new:
        count = sum(len(names) for _, names in new)
        lines += ["**NEW: %d survivors that were not there when their shard last finished:**" % count, ""]
        for r, names in new:
            old = turn["last"]["%s %s/%s" % (r["tool"], r["shard"], r["of"])]
            lines += ["- %s, new since run %s: %s" % (r["name"], old["run"], n) for n in names]
        lines.append("")
        print("::error title=%d new survivors::%s" % (count, "; ".join("%s: %s" % (r["name"], n) for r, names in new for n in names)[:900]))
    if untold:
        lines += ["Survivors not compared with the time before, which left no list: %s." % ", ".join(r["name"] for r in untold), ""]
    lines.append("%d shards: %d ok, %d with surviving mutants only, %d failed or stopped (%d of them broken "
                 "runners); %d surviving mutants." % (len(results), len(results) - len(bad), len(only),
                                                      len(bad) - len(only), len(broken), len(survivors)))
    if red:
        lines += ["", "**RED: %d jobs that were due did not succeed** (the summary fails):" % len(red), ""]
        lines += ["- %s: %s" % x for x in red]
        print("::error title=%d due jobs did not succeed::%s" % (len(red), ", ".join(n for n, _ in red)[:900]))
    if stale:
        told = ["%s: %s" % (a[0], "not finished in any night on record" if a[4] is None else
                            "last finished %d nights ago (run %s), more than %d" % (a[4], a[5], limit(a[0]))) for a in stale]
        lines += ["", "**STALE: %d suites have not finished for too long** (the summary fails):" % len(stale), ""] + ["- " + t for t in told]
        print("::error title=%d suites not finished for too long::%s" % (len(stale), "; ".join(told)[:900]))
    if not_run:
        lines += ["", "**NOT RUN: %d jobs the night had no time for** (the summary fails). No check of these failed: what "
                  "they would have found is not known, and each keeps its age:" % len(not_run), ""]
        lines += ["- %s: %s" % x for x in not_run]
        print("::error title=%d jobs not run (no check of these failed)::%s" % (len(not_run), ", ".join(n for n, _ in not_run)[:900]))
    if (turn or {}).get("carried"):
        told = ["the night of %s: %s" % (date_of(x["night"]), x["why"]) for x in turn["carried"]]
        lines += ["", "**CARRIED: %d nights before this one ran nothing.** Their turn was not lost: tonight's is the one that was due "
                  "first, and every later one moved with it:" % len(told), ""] + ["- " + x for x in told]
        lines += ["- carried to tonight: " + ", ".join(turn["picked"])]
        print("::warning title=%d nights ran no deep check::%s" % (len(told), "; ".join(told)[:900]))
    if known:
        told = []
        for s, us in known.items():
            runs = sorted({(f["night"], f["run"]) for f in us.values()}, reverse=True)   # each run once, with its parts
            shards = lambda x: " ".join(u.partition(" ")[2] for u, f in us.items() if (f["night"], f["run"]) == x)
            told.append("%s: %d of its parts: %s" % (s, len(us), "; ".join("%s in run %s, %d nights ago" % (
                shards(x) or "the suite", x[1], turn["night"] - x[0]) for x in runs)))
        lines += ["", "**KNOWN RED: %d suites were red when they last ran, and those parts did not run again tonight:**" % len(known), ""]
        lines += ["- " + t for t in told]
        print("::warning title=%d suites still red from an earlier night::%s" % (len(known), "; ".join(told)[:900]))
    if not_due:
        lines += ["", "Not due %s: %s." % ("tonight" if o["event"] == "schedule" else "in this run", ", ".join(not_due))]
    if ages:
        lines += ["", "## Each suite's age", "",
                  "Nights since its oldest part last ran to its end, tonight counted; its last verdict.", "",
                  "| Suite | Units run tonight | Nights | Last finished in run | Last verdict |", "|---|---|---|---|---|"]
        for suite, n, done, of, age, run, verdict in ages:
            ci = turn["covered"].get(suite)
            lines.append("| %s | %s | %s | %s | %s |" % (
                suite, "CI run %s ran it whole on this commit" % ci if ci else "not its turn" if not n else
                "%d of %d, %d finished" % (n, of, done), "never on record" if age is None else age, run or "", verdict if run else ""))
        lines += ["", *("- %s" % p for p in turn["problems"])]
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
    return 1 if unproven or broken or red or not_run or stale else 0


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, args = sys.argv[1], sys.argv[2:]
    fn = {"plan": cmd_plan, "lists": cmd_lists, "mutate": cmd_mutate, "tests": cmd_tests,
          "regtest-tests": cmd_regtest_tests, "regtest-times": cmd_regtest_times, "run": cmd_run, "summary": cmd_summary,
          "tonight": cmd_tonight, "nightly": cmd_nightly}.get(cmd)
    if not fn:
        sys.exit(__doc__)
    return fn(args) or 0


if __name__ == "__main__":
    sys.exit(main())
