#!/usr/bin/env python3
"""The secret registry's completeness check (spec/diagnostics.md 8.3, DG-T2).

    python3 -I tools/check-secret-sources.py [--self-test]

The secret scan can only look for what the program reports. This check makes
sure the report is complete, from the source:

 1. Every call of a primitive that makes secret bytes (randomness, a key
    derivation, an ECDH, a MuSig nonce or partial signature; PRIMITIVES
    below) in the code the program links (program/, ports/, core/, signer/,
    wallet/; not tests) is listed in tools/secret-sources.txt, by file,
    function and primitive, either
      - as reporting: "=> kind[,kind]", and the function reports each of
        those kinds; or
      - as not a secret, or reported elsewhere: "-- reason".
    A new call of a primitive that is not listed fails.
 2. Every listed call still exists (a stale line fails).
 3. Every kind a report names (GZP_SECRET and the per-library hooks) is in
    the registry, tools/secret-kinds.txt. A report of a kind that is not
    there fails: a new secret type needs a registry line.
 4. Every registry kind is reported somewhere, or is "absent": a kind the
    program does not make, with a guard pattern that must not appear in the
    sources outside the upstream SuperScalar library (if it appears, the
    kind is now made and needs reporting).
 5. Every reported kind has a scenario (scan: program_diag_secrets must see
    it; complete: program_diag_complete must see it; pay:
   program_diag_secrets_pay must see it; none: no scan runs the
    code, with the reason).

--self-test runs the checks on made-up sources and requires each failure.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRS = ("program", "ports", "core", "signer", "wallet")
SKIP = re.compile(r"(^|/)(tests?|third_party|fake|fuzz|vectors)(/|$)")

PRIMITIVES = [
    "RAND_bytes", "RAND_priv_bytes", "randombytes_buf", "randombytes_buf_deterministic", "getrandom",
    "getentropy", r"arc4random\w*", "gz_random", "gz_sc_random", "gzp_os_random", r"random\.fill",
    "crypto_pwhash", "crypto_pwhash_str", r"crypto_kdf_\w+", "crypto_scalarmult", "crypto_scalarmult_base",
    r"crypto_box\w*keypair", r"crypto_kx_\w+", r"crypto_sign\w*keypair", "secp256k1_ecdh",
    "secp256k1_musig_nonce_gen", "secp256k1_musig_partial_sign", "secp256k1_keypair_create",
    "secp256k1_ec_seckey_tweak_add", "secp256k1_keypair_xonly_tweak_add", "gzw_bip32_child_priv",
    "gzw_taproot_tweak_seckey", "gzw_bip32_master", "gzw_bip86_tweaked_keypair", "gzw_bip32_derive_priv",
    # Not secret bytes but kept out of every trace all the same (DG-R4; spec 8.3 lists them for the scan):
    "secp256k1_schnorrsig_sign32", "secp256k1_musig_partial_sig_agg", "secp256k1_musig_pubnonce_serialize",
    "gzt_sign_keypath", r"(->|\.)kdf",
]
PRIM_RE = re.compile(r"(?<![\w.>])(" + "|".join(PRIMITIVES) + r")\s*\(")
PRIM_RE_MEMBER = re.compile(r"((?:->|\.)(?:kdf|fill))\s*\(")
REPORT_RE = re.compile(r"\b(GZP_SECRET|GZP_SECRET_STR|GZ_SC_SECRET|GZ_NET_SECRET|GZ_API_SECRET|GZ_SIGN_SECRET|"
                       r"GZ_NODE_SECRET)"
                       r"\s*\(\s*(?:[^,()]+,\s*)?\"([a-z0-9_]+)\"")
FUNC_RE = re.compile(r"^(?!typedef|static\s+const\b|extern\b|return\b|#|\s)[A-Za-z_][\w\s\*]*?\b(\w+)\s*\(")


def strip_comments(text):
    """Comments and string contents other than report kinds blanked, lines kept."""
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def functions(text):
    """[(name, first line, last line)] of the function definitions in a C file."""
    lines = text.split("\n")
    res, cur, start = [], None, 0
    for no, line in enumerate(lines, 1):
        if cur is None:
            m = FUNC_RE.match(line)
            if m and not line.rstrip().endswith(";"):
                # A definition: its body opens before the next ';' at column 0 ends a declaration.
                rest = "\n".join(lines[no - 1:no + 6])
                b, s = rest.find("{"), rest.find(";")
                if b >= 0 and (s < 0 or b < s):
                    cur, start = m.group(1), no
                    if "{" in line and line.rstrip().endswith("}"):
                        res.append((cur, start, no))   # a one-line definition
                        cur = None
                        continue
        if cur is not None and line.startswith("}"):
            res.append((cur, start, no))
            cur = None
    return res


def calls(path, text):
    """[(function, primitive, line)] of the primitive calls in one file."""
    clean = strip_comments(text)
    funcs = functions(clean)
    out = []
    for no, line in enumerate(clean.split("\n"), 1):
        found = [m.group(1) for m in PRIM_RE.finditer(line)]
        found += [m.group(1).lstrip("-.>") for m in PRIM_RE_MEMBER.finditer(line)]
        for prim in found:
            fn = next((f for f, a, b in funcs if a <= no <= b), None)
            if fn is None:
                continue                      # a declaration or a macro, not a call
            if fn == prim.split(".")[-1]:
                continue                      # the definition's own line
            out.append((fn, prim, no))
    return out


def reports(text):
    """{function: set(kinds)} and every reported kind, with its line."""
    clean = strip_comments(text)
    funcs = functions(clean)
    by_fn, all_kinds = {}, []
    for no, line in enumerate(text.split("\n"), 1):
        if clean.split("\n")[no - 1].strip() == "":
            continue
        for m in REPORT_RE.finditer(line):
            fn = next((f for f, a, b in funcs if a <= no <= b), None)
            by_fn.setdefault(fn, set()).add(m.group(2))
            all_kinds.append((m.group(2), no))
    return by_fn, all_kinds


def parse_kinds(text):
    kinds, errs = {}, []
    for no, line in enumerate(text.split("\n"), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(None, 2)
        if len(parts) < 3 or parts[1] not in ("scan", "complete", "pay", "none", "absent"):
            errs.append("secret-kinds.txt:%d: want 'kind scan|complete|pay|none|absent text'" % no)
            continue
        kind, scen, rest = parts
        guard = None
        if scen == "absent":
            m = re.match(r"guard=(\S+)\s+(.*)", rest)
            if not m:
                errs.append("secret-kinds.txt:%d: an absent kind needs guard=REGEX" % no)
                continue
            guard = re.compile(m.group(1))
        if kind in kinds:
            errs.append("secret-kinds.txt:%d: %s twice" % (no, kind))
        kinds[kind] = (scen, guard)
    return kinds, errs


def parse_sources(text):
    entries, errs = [], []
    for no, line in enumerate(text.split("\n"), 1):
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        m = re.match(r"(\S+)\s+(\S+)\s+(\S+)\s+(=>|--)\s+(.+)$", s)
        if not m:
            errs.append("secret-sources.txt:%d: want 'path function primitive => kinds' or '-- reason'" % no)
            continue
        path, fn, prim, op, rest = m.groups()
        entries.append({"no": no, "path": path, "fn": fn, "prim": prim, "op": op,
                        "kinds": [k for k in rest.split(",")] if op == "=>" else [], "used": False})
    return entries, errs


def check(files, kinds_text, sources_text):
    """files: {relative path: text}. Returns the list of failures."""
    kinds, errs = parse_kinds(kinds_text)
    entries, e2 = parse_sources(sources_text)
    errs += e2
    reported = {}
    for path, text in sorted(files.items()):
        by_fn, all_kinds = reports(text)
        for kind, no in all_kinds:
            reported.setdefault(kind, []).append("%s:%d" % (path, no))
            if kind not in kinds:
                errs.append("%s:%d: reports kind '%s', which is not in tools/secret-kinds.txt" % (path, no, kind))
            elif kinds[kind][0] == "absent":
                errs.append("%s:%d: reports kind '%s', which the registry says is absent" % (path, no, kind))
        for fn, prim, no in calls(path, text):
            match = [e for e in entries if e["path"] == path and e["fn"] == fn and e["prim"] == prim]
            if not match:
                errs.append("%s:%d: %s() calls %s, which makes secret bytes (or a value no trace may "
                            "hold), and secret-sources.txt does not list it (report it with a registered kind, or give the reason it is not a secret)"
                            % (path, no, fn, prim))
                continue
            for e in match:
                e["used"] = True
                for k in e["kinds"]:
                    if k not in by_fn.get(fn, set()):
                        errs.append("%s:%d: %s() is listed as reporting '%s' (secret-sources.txt:%d) and does not"
                                    % (path, no, fn, k, e["no"]))
    for e in entries:
        if not e["used"]:
            errs.append("secret-sources.txt:%d: %s %s %s matches no call (stale)" % (e["no"], e["path"], e["fn"],
                                                                                     e["prim"]))
        for k in e["kinds"]:
            if k not in kinds:
                errs.append("secret-sources.txt:%d: kind '%s' is not in the registry" % (e["no"], k))
    for kind, (scen, guard) in sorted(kinds.items()):
        if scen == "absent":
            for path, text in sorted(files.items()):
                if path.startswith("core/superscalar/"):
                    continue                  # upstream, with the defaults the program overrides
                m = guard.search(strip_comments(text))
                if m:
                    errs.append("%s: '%s' found: the program now makes %s, which the registry says is absent; "
                                "report it and give it a scenario" % (path, m.group(0), kind))
        elif kind not in reported:
            errs.append("secret-kinds.txt: kind '%s' is never reported" % kind)
    return errs


def load():
    files = {}
    for d in DIRS:
        for base, _, names in os.walk(os.path.join(ROOT, d)):
            rel = os.path.relpath(base, ROOT)
            if SKIP.search(rel):
                continue
            for n in names:
                if n.endswith(".c") or n.endswith(".h"):
                    p = os.path.join(base, n)
                    with open(p, encoding="utf-8", errors="replace") as f:
                        files[os.path.relpath(p, ROOT)] = f.read()
    with open(os.path.join(ROOT, "tools", "secret-kinds.txt")) as f:
        kt = f.read()
    with open(os.path.join(ROOT, "tools", "secret-sources.txt")) as f:
        st = f.read()
    return files, kt, st


def self_test():
    kinds = "a_key scan the test's key\nb_key none not run\nonion absent guard=sphinx_\\w+ none\n"
    good = {"x.c": "int f(void)\n{\n    RAND_bytes(k, 32);\n    GZP_SECRET(\"a_key\", k, 32);\n}\n"
                   "void g(void)\n{\n    GZ_SC_SECRET(\"b_key\", k, 32);\n}\n"}
    src = "x.c f RAND_bytes => a_key\n"
    cases = [
        ("the good tree passes", good, src, 0),
        ("an unlisted call of a primitive fails",
         {"x.c": good["x.c"] + "void h(void)\n{\n    randombytes_buf(z, 8);\n}\n"}, src, 1),
        ("a listed reporter that does not report fails",
         {"x.c": good["x.c"].replace("GZP_SECRET(\"a_key\", k, 32);", "")}, src, 1),
        ("a report of an unregistered kind fails",
         {"x.c": good["x.c"].replace("\"b_key\"", "\"c_key\"")}, src, 1),
        ("a stale list line fails", good, src + "x.c gone RAND_bytes -- old\n", 1),
        ("an absent kind's guard fails when the code appears",
         {"x.c": good["x.c"] + "void s(void)\n{\n    sphinx_build(p);\n}\n"}, src, 1),
        ("a registered kind never reported fails", good, src, None),
        ("a commented-out report does not count",
         {"x.c": good["x.c"].replace("GZP_SECRET(\"a_key\", k, 32);", "/* GZP_SECRET(\"a_key\", k, 32); */")},
         src, 1),
    ]
    bad = 0
    for name, files, s, want in cases:
        if want is None:
            errs = check(files, kinds + "d_key scan never\n", s)
            ok = any("'d_key' is never reported" in e for e in errs)
        else:
            errs = check(files, kinds, s)
            ok = (len(errs) == 0) == (want == 0)
        print("%s: %s%s" % ("ok" if ok else "FAIL", name, "" if ok else " (%s)" % errs))
        bad += not ok
    return bad


def main():
    if "--self-test" in sys.argv:
        bad = self_test()
        print("RESULT: %s" % ("PASS" if not bad else "FAIL"))
        return 1 if bad else 0
    files, kt, st = load()
    errs = check(files, kt, st)
    for e in errs:
        print("FAIL: " + e)
    n = sum(len(calls(p, t)) for p, t in files.items())
    print("RESULT: %s (%d files, %d calls of secret primitives)" % ("FAIL" if errs else "PASS", len(files), n))
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
