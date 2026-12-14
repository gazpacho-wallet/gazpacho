#!/usr/bin/env python3
"""electrs_format (tools/electrs_format.py): the regtest look-alike writes a
package answer exactly as the real servers do (D-signetrun-14, D-pkgfix-1,
revpkga L1). Each of Core's submitpackage results for signet run 2's F3 pair,
as Core writes it (fields left out, amounts with eight decimals), must come
out byte for byte as the fixture the chain port's unit test reads
(ports/chain/tests/data/package_*_electrs.json); and amounts must be laid out
as serde_json (ryu) lays out an f64, not as Python's repr.

    python3 -I test_electrs_format.py
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from electrs_format import electrs_package_answer, js_number, mempool_v1_package_answer, serde_f64  # noqa: E402

DATA = os.path.join(ROOT, "ports", "chain", "tests", "data")
P = "007eb1735bda195614e251db66d7cfc1f9ad8a169f3fdfd1841053de2ff00ab6"
PW = "c47686307c3a330cef3a2066de6aef3357e0d186263c0ea34f7479b42d3f2fcd"
C = "eaacd193074f7dc9b474dbac131fa0f7111bdcd89bee4c8a0d81f4d0fbe472bb"
FAILS = []


def check(ok, what):
    print("%s %s" % ("ok  " if ok else "FAIL", what))
    if not ok:
        FAILS.append(what)


def core(text):
    """Core's own JSON text, read as the look-alike reads its RPC reply."""
    return json.loads(text)


def fixture(name):
    with open(os.path.join(DATA, name)) as f:
        return f.read()


def main():
    # ryu's layout (serde_json's f64): decimals for -5 < kk <= 16, else an
    # exponent with no "+" and no leading zero; Python's repr differs at
    # 1e-5..1e-4 and in every exponent
    for v, want in ((0.0, "0.0"), (1e-5, "0.00001"), (1.03e-5, "0.0000103"), (9.99e-5, "0.0000999"),
                    (1e-4, "0.0001"), (2.4e-6, "2.4e-6"), (1e-6, "1e-6"), (1.5e-7, "1.5e-7"),
                    (0.5, "0.5"), (12.34, "12.34"), (100.0, "100.0"), (1e15, "1000000000000000.0"),
                    (1e16, "1e16"), (1.25e17, "1.25e17"), (-2.5, "-2.5"), (-0.0, "-0.0")):
        got = serde_f64(v)
        check(got == want, "serde_f64(%r) is %s (got %s)" % (v, want, got))
        check(float(got) == v, "serde_f64(%r) reads back as the same float" % v)

    # JavaScript's layout (mempool.space's /api/v1, JSON.stringify): no ".0",
    # decimals while 1e-7 <= x < 1e21, else an exponent with its sign
    for v, want in ((0.0, "0"), (167, "167"), (2.4e-6, "0.0000024"), (1e-6, "0.000001"), (1.03e-5, "0.0000103"),
                    (1e-7, "1e-7"), (1.5e-7, "1.5e-7"), (0.5, "0.5"), (123.0, "123"), (1e20, "100000000000000000000"),
                    (1e21, "1e+21"), (-2.5, "-2.5")):
        got = js_number(v)
        check(got == want, "js_number(%r) is %s (got %s)" % (v, want, got))
        check(float(got) == v, "js_number(%r) reads back as the same number" % v)

    inc = '["%s","%s"]' % (PW, C)
    # VALID, both: what both servers answered on 2026-12-11 16:05 UTC
    accepted = core('{"package_msg":"success","tx-results":{'
                    '"%s":{"txid":"%s","vsize":167,"fees":{"base":0.00000000,"effective-feerate":0.00001030,'
                    '"effective-includes":%s}},'
                    '"%s":{"txid":"%s","vsize":66,"fees":{"base":0.00000240,"effective-feerate":0.00001030,'
                    '"effective-includes":%s}}},"replaced-transactions":[]}' % (PW, P, inc, C, C, inc))
    # MEMPOOL_ENTRY, both: sent again while in the mempool
    in_mempool = core('{"package_msg":"success","tx-results":{'
                      '"%s":{"txid":"%s","vsize":66,"fees":{"base":0.00000240}},'
                      '"%s":{"txid":"%s","vsize":167,"fees":{"base":0.00000000}}},'
                      '"replaced-transactions":[]}' % (C, C, PW, P))
    # DIFFERENT_WITNESS parent, VALID child
    other = core('{"package_msg":"success","tx-results":{'
                 '"%s":{"txid":"%s","other-wtxid":"%s"},'
                 '"%s":{"txid":"%s","vsize":66,"fees":{"base":0.00000240,"effective-feerate":0.00003636,'
                 '"effective-includes":["%s"]}}},"replaced-transactions":[]}' % (PW, P, "1" * 64, C, C, C))
    # Core 28-30: the unevaluated child is left out
    refused = core('{"package_msg":"transaction failed","tx-results":{'
                   '"%s":{"txid":"%s","error":"min relay fee not met, 0 < 167"}},'
                   '"replaced-transactions":[]}' % (PW, P))
    # Core master: the unevaluated child as package-not-validated
    not_validated = core('{"package_msg":"transaction failed","tx-results":{'
                         '"%s":{"txid":"%s","error":"package-not-validated"},'
                         '"%s":{"txid":"%s","error":"min relay fee not met, 0 < 167"}},'
                         '"replaced-transactions":[]}' % (C, C, PW, P))
    policy = core('{"package_msg":"package-mempool-limits","tx-results":{},"replaced-transactions":[]}')
    mixed = core('{"package_msg":"transaction failed","tx-results":{'
                 '"%s":{"txid":"%s","vsize":167,"fees":{"base":0.00000000}},'
                 '"%s":{"txid":"%s","error":"bad-txns-inputs-missingorspent"}},'
                 '"replaced-transactions":[]}' % (PW, P, C, C))
    for result, name in ((accepted, "package_accepted_electrs.json"),
                         (in_mempool, "package_in_mempool_electrs.json"),
                         (other, "package_other_witness_electrs.json"),
                         (refused, "package_refused_electrs.json"),
                         (not_validated, "package_not_validated_electrs.json"),
                         (policy, "package_policy_electrs.json"),
                         (mixed, "package_mixed_electrs.json")):
        got = electrs_package_answer(result)
        check(got == fixture(name), "Core's result comes out byte for byte as %s" % name)

    # mempool.space's /api/v1/txs/package: Core's keys, no nulls, JS numbers
    check(mempool_v1_package_answer(accepted) == fixture("package_accepted_mempool_v1.json"),
          "Core's result comes out byte for byte as package_accepted_mempool_v1.json")
    check("null" not in fixture("package_accepted_mempool_v1.json"), "the /v1 answer adds no null")

    # the shape of the one real answer recorded (blockstream.info): keys in
    # electrs' order, every one present
    real = fixture("package_confirmed_blockstream.json")
    j = json.loads(real)
    check(list(j) == ["package_msg", "tx-results", "replaced-transactions"], "the recorded answer's keys, in order")
    check(all(list(e) == ["txid", "other-wtxid", "vsize", "fees", "error"] for e in j["tx-results"].values()),
          "each recorded entry has every TxResult key, in order")
    check(electrs_package_answer(j) == real, "the recorded answer, read and written again, is unchanged")
    # a field Core may add later is dropped, as electrs' record drops it
    extra = dict(accepted)
    extra["tx-results"] = {w: dict(e, **{"vsize_bip141": 1}) for w, e in accepted["tx-results"].items()}
    check(electrs_package_answer(extra) == fixture("package_accepted_electrs.json"),
          "fields outside electrs' record are dropped")
    # no replaced-transactions from Core: null, as Option<Vec> is written
    bare = {"package_msg": "package-mempool-limits", "tx-results": {}}
    check(electrs_package_answer(bare).endswith('"replaced-transactions":null}'),
          "an absent replaced-transactions is null")

    print("%d failure(s)" % len(FAILS))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
