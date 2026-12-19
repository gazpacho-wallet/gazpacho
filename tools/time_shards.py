"""Shards by measured time, and the proof that one run's shards did each item once.

Used by tools/valgrind-tests.py (CI's valgrind shards, items are tests) and
tools/mutate-node.py (CI's node mutant shards, items are mutants). A weights
file holds {"default_s": S, "tests": {NAME: seconds}}: each item's measured
time in CI; an item it does not list counts as default_s.

split() deals the items longest first, each to the shard with the least time
so far (ties: the lower shard, then name order), and raises unless the shards
hold each item exactly once. Every shard job computes the same split from the
same selection. Each job writes a manifest (write_manifest: the selection, its
shard, the items it was given and the items it ran); check_manifests() passes
only if one run's manifests have one selection, are shards 0 to N-1 once
each, each ran what it was given, and between them every selected item ran
exactly once. Standard library only.
"""
import json


def load_weights(path):
    with open(path) as f:
        data = json.load(f)
    default = data["default_s"]
    tests = data["tests"]
    if not isinstance(default, (int, float)) or default <= 0 or not all(
            isinstance(v, (int, float)) and v >= 0 for v in tests.values()):
        raise ValueError("%s: default_s must be > 0 and every weight >= 0" % path)
    return tests, default


def split(names, n, weights, default):
    """The N shards of names, by time: longest first, each to the least loaded shard."""
    shards, load = [[] for _ in range(n)], [0.0] * n
    for name in sorted(names, key=lambda x: (-weights.get(x, default), x)):
        k = min(range(n), key=lambda i: (load[i], i))
        shards[k].append(name)
        load[k] += weights.get(name, default)
    # the proof that the split is a partition: every name once, in exactly one shard
    count = {}
    for sh in shards:
        for name in sh:
            count[name] = count.get(name, 0) + 1
    bad = sorted(x for x in set(names) | set(count) if count.get(x, 0) != 1 or names.count(x) != 1)
    if bad:
        raise AssertionError("shards do not hold each test exactly once: %s" % ", ".join(bad))
    return shards, load


def write_manifest(path, shard, n, selection, assigned, ran):
    with open(path, "w") as f:
        json.dump({"shard": shard, "n": n, "selection": sorted(selection), "assigned": sorted(assigned),
                   "ran": sorted(ran)}, f, indent=1)


def check_manifests(paths, what="the valgrind shards", item="test", expect=None):
    """CI's proof across the shard jobs: one run's manifests cover the selection exactly once.
    expect: if given, the selection must be exactly these names (the full list, read apart)."""
    ms = []
    for path in paths:
        with open(path) as f:
            ms.append(json.load(f))
    if not ms:
        print("FAIL: no manifests")
        return 1
    n, selection = ms[0]["n"], ms[0]["selection"]
    errors = []
    if sorted(m["shard"] for m in ms) != list(range(n)):
        errors.append("shards %s, want 0 to %d once each" % (sorted(m["shard"] for m in ms), n - 1))
    for m in ms:
        if m["n"] != n or m["selection"] != selection:
            errors.append("shard %s saw another selection or shard count" % m["shard"])
        if sorted(m["ran"]) != sorted(m["assigned"]):
            errors.append("shard %s ran %d %ss, was given %d" % (m["shard"], len(m["ran"]), item, len(m["assigned"])))
    if expect is not None and sorted(selection) != sorted(expect):
        missing = sorted(set(expect) - set(selection))
        extra = sorted(set(selection) - set(expect))
        errors.append("the shards' selection is not the list: %d missing (%s), %d not listed (%s)" % (
            len(missing), " ".join(missing[:10]), len(extra), " ".join(extra[:10])))
    ran = {}
    for m in ms:
        for name in m["ran"]:
            ran[name] = ran.get(name, 0) + 1
    if len(set(selection)) != len(selection):
        errors.append("the selection names a %s twice" % item)
    for name in sorted(set(selection) | set(ran)):
        if ran.get(name, 0) != 1:
            errors.append("%s ran %d times across the shards, not once" % (name, ran.get(name, 0)))
    if errors:
        print("FAIL: %s did not run each %s exactly once:\n  %s" % (what, item, "\n  ".join(errors)))
        return 1
    print("PASS: %d shards ran each of the %d selected %ss exactly once" % (n, len(selection), item))
    return 0
