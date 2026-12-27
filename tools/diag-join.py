#!/usr/bin/env python3
"""Join diagnostic traces of several processes by message digest
(spec/diagnostics.md 5.6, DG-R10, DG-6).

    python3 -I tools/diag-join.py [--json] TRACE TRACE [TRACE ...]

Each TRACE is one process's entries: a full export file (gzip JSON Lines,
manifest first), or plain JSON Lines (one entry per line; a "diag-entry "
prefix, as gazpacho-test --test-diag-dump prints, is allowed). Nothing is
written anywhere; the answer goes to standard output.

A message is the same byte string on both sides of a link, so its msg_digest
is the same in the sender's net.send (frame_digests) or net.frame_own (dir
out) and in the receiver's net.recv (frame_digests) or net.frame_own (dir
in). Each message out is paired with one message in of another trace with
the same digest, in order. The output is one line per pair:

    A#run:seq net.send -> B#run:seq net.recv  digest

then the counts: pairs, messages out with no receiver among the traces
given (in flight at a stop, or to a process not given), messages in with no
sender among them. --json prints {"pairs": [...], "unpaired_out": N,
"unpaired_in": N} instead.

Redacted exports cannot be joined: their digests are pseudonyms keyed per
export (12.3), so the same message has another name in each. They are
refused, as is a trace with no message entries at all.
"""
import collections
import gzip
import json
import os
import sys


def read_trace(path):
    with open(path, "rb") as f:
        raw = f.read()
    if raw[:2] == b"\x1f\x8b":
        raw = gzip.decompress(raw)
    entries = []
    for n, line in enumerate(raw.decode("utf-8").splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        if line.startswith("diag-entry "):
            line = line[len("diag-entry "):]
        try:
            e = json.loads(line)
        except ValueError:
            raise SystemExit("diag-join: %s line %d is not JSON" % (path, n))
        if e.get("manifest") == 1:
            if e.get("level") != "full":
                raise SystemExit("diag-join: %s is a %s export: its digests are pseudonyms of that export alone "
                                 "and cannot be joined; make full exports" % (path, e.get("level")))
            continue
        entries.append(e)
    return entries


def messages(name, entries):
    """(dir, digest, label) per message, in the trace's order (run, then seq)."""
    out = []
    for e in sorted(entries, key=lambda e: (str(e.get("run")), e.get("seq", 0))):
        t = e.get("type")
        label = "%s#%s:%s %s" % (name, str(e.get("run", ""))[:8], e.get("seq"), t)
        if t == "net.send":
            out += [("out", d, label) for d in e.get("frame_digests", [])]
        elif t == "net.recv":
            out += [("in", d, label) for d in e.get("frame_digests", [])]
        elif t == "net.frame_own" and e.get("msg_digest"):
            out.append((e.get("dir"), e["msg_digest"], label))
    for _, d, _ in out:
        if ":" in str(d):
            raise SystemExit("diag-join: %s holds pseudonymised digests (%s...): a redacted trace cannot be joined"
                             % (name, str(d)[:12]))
    return out


def join(traces):
    """traces: [(name, entries)]. (pairs, unpaired_out, unpaired_in)."""
    ins = collections.defaultdict(collections.deque)   # digest -> receivers, in order
    outs = []
    for name, entries in traces:
        for d, g, label in messages(name, entries):
            if d == "in":
                ins[g].append((name, label))
            elif d == "out":
                outs.append((name, g, label))
    pairs, unpaired_out = [], 0
    for name, g, label in outs:
        q = ins.get(g)
        # the receiver is another process: a message never comes back to its sender
        hit = next((i for i, (n, _) in enumerate(q or ()) if n != name), None)
        if hit is None:
            unpaired_out += 1
            continue
        _, rlabel = q[hit]
        del q[hit]
        pairs.append((label, rlabel, g))
    unpaired_in = sum(len(q) for q in ins.values())
    return pairs, unpaired_out, unpaired_in


def main(argv):
    as_json = "--json" in argv
    paths = [a for a in argv if a != "--json"]
    if len(paths) < 2 or any(p.startswith("-") for p in paths):
        print(__doc__, file=sys.stderr)
        return 2
    traces = []
    for p in paths:
        entries = read_trace(p)
        if not any(e.get("type") in ("net.send", "net.recv", "net.frame_own") for e in entries):
            raise SystemExit("diag-join: %s has no message entries" % p)
        traces.append((os.path.basename(p), entries))
    pairs, uo, ui = join(traces)
    if as_json:
        print(json.dumps({"pairs": [{"out": a, "in": b, "digest": g} for a, b, g in pairs],
                          "unpaired_out": uo, "unpaired_in": ui}))
    else:
        for a, b, g in pairs:
            print("%s -> %s  %s" % (a, b, g))
        print("pairs %d, out with no receiver %d, in with no sender %d" % (len(pairs), uo, ui))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except SystemExit as e:
        if isinstance(e.code, str):
            print(e.code, file=sys.stderr)
            sys.exit(1)
        raise
