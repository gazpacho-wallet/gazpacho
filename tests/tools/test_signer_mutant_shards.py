#!/usr/bin/env python3
"""Test for tools/mutate-signer.py's shards by measured time and their manifests.

    python3 -I tests/tools/test_signer_mutant_shards.py

1. pick(): for the real list (signer/tests/mutants.txt and its folder) and the
   committed weights, at 1 to 6 shards, every mutant is in exactly one shard,
   each shard keeps list order, and the split is the same whatever order the
   list comes in; a name listed twice is refused.
2. CI's shard count is one number: the shard jobs' names, their matrix, the
   --shard argument, the manifests the job "signer mutants" wants (ci.yml) and
   the agent runs' heavy suite (agent-run.yml) all say the same N.
3. The committed weights at that N: no shard above 25 minutes of mutant time
   (with about 3 of setup and runners a fifth slower now and then, under the
   job's 45). When this fails, refresh the weights
   (tools/node-mutant-weights.py --signer) or add a shard (docs/notes/ci.md).
4. --check-manifests, the CLI CI's "signer mutants" runs, on the real list:
   N good manifests pass; it fails, naming the fault, when a shard is missing
   or doubled, a mutant ran twice or not at all, a shard ran other mutants
   than it was given, or the selection is not the list.
5. The tool itself, on the check-tags.py mutants only (no build: each runs
   tests/tools/test_check_tags.py on a copy): two shards, each writes a
   manifest, the two cover those mutants once, and the "unmutated tree built"
   line reaches the pipe before the run ends (line-buffered output, which the
   weights are read from).
6. tools/node-mutant-weights.py --signer on a made-up job log: the signer's
   result words ("triaged", "BAD" as well) are timed, into the given file.
Standard library only; nothing is built.
"""
import importlib.util
import json
import os
import random
import re
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "mutate-signer.py")
WTOOL = os.path.join(ROOT, "tools", "node-mutant-weights.py")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


spec = importlib.util.spec_from_file_location("mutate_signer", TOOL)
ms = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ms)
ts = ms.time_shards
MUTANTS, _ = ms.load(os.path.join(ROOT, "signer", "tests", "mutants.txt"))
NAMES = [m[0] for m in MUTANTS]


def ci_shards():
    """N, as each place of the two workflows says it (all must agree)."""
    with open(os.path.join(ROOT, ".github", "workflows", "ci.yml")) as f:
        ci = f.read()
    with open(os.path.join(ROOT, ".github", "workflows", "agent-run.yml")) as f:
        agent = f.read()
    found = {
        "job name": re.findall(r"name: signer mutants \(shard \$\{\{ matrix\.shard \}\} of (\d+)\)", ci),
        "--shard": re.findall(r"mutate-signer\.py .*--shard \$\{\{ matrix\.shard \}\}/(\d+)", ci),
        "manifests wanted": re.findall(r'\[ "\$#" = (\d+) \].*signer mutant manifests', ci),
        "agent-run": re.findall(r'"signer mutants \(shard %d of (\d+)\)"', agent),
    }
    m = re.search(r"signer-mutants-shard:.*?shard: \[([0-9, ]+)\]", ci, re.S)
    found["matrix"] = [str(len(m.group(1).split(",")))] if m else []
    return found


def test_pick():
    weights, default = ts.load_weights(ms.WEIGHTS)
    check(len(NAMES) > 100 and len(set(NAMES)) == len(NAMES), "the list: %d mutants, each name once" % len(NAMES))
    shuffled = list(MUTANTS)
    random.Random(7).shuffle(shuffled)
    for n in range(1, 7):
        parts = [ms.pick(MUTANTS, k, n, weights, default)[0] for k in range(n)]
        flat = [m[0] for p in parts for m in p]
        check(sorted(flat) == sorted(NAMES) and len(flat) == len(set(flat)),
              "%d shards: each of %d mutants in exactly one shard" % (n, len(NAMES)))
        check(all([m for m in MUTANTS if m in p] == p for p in parts), "%d shards: each shard in list order" % n)
        again = [set(m[0] for m in ms.pick(shuffled, k, n, weights, default)[0]) for k in range(n)]
        check(again == [set(m[0] for m in p) for p in parts], "%d shards: the same split whatever the list order" % n)
    try:
        ms.pick([("a", "f", "x", "y", 0), ("b", "f", "x", "y", 0), ("a", "g", "x", "y", 0)], 0, 2, {}, 1)
        check(False, "a name listed twice is refused")
    except AssertionError:
        check(True, "a name listed twice is refused")


def shard_count():
    found = ci_shards()
    values = set(v for vs in found.values() for v in vs)
    check(all(len(vs) == 1 for vs in found.values()) and len(values) == 1,
          "CI's shard count is said once in each place, the same everywhere: %s" % found)
    return int(values.pop()) if len(values) == 1 else 3


def test_committed_weights(n):
    weights, default = ts.load_weights(ms.WEIGHTS)
    _, load = ms.pick(MUTANTS, 0, n, weights, default)
    unweighed = [x for x in NAMES if x not in weights]
    print("     %d shards, minutes of mutant time: %s (%d mutants at the default %ss)" % (
        n, " ".join("%.1f" % (t / 60) for t in load), len(unweighed), default))
    check(max(load) <= 25 * 60, "the committed weights: no shard of %d above 25 minutes" % n)


def manifests(tmp, parts, selection, n):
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


def test_manifests(n):
    weights, default = ts.load_weights(ms.WEIGHTS)
    shards = [[m[0] for m in ms.pick(MUTANTS, k, n, weights, default)[0]] for k in range(n)]
    good = [{"assigned": s, "ran": s} for s in shards]
    with tempfile.TemporaryDirectory() as tmp:
        code, out = check_cli(manifests(tmp, good, NAMES, n))
        check(code == 0 and "%d shards ran each of the %d selected mutants exactly once" % (n, len(NAMES)) in out,
              "%d good manifests pass" % n)

        def fails(parts, selection, want, what):
            code, out = check_cli(manifests(tmp, parts, selection, n))
            check(code == 1 and want in out, what + " fails (%s)" % want)

        want_all = "want 0 to %d once each" % (n - 1)
        fails(good[:-1], NAMES, want_all, "a shard missing")
        fails(good + [good[0]], NAMES, want_all, "a shard doubled")
        x = shards[0][0]
        twice = [dict(g) for g in good]
        twice[1] = {"assigned": shards[1] + [x], "ran": shards[1] + [x]}
        fails(twice, NAMES, "%s ran 2 times" % x, "a mutant run in two shards")
        notrun = [dict(g) for g in good]
        notrun[1] = {"assigned": shards[1], "ran": shards[1][1:]}
        fails(notrun, NAMES, "shard 1 ran %d mutants, was given %d" % (len(shards[1]) - 1, len(shards[1])),
              "a shard stopping short")
        fails(notrun, NAMES, "%s ran 0 times" % shards[1][0], "a mutant never run")
        # the shards agree with each other but left a listed mutant out (a stale list)
        y = shards[-1][0]
        left = [dict(g) for g in good]
        left[-1] = {"assigned": shards[-1][1:], "ran": shards[-1][1:]}
        fails(left, [z for z in NAMES if z != y], "1 missing (%s)" % y, "a selection without a listed mutant")
        odd = manifests(tmp, good, NAMES, n)
        with open(odd[1]) as f:
            m = json.load(f)
        m["selection"] = m["selection"][1:]
        with open(odd[1], "w") as f:
            json.dump(m, f)
        code, out = check_cli(odd)
        check(code == 1 and "shard 1 saw another selection" in out, "shards that saw different selections fail")


def test_tool_run():
    tags = [m[0] for m in MUTANTS if m[1] == "tools/check-tags.py"]
    check(len(tags) >= 2, "the list has check-tags.py mutants to run (%d)" % len(tags))
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for k in range(2):
            paths.append(os.path.join(tmp, "manifest-%d.json" % k))
            start = time.time()
            p = subprocess.Popen([sys.executable, "-I", TOOL, ROOT, os.path.join(tmp, "work"), "--shard", "%d/2" % k,
                                  "--manifest", paths[-1]] + tags,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            seen, lines = None, []
            for line in p.stdout:
                lines.append(line)
                if line.startswith("unmutated tree built"):
                    seen = time.time()
            code = p.wait()
            end = time.time()
            out = "".join(lines)
            check(code == 0 and "shard %d of 2: " % k in out, "shard %d of 2 of the check-tags.py mutants passes" % k)
            if code:
                print(out[-2000:])
            # each of its mutants runs a test of about a second: a block-buffered pipe would deliver the line at exit
            mine = len(re.findall(r"^(?:killed|triaged) ", out, re.M))
            check(seen is not None and (mine < 2 or end - seen >= 0.5),
                  "shard %d: the line before the first mutant arrives while the run goes on (%.1f s before its end)"
                  % (k, end - seen if seen else -1))
        ms_ = []
        for path in paths:
            with open(path) as f:
                ms_.append(json.load(f))
        ran = sorted(x for m in ms_ for x in m["ran"])
        check(ran == sorted(tags) and all(m["selection"] == sorted(tags) for m in ms_),
              "the two shards' manifests: each check-tags.py mutant ran once")
        check(ts.check_manifests(paths, "the signer mutant shards", "mutant") == 0, "the two manifests check")


LOG = """2026-12-18T07:41:32.0158796Z shard 1 of 3: 4 mutants
2026-12-18T07:43:40.0000000Z unmutated tree built and its tests pass
2026-12-18T07:43:44.5000000Z killed   s-a
2026-12-18T07:43:54.5000000Z triaged  s-b (equivalent: x)
2026-12-18T07:44:04.5000000Z BAD      s-c (does not compile)
2026-12-18T07:44:04.6000000Z signer/x.c:1: error: y
2026-12-18T07:44:07.5000000Z SURVIVED s-d
2026-12-18T07:44:30.0000000Z 4 mutants: 1 killed, 1 survived untriaged, 1 triaged, 1 bad, 50 s
"""


def test_weights_tool():
    with tempfile.TemporaryDirectory() as tmp:
        log = os.path.join(tmp, "job.log")
        with open(log, "w") as f:
            f.write(LOG)
        w = os.path.join(tmp, "w.json")
        with open(w, "w") as f:
            json.dump({"about": "x", "default_s": 20, "tests": {"s-a": 99, "gone": 7}}, f)
        r = subprocess.run([sys.executable, "-I", WTOOL, "--signer", "--weights", w, log],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(w) as f:
            got = json.load(f)["tests"]
        want = {"gone": 7, "s-a": 4.5, "s-b": 10.0, "s-c": 10.0, "s-d": 3.0}
        check(r.returncode == 0 and got == want, "--signer: weights from the log's time stamps: %s" % got)


if __name__ == "__main__":
    test_pick()
    n = shard_count()
    test_committed_weights(n)
    test_manifests(n)
    test_tool_run()
    test_weights_tool()
    if failures:
        print("FAIL: %d checks failed" % len(failures))
        sys.exit(1)
    print("PASS")
