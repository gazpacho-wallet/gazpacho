#!/usr/bin/env python3
"""chain_tool_sources (D-chainwire-5, -7): gz-chain --node and --electrum against the in-tree fakes.

The made-up regtest chain of fake_chain.py, served by a fake Bitcoin Core node (cookie authentication) and by the
in-tree Electrum server (plain TCP on this machine):

  1. `tip` through both: the two sources compared, verdict ok, the tip height and each source named by its
     address, never by its cookie;
  2. `tx` of a confirmed transaction through both: verdict ok;
  3. a password on the command line is refused before anything is opened, and the text is not echoed;
  4. Electrum and own-node sources are refused on mainnet, whatever the command;
  5. an Electrum server over TLS (a certificate of its own) without pin= is refused with the key it showed, and
     nothing is asked of it; with that key as pin= it answers; with another key as pin= it is refused, naming
     the key it showed instead;
  6. the cookie's contents appear in no output.

usage: chain_tool_sources.py GZ_CHAIN_TEST WORKDIR

Exit 77 (skipped) without the openssl command (the certificates).
"""
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_chain as fc  # noqa: E402
import electrum_regtest as er  # noqa: E402

EXE, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
FAILS = []
LAST = [""]


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        FAILS.append(what)
        print("     the tool said: " + LAST[0].replace("\n", "\n     "))


def tool(*args):
    r = subprocess.run([EXE, *args], capture_output=True, text=True, timeout=60)
    LAST[0] = r.stdout + r.stderr
    return r.returncode, r.stdout + r.stderr


def main():
    if shutil.which("openssl") is None:
        print("SKIP: no openssl command")
        return 77
    chain = fc.Chain()
    for _ in range(110):
        chain.mine()
    cb = chain.blocks[1].txs[0]
    old = fc.Tx([(cb.txid, 0)], [(49 * 100_000_000, b"\x00\x20" + fc.hashlib.sha256(b"tool").digest())])
    chain.mine([old])  # 111
    for _ in range(4):
        chain.mine()   # tip 115
    node = fc.FakeNode(chain)
    ns = fc.NodeServer(node, WORK)
    el = fc.ElectrumServer(fc.FakeNode(chain))
    cookie = open(ns.cookie).read().strip()
    secret = cookie.split(":", 1)[1]
    NODE = ["--node", "localhost:%d,cookie=%s,operator=me" % (ns.port, ns.cookie)]
    ELEC = ["--electrum", "127.0.0.1:%d,tls=off,operator=elx" % el.port]
    outs = []
    try:
        rc, out = tool("--test-regtest", *NODE, *ELEC, "tip")
        outs.append(out)
        check(rc == 0 and "2 server(s) of 2 operator(s)" in out and "verdict: ok" in out and "115" in out,
              "1: tip through the node and the Electrum server, compared (rc %d)" % rc)
        check("localhost:%d" % ns.port in out and "127.0.0.1:%d" % el.port in out,
              "1: each source named by its address")
        check(node.calls and any(m.startswith("blockchain.") for m in el.log), "1: both were asked")

        rc, out = tool("--test-regtest", *NODE, *ELEC, "tx", old.txid)
        outs.append(out)
        check(rc == 0 and "verdict: ok" in out, "2: a confirmed transaction through both (rc %d)" % rc)

        rc, out = tool("--test-regtest", "--node", "localhost:%d,user=gz,password=hunter2" % ns.port, "tip")
        outs.append(out)
        check(rc == 2 and "hunter2" not in out and "password" in out,
              "3: a password on the command line refused, not echoed (rc %d)" % rc)

        for args in (["--network", "mainnet", "--electrum", "electrum.example:50002", "tip"],
                     ["--network", "mainnet", "--node", "localhost:8332,cookie=/n/.cookie", "tip"]):
            rc, out = tool(*args)
            outs.append(out)
            check(rc == 2 and "mainnet" in out, "4: refused on mainnet: %s (rc %d)" % (args[2], rc))

        cert, key = er.make_cert(WORK, "own")
        other, _ = er.make_cert(WORK, "other")
        good, bad = er.spki_hash(cert), er.spki_hash(other)
        tls = fc.ElectrumServer(fc.FakeNode(chain), cert, key)
        try:
            node_too = ["--node", "localhost:%d,cookie=%s" % (ns.port, ns.cookie)]
            rc, out = tool("--test-regtest", "--electrum", "127.0.0.1:%d" % tls.port, *node_too, "tip")
            outs.append(out)
            check(rc == 2 and "showed the key " + good in out and "pin=" + good in out and "verdict" not in out
                  and not tls.log, "5: TLS without pin=: refused with the key it showed, nothing asked (rc %d)" % rc)
            rc, out = tool("--test-regtest", "--electrum", "127.0.0.1:%d,pin=%s,operator=elx" % (tls.port, good),
                           *node_too, "tip")
            outs.append(out)
            check(rc == 0 and "verdict: ok" in out and any(m.startswith("blockchain.") for m in tls.log),
                  "5: with that key as pin=: it answers (rc %d)" % rc)
            n = len(tls.log)
            rc, out = tool("--test-regtest", "--electrum", "127.0.0.1:%d,pin=%s" % (tls.port, bad), *node_too, "tip")
            outs.append(out)
            check(rc == 2 and "showed another key, " + good in out and "verdict" not in out and len(tls.log) == n,
                  "5: another key as pin=: refused, the key it showed named (rc %d)" % rc)
        finally:
            tls.go_away()

        check(all(secret not in o for o in outs), "6: the cookie's contents appear in no output")
    finally:
        ns.stop()
        el.go_away()
    if FAILS:
        print("RESULT: FAIL (%d)" % len(FAILS))
        return 1
    print("RESULT: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
