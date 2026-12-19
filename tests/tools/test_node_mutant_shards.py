#!/usr/bin/env python3
"""Test for tools/mutate-node.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_node_mutant_shards.py

1. pick(): for the real list (tests/node/mutants.txt and its folder) and the
   committed weights, at 1 to 12 shards, every mutant is in exactly one shard,
   each shard keeps list order, and the split is the same whatever order the
   list comes in.
2. The committed weights at CI's 12 shards: no shard above 35 minutes of
   mutant time (with about 3 of setup and runners a fifth slower now and then,
   under the job's 60). When this fails, refresh the weights
   (tools/node-mutant-weights.py) or add a shard (docs/notes/ci.md).
3. --check-manifests, the CLI CI's "node mutants" runs, on the real list:
   twelve good manifests pass; it fails, naming the fault, when a shard is
   missing or doubled, a mutant ran twice or not at all, a shard ran other
   mutants than it was given, or the selection is not the list (a mutant
   left out of every shard).
4. tools/node-mutant-weights.py on made-up job logs: each mutant's time is
   from the line before its result line, the first from the "unmutated tree
   built" line; in an older log (no such line) the first is not timed; the
   weight is the median over the logs; --prune drops mutants seen in none.
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import random
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "mutate-node.py")
WTOOL = os.path.join(ROOT, "tools", "node-mutant-weights.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("mutate_node", TOOL)
mn = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mn)
ts = mn.time_shards
MUTANTS, _ = mn.load(os.path.join(ROOT, "tests/node/mutants.txt"))
NAMES = [m[0] for m in MUTANTS]


def test_pick():
    weights, default = ts.load_weights(mn.WEIGHTS)
    check(len(NAMES) > 100 and len(set(NAMES)) == len(NAMES), "the list: %d mutants, each name once" % len(NAMES))
    shuffled = list(MUTANTS)
    random.Random(7).shuffle(shuffled)
    for n in range(1, 13):
        parts = [mn.pick(MUTANTS, k, n, weights, default)[0] for k in range(n)]
        flat = [m[0] for p in parts for m in p]
        check(sorted(flat) == sorted(NAMES) and len(flat) == len(set(flat)),
              "%d shards: each of %d mutants in exactly one shard" % (n, len(NAMES)))
        check(all([m for m in MUTANTS if m in p] == p for p in parts), "%d shards: each shard in list order" % n)
        again = [set(m[0] for m in mn.pick(shuffled, k, n, weights, default)[0]) for k in range(n)]
        check(again == [set(m[0] for m in p) for p in parts], "%d shards: the same split whatever the list order" % n)
    try:
        mn.pick([("a", "f", "x", "y", 0), ("b", "f", "x", "y", 0), ("a", "g", "x", "y", 0)], 0, 2, {}, 1)
        check(False, "a name listed twice is refused")
    except AssertionError:
        check(True, "a name listed twice is refused")


def test_committed_weights():
    weights, default = ts.load_weights(mn.WEIGHTS)
    _, load = mn.pick(MUTANTS, 0, 12, weights, default)
    unweighed = [x for x in NAMES if x not in weights]
    print("     12 shards, minutes of mutant time: %s (%d mutants at the default %ss)" % (
        " ".join("%.1f" % (t / 60) for t in load), len(unweighed), default))
    check(max(load) <= 35 * 60, "the committed weights: no shard of 12 above 35 minutes")


def manifests(tmp, parts, selection, n=12):
    paths = []
    for k, p in enumerate(parts):
        path = os.path.join(tmp, "m%d-%d.json" % (k, len(paths)))
        ts.write_manifest(path, p.get("shard", k), n, selection, p["assigned"], p["ran"])
        paths.append(path)
    return paths


def check_cli(paths):
    r = subprocess.run([sys.executable, "-I", TOOL, "--check-manifests", ROOT] + paths,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def test_manifests():
    weights, default = ts.load_weights(mn.WEIGHTS)
    shards = [[m[0] for m in mn.pick(MUTANTS, k, 12, weights, default)[0]] for k in range(12)]
    good = [{"assigned": s, "ran": s} for s in shards]
    with tempfile.TemporaryDirectory() as tmp:
        code, out = check_cli(manifests(tmp, good, NAMES))
        check(code == 0 and "12 shards ran each of the %d selected mutants exactly once" % len(NAMES) in out,
              "twelve good manifests pass")

        def fails(parts, selection, want, what):
            code, out = check_cli(manifests(tmp, parts, selection))
            check(code == 1 and want in out, what + " fails (%s)" % want)

        fails(good[:11], NAMES, "want 0 to 11 once each", "a shard missing")
        fails(good + [good[0]], NAMES, "want 0 to 11 once each", "a shard doubled")
        x = shards[1][0]
        twice = [dict(g) for g in good]
        twice[2] = {"assigned": shards[2] + [x], "ran": shards[2] + [x]}
        fails(twice, NAMES, "%s ran 2 times" % x, "a mutant run in two shards")
        notrun = [dict(g) for g in good]
        notrun[3] = {"assigned": shards[3], "ran": shards[3][1:]}
        fails(notrun, NAMES, "shard 3 ran %d mutants, was given %d" % (len(shards[3]) - 1, len(shards[3])),
              "a shard stopping short")
        fails(notrun, NAMES, "%s ran 0 times" % shards[3][0], "a mutant never run")
        # the shards agree with each other but left a listed mutant out (a stale list)
        y = shards[4][0]
        left = [dict(g) for g in good]
        left[4] = {"assigned": shards[4][1:], "ran": shards[4][1:]}
        fails(left, [z for z in NAMES if z != y], "1 missing (%s)" % y, "a selection without a listed mutant")
        odd = manifests(tmp, good, NAMES)
        with open(odd[5]) as f:
            m = json.load(f)
        m["selection"] = m["selection"][1:]
        with open(odd[5], "w") as f:
            json.dump(m, f)
        code, out = check_cli(odd)
        check(code == 1 and "shard 5 saw another selection" in out, "shards that saw different selections fail")


LOG_NEW = """2026-12-17T07:41:32.0158796Z shard 2 of 6: 3 mutants
2026-12-17T07:43:40.0000000Z unmutated tree built and its tests pass
2026-12-17T07:43:44.5000000Z killed   m-a (by node_route)
2026-12-17T07:43:54.5000000Z SURVIVED m-b (triaged: untested: x)
2026-12-17T07:43:55.0000000Z NOTE     m-b is killed but still triaged: drop its triage line
2026-12-17T07:44:04.5000000Z NOBUILD  m-c
2026-12-17T07:44:04.6000000Z          core/node/x.c:1: error: y
2026-12-17T07:44:07.5000000Z BROKEN   m-d (occurs 0 times)
2026-12-17T07:44:30.0000000Z mutants 4: killed 1, survived 1 (triaged 1), not applied or not compiled 2, 30 s
"""
LOG_OLD = """2026-12-17T05:00:00.0000000Z shard 2 of 6: 3 mutants
2026-12-17T05:02:00.0000000Z killed   m-a (by node_route)
2026-12-17T05:02:20.0000000Z killed   m-b (by node)
2026-12-17T05:02:21.0000000Z killed   m-c (by node)
"""


def test_weights_tool():
    with tempfile.TemporaryDirectory() as tmp:
        logs = []
        for i, text in enumerate([LOG_NEW, LOG_OLD]):
            logs.append(os.path.join(tmp, "job%d.log" % i))
            with open(logs[-1], "w") as f:
                f.write(text)
        w = os.path.join(tmp, "w.json")
        with open(w, "w") as f:
            json.dump({"about": "x", "default_s": 20, "tests": {"m-a": 99, "gone": 7}}, f)
        r = subprocess.run([sys.executable, "-I", WTOOL, "--weights", w] + logs,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(w) as f:
            got = json.load(f)["tests"]
        # m-a: 4.5 (new log; the old log's first mutant is not timed); m-b: median of 10 and 20;
        # m-c: median of 10 and 1; m-d: 3
        want = {"gone": 7, "m-a": 4.5, "m-b": 15.0, "m-c": 5.5, "m-d": 3.0}
        check(r.returncode == 0 and got == want, "weights from the logs' time stamps: %s" % got)
        r = subprocess.run([sys.executable, "-I", WTOOL, "--weights", w, "--prune", logs[0]],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(w) as f:
            got = json.load(f)["tests"]
        check(r.returncode == 0 and got == {"m-a": 4.5, "m-b": 10.0, "m-c": 10.0, "m-d": 3.0},
              "--prune keeps only the mutants seen: %s" % got)


if __name__ == "__main__":
    test_pick()
    test_committed_weights()
    test_manifests()
    test_weights_tool()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        sys.exit(1)
    print("PASS")
