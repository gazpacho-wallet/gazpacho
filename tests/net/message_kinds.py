#!/usr/bin/env python3
"""net_message_kinds: every message kind the code sends or takes is in the transport's table, in the spec's list and goes
the same way in both.

    python3 -I tests/net/message_kinds.py ROOT PROBE_TEST PROBE_RELEASE

The fault this is for: the host sent force_notice (257), the node's tests handed it to the member's node above the
transport, and the transport of every real member dropped it, unknown, without a line.

Five lists are held against each other:
  SENT    every place in core/, program/ and ports/net that hands a message to the transport, and the constant or the
          function its kind comes from (SITES; a place not named there fails, so a new one is looked at once);
  NAMED   every numbered constant of a message kind in the headers (a constant with KIND in its name that is in neither
          of the two lists below fails);
  NODE    the kinds the node routes, asked of gz_route_family in both builds (test_message_kinds.c);
  TABLE   the kinds the transport knows and their direction, asked of gz_env_check in both builds;
  SPEC    the kinds of spec/messages.md (4.1, 14.1, 14.11, 14.12) and their direction.

Each run first breaks the lists on purpose, one kind and one direction at a time, and fails if a break is not noticed.
Standard library only."""
import glob
import os
import re
import subprocess
import sys

H2M, M2H, EITHER = "host to member", "member to host", "either"

# Constants that are a message's kind (messages.md 4.1), by name.
MESSAGE = re.compile(r"^(GZ_MSG_KIND_\w+|GZ_ENV_KIND_\w+|GZ_KIND_\w+|GZ_DISC_KIND_\w+|GZ_XF_NOTICE_KIND|GZ_CH_RUNG_SIGS_KIND"
                     r"|GZ_TE_KIND|GZP_KIND_TEST)$")
# Constants with KIND in their name that are something else.
OTHER = re.compile(r"^(GZ_XE_KIND_\w+|GZ_VFA_KIND_\w+|GZ_ACTF_KIND|GZ_ACTX_SPEND_KIND|GZ_JOURNAL_KIND_\w+|GZ_TW_KIND_\w+"
                   r"|GZ_TWW_\w+|GZD_ARG_KIND_N|GZ_RULE_TREE_C8_LEAF_KIND|GZ_CHFS_KINDS|SLOT_KIND_\w+|DROP_KIND"
                   r"|SP_KIND|BE_KIND|J1_KIND_LADDER|J1F_KIND|FD_KIND|RS_KIND_READY|GZ_SEND_KIND_RESERVED)$")   # the last: a send the transport closes the link for (handoff.c), no message
RANGE_ENDS = re.compile(r"_(FIRST|LAST)$")

# Every hand-over: (file, the kind as written there) -> how the kinds that pass it are known.
CONST, ARG, OWN = "a constant", "a caller's argument", "the caller's envelope"
SITES = {
    ("core/lobby/act.c", "(uint16_t)gz_lw_get(env + 4, 2)"): OWN,               # gz_lobby_enc_start's
    ("core/signing/signing.c", "(uint16_t)((uint16_t)bytes[4] << 8 | bytes[5])"): OWN,   # msg_begin's, gz_rmsg_header's
    ("core/node/closeslot.c", "kind"): ARG,                                     # cl_send's
    ("core/node/nodepart.c", "GZ_MSG_KIND_LOBBY_STATUS"): CONST,
    ("core/node/discovery.c", "GZ_MSG_KIND_HELLO"): CONST,
    ("core/node/chanpart.c", "kind_of(m->type, k->role)"): ARG,                 # kind_of's returns
    ("core/node/recslot.c", "(uint16_t)GZ_XF_NOTICE_KIND"): CONST,
    ("core/node/test_engine.c", "GZ_TE_KIND"): CONST,
    ("core/node/test_engine.c", "kind"): "any kind a test asks for (test builds' raw send)",
    ("core/node/test_engine.c", "GZ_SEND_KIND_RESERVED"): "no message",
}
# The calls into the transport below the node: the kind's place among the arguments.
CALLS = {"gzp_net_send": 2, "gz_peers_send": 2, "gzp_net_disc_send": 3}
CALL_SITES = {
    ("program/executor.c", "gzp_net_send", "a->u.send.kind"): "the node's own sends",
    ("program/faults.c", "gzp_net_send", "64"): "a test's replayed round_propose",
    ("program/testping.c", "gzp_net_send", "GZ_TE_KIND"): CONST,
    ("program/net.c", "gz_peers_send", "kind"): "gzp_net_send's and gzp_net_disc_send's",
    ("program/disc.c", "gzp_net_disc_send", "GZ_DISC_KIND_INDEX_REQ"): CONST,
    ("program/disc.c", "gzp_net_disc_send", "GZ_DISC_KIND_LISTING_REQ"): CONST,
    ("program/disc.c", "gzp_net_disc_send", "GZ_DISC_KIND_INDEX"): CONST,
    ("program/disc.c", "gzp_net_disc_send", "GZ_DISC_KIND_LISTING"): CONST,
    ("program/disc.c", "gzp_net_disc_send", "kind"): "the answer engine's (gz_disc_host_next): discovery kinds",
}
# The functions that begin an envelope or sign and send one: the kind's place among the arguments, and the files.
BEGINS = {"gz_lobby_enc_start": (3, "core/lobby"), "msg_begin": (3, "core/signing"), "gz_rmsg_header": (2, "core/signing"),
          "cl_send": (3, "core/node")}
BEGIN_OWN = {("gz_lobby_enc_start", "kind"), ("msg_begin", "kind"), ("gz_rmsg_header", "kind"), ("cl_send", "kind"),
             ("gz_rmsg_header", "ev->u.message.kind")}   # the function's own parameter, and a message received put whole again
# In the spec's list and in no build: nothing may send, route or know one of these.
NOT_BUILT = {36: "join_answer, invitation-only lobbies", 1040: "update_fail_malformed_htlc", 1054: "ext_quote_request (Slice 5)",
             1056: "ext_quote (Slice 5)", 1058: "ext_invoice_request (Slice 5)", 1060: "ext_invoice (Slice 5)",
             1062: "claim_rung_sigs: its records only (core/channel/chan_cover.c)"}
# Known by the transport alone: it puts parts together itself.
TRANSPORT_ONLY = {2: "part"}
# Taken by the node and its transport in a test build only, until the switch that opens them.
TEST_ONLY = {257: "force_notice", 32767: "test"}
DISCOVERY = range(128, 160)   # never in the table: ignored, or handed to discovery by peers.c (messages.md 4.1)


def read(root, path):
    with open(os.path.join(root, path), encoding="utf-8") as f:
        return f.read()


def code(text):
    """C without its comments and strings."""
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', lambda m: '""' if m.group(0)[0] == '"' else " ", text, flags=re.S)


def files(root, *patterns):
    out = []
    for p in patterns:
        out += glob.glob(os.path.join(root, p), recursive=True)
    return sorted(os.path.relpath(f, root).replace(os.sep, "/") for f in set(out) if "/superscalar/" not in f.replace(os.sep, "/"))


def arguments(text, at):
    """The arguments of the call whose opening bracket is at text[at]."""
    depth, out, cur = 0, [], ""
    for ch in text[at:]:
        if ch in "([{":
            depth += 1
            if depth == 1:
                continue
        elif ch in ")]}":
            depth -= 1
            if depth == 0:
                return [" ".join(a.split()) for a in out + [cur]]
        if ch == "," and depth == 1:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    return []


def calls(text, name):
    """Each call of `name`, its definition and its declarations left out (they name a type before each parameter)."""
    for m in re.finditer(r"\b%s\s*\(" % name, text):
        a = arguments(text, m.end() - 1)
        if not any(re.match(r"(const )?(uint16_t|gz\w*_t)\b", x) for x in a):
            yield a


def named(root, bad):
    """{constant: kind} of the headers, and the C files' own."""
    out = {}
    for f in files(root, "core/**/*.h", "core/**/*.c", "ports/net/*.[ch]", "program/*.[ch]"):
        t = code(read(root, f))
        for name, num in re.findall(r"#[ \t]*define[ \t]+(\w*KIND\w*)[ \t]+\(?(0x[0-9a-fA-F]+|[0-9]+)[uUlL]*\b", t) + \
                re.findall(r"\b(\w*KIND\w*)\s*=\s*(0x[0-9a-fA-F]+|[0-9]+)[uUlL]*\b", t):
            if MESSAGE.match(name):
                if out.setdefault(name, int(num, 0)) != int(num, 0):
                    bad.append("%s: %s has two values" % (f, name))
            elif not OTHER.match(name):
                bad.append("%s: %s = %s: a message's kind, or something else? Name it in MESSAGE or in OTHER" % (f, name, num))
    t = code(read(root, "core/signing/include/gazpacho/signing.h"))      # the same kinds by the engine's own names
    for name, kind in re.findall(r"\b(GZ_SIGN_MSG_\w+)\s*=\s*(GZ_KIND_\w+)", t):
        out[name] = out.get(kind, -1)
    return out


def sent(root, names, bad):
    """{kind: (where, direction or None)} of everything handed to the transport."""
    out = {}

    def put(where, kind, way=None):
        out.setdefault(kind, []).append((where, way))

    def constant(where, expr, way=None):
        m = re.match(r"^(?:\(uint16_t\)\s*)?(\w+)$", expr)
        if m and m.group(1) in names:
            put(where, names[m.group(1)], way)
        else:
            bad.append("%s: the kind `%s` is not a constant of a message kind" % (where, expr))

    seen = set()
    for f in files(root, "core/**/*.c", "core/**/*.h"):
        for expr in re.findall(r"\bsend\.kind\s*=(?!=)\s*([^;]+);", code(read(root, f))):
            expr = " ".join(expr.split())
            seen.add((f, expr))
            if (f, expr) not in SITES:
                bad.append("%s: a message is sent with the kind `%s`: say in SITES where its kinds come from" % (f, expr))
            elif SITES[(f, expr)] is CONST:
                constant(f, expr)
    bad += ["%s: nothing is sent with the kind `%s` any more: take it out of SITES" % s for s in sorted(set(SITES) - seen)]
    seen = set()
    for f in files(root, "program/*.[ch]", "ports/net/*.[ch]"):
        t = code(read(root, f))
        for name, at in CALLS.items():
            for a in calls(t, name):
                s = (f, name, a[at] if len(a) > at else "?")
                seen.add(s)
                if s not in CALL_SITES:
                    bad.append("%s: %s is called with the kind `%s`: say in CALL_SITES where it comes from" % s)
                elif CALL_SITES[s] is CONST:
                    constant(f, s[2])
    bad += ["%s: %s is not called with the kind `%s` any more: take it out of CALL_SITES" % s for s in sorted(set(CALL_SITES) - seen)]
    for name, (at, where) in BEGINS.items():
        n = 0
        for f in files(root, where + "/**/*.c"):
            way = {"core/lobby/host.c": H2M, "core/lobby/member.c": M2H}.get(f)
            for a in calls(code(read(root, f)), name):
                if (name, a[at]) in BEGIN_OWN:
                    continue
                n += 1
                constant(f, a[at], way)
        if not n:
            bad.append("%s: no call of %s was found" % (where, name))
    body = re.search(r"static uint16_t kind_of\(.*?\n\}", code(read(root, "core/node/chanpart.c")), re.S)
    rets = re.findall(r"\breturn\s+([^;]+);", body.group(0)) if body else []
    for r in rets:
        m = re.match(r"^(?:role == GZ_CH_SIDE_(HOST|MEMBER) \? )?(\d+)(?: : 0)?$", r)
        if not m:
            bad.append("core/node/chanpart.c: kind_of returns `%s`, which this check cannot read" % r)
        elif int(m.group(2)):
            put("core/node/chanpart.c kind_of", int(m.group(2)), {"HOST": H2M, "MEMBER": M2H}.get(m.group(1)))
    if not rets:
        bad.append("core/node/chanpart.c: kind_of was not found")
    return out


def spec(root, bad):
    """{kind: (name, direction)} of spec/messages.md."""
    out = {}
    text = read(root, "spec/messages.md")

    def put(kind, name, way):
        way = way.strip()
        d = EITHER if way.startswith("either") or ("member → host" in way and "host → member" in way) else \
            H2M if way.startswith("host → member") else M2H if way.startswith("member → host") else None
        if d is None or kind in out:
            bad.append("spec/messages.md: kind %d `%s`: %s" % (kind, name, "listed twice" if d else "no direction"))
        out[kind] = (name, d)

    for block in re.findall(r"^\| Kind \| Name \| From → to \|.*\n\|[-|]+\|\n((?:\|.*\n)+)", text, re.M):
        for k, name, way in re.findall(r"^\| (\d+) \| `(\w+)` \| ([^|]+) \|", block, re.M):
            put(int(k), name, way)
    for name, k, way in re.findall(r"^### [\d.]+ `(\w+)` \((\d+)\), ((?:host|member) → (?:host|member))", text, re.M):
        if int(k) not in out:
            put(int(k), name, way)
        elif out[int(k)][0] != name or not (out[int(k)][1] == EITHER or way.startswith(out[int(k)][1].split()[0])):
            bad.append("spec/messages.md: kind %s is `%s` in its section and `%s` in the list, or goes another way" % (k, name, out[int(k)][0]))
    if out.get(2, ("",))[0] == "part":
        out[2] = ("part", H2M)   # "either", and the host's alone until members send parts (4.1's last column; 5)
    return out


def probe(exe):
    """({kind: direction} of the transport, {kind: family} of the node)."""
    r = subprocess.run([exe], capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        sys.exit("%s failed:\n%s%s" % (exe, r.stdout[-2000:], r.stderr))
    table, node = {}, {}
    for k, h, m, fam in re.findall(r"^kind (\d+) at_host=(-?\d) at_member=(-?\d) node=(\S+)$", r.stdout, re.M):
        k, way = int(k), {("1", "-1"): M2H, ("-1", "1"): H2M, ("1", "1"): EITHER, ("0", "0"): None}.get((h, m), "no way at all")
        if way:
            table[k] = way
        if fam != "none":
            node[k] = fam
    return table, node


def compare(names, sends, specs, builds):
    """What does not agree, as sentences."""
    bad = []
    kinds = {v: n for n, v in sorted(names.items()) if not RANGE_ENDS.search(n)}
    for k, n in sorted(kinds.items()):
        if k not in specs and k not in DISCOVERY:
            bad.append("%d (%s) is a message kind of the code and not in spec/messages.md's list" % (k, n))
    (t_table, t_node), (r_table, r_node) = builds
    for k, sites in sorted(sends.items()):
        for where, way in sites:
            if k in DISCOVERY:
                continue
            if k not in t_table:
                bad.append("%d is sent (%s) and the transport does not know it: it is dropped, or the connection is" % (k, where))
            elif way and t_table[k] not in (way, EITHER):
                bad.append("%d is sent %s (%s) and the transport takes it %s" % (k, way, where, t_table[k]))
    for what, table, node in (("the test build", t_table, t_node), ("the release", r_table, r_node)):
        lacks = {} if what == "the test build" else TEST_ONLY
        for k in sorted(set(table) | set(node) | set(specs) | set(kinds)):
            name = specs.get(k, (kinds.get(k, "?"), None))[0]
            # the lobby's and the round's ranges are routed whole; their engines know the named ones
            routed = k in node and (node[k] not in ("lobby", "round") or k in kinds) and k not in DISCOVERY
            if k in NOT_BUILT:
                if k in table or k in sends or (routed and node[k] not in ("lobby", "round")):
                    bad.append("%d (%s) is built in %s: take it out of NOT_BUILT" % (k, name, what))
                continue
            if k in lacks:
                if k in table or routed:
                    bad.append("%d (%s) is in %s: take it out of TEST_ONLY" % (k, name, what))
                continue
            if routed and k not in table:
                bad.append("%d (%s) is taken by the node of %s and its transport does not know it" % (k, name, what))
            if k in table and not routed and k not in TRANSPORT_ONLY:
                bad.append("%d (%s) is in the transport's table of %s and its node takes no such kind" % (k, name, what))
            if k in table and k not in specs:
                bad.append("%d is in the transport's table of %s and not in spec/messages.md's list" % (k, what))
            if k in specs and k not in DISCOVERY and k not in table:
                bad.append("%d (%s) is in spec/messages.md's list and the transport of %s does not know it" % (k, name, what))
            if k in table and k in specs and table[k] != specs[k][1]:
                bad.append("%d (%s) goes %s in the transport's table of %s and %s in the spec" % (k, name, table[k], what, specs[k][1]))
    return bad


def breaks(names, sends, specs, builds):
    """Each kind of each list taken away, and each direction turned, one at a time: how many, and those not noticed."""
    n, missed = 0, []
    turned = {H2M: M2H, M2H: H2M, EITHER: H2M}

    def said(k, what, *lists):
        nonlocal n
        n += 1
        if not any(re.match(r"%d\b" % k, b) for b in compare(*lists)):
            missed.append("%d, %s: not noticed" % (k, what))

    def without(d, k):
        return {a: b for a, b in d.items() if a != k}

    for i, what in ((0, "the test build"), (1, "the release")):
        table, node = builds[i]
        for k in table:
            for t, how in ((without(table, k), "gone from the table of "), (table | {k: turned[table[k]]}, "turned in the table of ")):
                b = list(builds)
                b[i] = (t, node)
                said(k, how + what, names, sends, specs, b)
            if k in node and node[k] not in ("lobby", "round"):
                b = list(builds)
                b[i] = (table, without(node, k))
                said(k, "not routed by the node of " + what, names, sends, specs, b)
    for k in builds[0][0]:
        said(k, "gone from the spec", names, sends, without(specs, k), builds)
        said(k, "turned in the spec", names, sends, specs | {k: (specs[k][0], turned[specs[k][1]])}, builds)
    said(259, "a new kind sent", names, sends | {259: [("a break", H2M)]}, specs, builds)
    said(259, "a new kind named", names | {"GZ_KIND_NEW": 259}, sends, specs, builds)
    return n, missed


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    root, bad = sys.argv[1], []
    names = named(root, bad)
    sends = sent(root, names, bad)
    specs = spec(root, bad)
    builds = [probe(sys.argv[2]), probe(sys.argv[3])]
    bad += compare(names, sends, specs, builds)
    for b in bad:
        print("FAIL " + b)
    if bad:
        return 1
    n, missed = breaks(names, sends, specs, builds)
    for m in missed:
        print("FAIL a break of the lists: " + m)
    print("net_message_kinds: %d kinds sent, %d in the transport's table (%d in a release), %d in the spec's list; %d breaks, %d not noticed"
          % (len(sends), len(builds[0][0]), len(builds[1][0]), len(specs), n, len(missed)))
    for k, why in sorted(NOT_BUILT.items()):
        print("  in the spec, in no build: %d %s" % (k, why))
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
