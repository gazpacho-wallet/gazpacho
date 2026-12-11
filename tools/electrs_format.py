"""How Esplora's electrs writes Bitcoin Core's submitpackage result, for the
regtest look-alike (tools/esplora-regtest.py) and its unit test
(tests/tools/test_electrs_format.py). Pure functions, no I/O.

Both public servers (Blockstream's electrs and mempool.space's fork) read
Core's result into their own record (SubmitPackageResult, TxResult,
MempoolFeesSubmitPackage in src/daemon.rs) and write it out with
serde_json: exactly these keys, in this order, every absent optional field
null, amounts as f64 (D-signetrun-14, D-pkgfix-1).
"""
import decimal
import json


def serde_f64(x):
    """A float exactly as Rust's serde_json writes an f64: ryu's shortest
    round-trip digits (the same digits as Python's repr), laid out by ryu's
    format64. With the digits d1..dn and the decimal point after kk of them:
    0 <= exponent and kk <= 16: digits, zeros, ".0" (100.0, 1e15 -> 1000000000000000.0);
    0 < kk <= 16: a decimal (12.34, 0.5 is kk 0, below);
    -5 < kk <= 0: "0." and -kk zeros first (0.0001, 0.00001, 0.0000103);
    otherwise an exponent, no "+" and no leading zeros (2.4e-6, 1.5e-7, 1e16).
    Python's repr turns to an exponent one decade sooner (1e-05) and writes
    "e-06" and "e+16", so it is not used as is (revpkga L1)."""
    x = float(x)
    if x == 0.0:
        return "-0.0" if repr(x).startswith("-") else "0.0"
    sign = "-" if x < 0 else ""
    _s, digits, exp = decimal.Decimal(repr(abs(x))).normalize().as_tuple()
    ds = "".join(str(d) for d in digits)
    kk = len(ds) + exp
    if exp >= 0 and kk <= 16:
        t = ds + "0" * exp + ".0"
    elif 0 < kk <= 16:
        t = ds[:kk] + "." + ds[kk:]
    elif -5 < kk <= 0:
        t = "0." + "0" * (-kk) + ds
    elif len(ds) == 1:
        t = "%se%d" % (ds, kk - 1)
    else:
        t = "%s.%se%d" % (ds[0], ds[1:], kk - 1)
    return sign + t


def electrs_package_answer(result):
    """Core's submitpackage result as the real servers send it on (D-signetrun-14,
    D-pkgfix-1): Esplora's electrs, Blockstream's and
    mempool.space's forks alike, reads it into its own record
    (SubmitPackageResult / TxResult / MempoolFeesSubmitPackage in src/daemon.rs)
    and writes that out with serde_json: exactly these keys, in this order,
    every absent optional field null, amounts as floats in shortest form. Core's
    own text (fields left out, 0.00000240) is never what a client sees."""
    def fees(f):
        if f is None:
            return "null"
        inc = f.get("effective-includes")
        return '{"base":%s,"effective-feerate":%s,"effective-includes":%s}' % (
            serde_f64(f["base"]),
            "null" if f.get("effective-feerate") is None else serde_f64(f["effective-feerate"]),
            "null" if inc is None else json.dumps(inc, separators=(",", ":")))

    def entry(e):
        return '{"txid":%s,"other-wtxid":%s,"vsize":%s,"fees":%s,"error":%s}' % (
            json.dumps(e["txid"]), json.dumps(e.get("other-wtxid")), json.dumps(e.get("vsize")),
            fees(e.get("fees")), json.dumps(e.get("error")))

    rep = result.get("replaced-transactions")
    return '{"package_msg":%s,"tx-results":{%s},"replaced-transactions":%s}' % (
        json.dumps(result["package_msg"]),
        ",".join("%s:%s" % (json.dumps(w), entry(e)) for w, e in result.get("tx-results", {}).items()),
        "null" if rep is None else json.dumps(rep, separators=(",", ":")))


def js_number(x):
    """A number as JavaScript's JSON.stringify writes it (Number::toString):
    the same shortest digits; an integer value has no ".0" (0, 167); decimals
    while 1e-7 <= |x| < 1e21 (0.0000024, 0.000001); otherwise an exponent with
    its sign (1e-7, 1e+21)."""
    if isinstance(x, bool):
        raise TypeError("not a number")
    if isinstance(x, int):
        return str(x)
    x = float(x)
    if x == 0.0:
        return "0"   # JSON.stringify(-0) is "0" as well
    sign = "-" if x < 0 else ""
    _s, digits, exp = decimal.Decimal(repr(abs(x))).normalize().as_tuple()
    ds = "".join(str(d) for d in digits)
    k, n = len(ds), len(ds) + exp
    if k <= n <= 21:
        t = ds + "0" * (n - k)
    elif 0 < n <= 21:
        t = ds[:n] + "." + ds[n:]
    elif -6 < n <= 0:
        t = "0." + "0" * (-n) + ds
    else:
        e = "%+d" % (n - 1)
        t = (ds if k == 1 else ds[0] + "." + ds[1:]) + "e" + e
    return sign + t


def _js(v):
    if v is None:
        return "null"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, (int, float)):
        return js_number(v)
    if isinstance(v, str):
        return json.dumps(v)
    if isinstance(v, list):
        return "[" + ",".join(_js(i) for i in v) + "]"
    return "{" + ",".join("%s:%s" % (json.dumps(k), _js(i)) for k, i in v.items()) + "}"


def mempool_v1_package_answer(result):
    """Core's submitpackage result as mempool.space's own backend sends it at
    /api/v1/txs/package (backend/src/api/bitcoin/bitcoin.routes.ts,
    $submitPackage: res.send(result) of the RPC client's parsed answer):
    Core's keys in Core's order, absent fields left out, no nulls added, every
    number re-written by JSON.stringify (revpkgb L3)."""
    return _js(result)
