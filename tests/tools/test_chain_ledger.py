#!/usr/bin/env python3
"""Test for tools/chain-ledger.py, on recorded answers only (no network).

    python3 -I tests/tools/test_chain_ledger.py

The fixture is signet run 1 of the Slice 1 integration (docs/notes/integration.md
section 8 on integration-slice1) and its planned recovery:

  - the host's coin ceab0e5a...:0, 100,000 sat, and the funding 26a86fc0...,
    both real signet transactions, recorded byte for byte from two operators'
    Esplora servers (mempool.space and blockstream.info answered the same);
  - the root kickoff and the host's timeout sweep, built here with the
    recovery's amounts (root fee 17, a 240-sat anchor, sweep fee 26), since
    the real ones are broadcast later. The tool is checked live on those.

    100,000 = 16 + 17,173 + 17 + 240 + 26 + 82,528

The transactions built here are serialised by this file's own code, not the
tool's parser. Every case writes two fixture files, one per "server", and
mutates one or both of them. The outspend answers are built here too.

Every imbalance case of section 8 gives no --expect: the tool must refuse it
by itself (an unknown spend, a satoshi moved, a tree transaction outside the
host's set, an output left to a script nobody named).

The plan's P1 also names the recorded answers of program_sweep's regtest
factory. That run lives on integration-slice1 and has no recording yet; it
is added when its harness can write one. Standard library only.
"""
import hashlib
import http.server
import json
import os
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools", "chain-ledger.py")
failures = []

# ---- recorded signet answers (2026-11-25; identical on both operators) ----

COIN_TXID = "ceab0e5acfefe9665d4ecdcbc9a8794d1ea17b9032cf8277b5e828248a90791c"
COIN_HEX = ("02000000000101a12e094850b99a74acd9c2066a737ccd53dd0259b68573d48ba960ee5c99e6f10100000000feffffff02a086"
            "010000000000225120e1d2e50fce58f3452ecd831682c789bc0b2c4de043b409811ba0ee2a10074cdfc5c39900000000002251"
            "2084e7a5be08fa8f18c5f9214130c9cf314004769b2b8114a3663b1eb312bd1e3601406606dc3b17ea68f16cee5fb0b62bb1f8"
            "1a5b292e0512efec2d7a3e7c382ab13b7d63e0cce3154e067137196fc6e3d164fa062fe8c24701469f29ee6560703a0900000000")
FUND_TXID = "26a86fc0f31110d9fe3a36418c8e699bae3b7c25c8862c68b7e76c31ad9d29ec"
FUND_HEX = ("020000000001011c79908a2428e8b57782cf32907ba11e4d79a8c9cbcd4e5d66e9efcf5a0eabce0000000000feffffff027b43"
            "010000000000225120f8c691f7aaec03196e44efff26c81de5dbace05de1dd2779d726a6d6e4a057cc15430000000000002251"
            "20052ed6c8478a601ac496875ff7c7f0bdf65e6c4da9514cb23d154535a18851d901404872914da7a51475ff6506451b34639b"
            "bb1ffae36d3c9181670a04156e4aa959b8ebb655356f7796f528f4ef990af7f8e1a1a324fa520180b01838a5aee2951b00000000")
FUND_STATUS = ('{"confirmed":true,"block_height":332374,"block_hash":'
               '"00000008ed20cf94802de0e4bc1e8bbff8d2d8278bf6a8d94a111b8f9ddddf53","block_time":1795568006}')
FACTORY_SPK = "5120f8c691f7aaec03196e44efff26c81de5dbace05de1dd2779d726a6d6e4a057cc"
CHANGE_SPK = "5120052ed6c8478a601ac496875ff7c7f0bdf65e6c4da9514cb23d154535a18851d9"

# ---- this file's own serialiser -----------------------------------------


def varint(n):
    if n < 0xfd:
        return bytes([n])
    if n <= 0xffff:
        return b"\xfd" + n.to_bytes(2, "little")
    return b"\xfe" + n.to_bytes(4, "little")


def serialise(version, ins, outs, locktime, witnesses=None):
    """ins: (txid_hex, vout, sequence); outs: (value, script_hex); witnesses: one list of items per input."""
    body = varint(len(ins))
    for txid, vout, seq in ins:
        body += bytes.fromhex(txid)[::-1] + vout.to_bytes(4, "little") + b"\x00" + seq.to_bytes(4, "little")
    body += varint(len(outs))
    for value, spk in outs:
        s = bytes.fromhex(spk)
        body += value.to_bytes(8, "little") + varint(len(s)) + s
    v = version.to_bytes(4, "little")
    lt = locktime.to_bytes(4, "little")
    stripped = v + body + lt
    txid = hashlib.sha256(hashlib.sha256(stripped).digest()).digest()[::-1].hex()
    if not witnesses:
        return txid, stripped.hex()
    wit = b""
    for items in witnesses:
        wit += varint(len(items)) + b"".join(varint(len(x)) + x for x in items)
    return txid, (v + b"\x00\x01" + body + wit + lt).hex()


P2A = "51024e73"
BRANCH_A = "5120" + "a1" * 32
BRANCH_B = "5120" + "b2" * 32
HOST_FIRST = "5120" + "c3" * 32          # the host's first receive address (built)

ROOT_TXID, ROOT_HEX = serialise(3, [(FUND_TXID, 0, 0xfffffffd)],
                                [(41277, BRANCH_A), (41277, BRANCH_B), (240, P2A)], 0, [[b"\x11" * 64]])
SWEEP_TXID, SWEEP_HEX = serialise(2, [(ROOT_TXID, 0, 0xfffffffe), (ROOT_TXID, 1, 0xfffffffe)],
                                  [(82528, HOST_FIRST)], 332548,
                                  [[b"\x22" * 64, b"\x33" * 40, b"\xc0" + b"\x44" * 32],
                                   [b"\x55" * 64, b"\x33" * 40, b"\xc0" + b"\x66" * 32]])


def status(height, tag):
    return json.dumps({"confirmed": True, "block_height": height, "block_hash": tag * 32, "block_time": 1795600000})


def spent(txid, vin, height, tag):
    return json.dumps({"spent": True, "txid": txid, "vin": vin,
                       "status": {"confirmed": True, "block_height": height, "block_hash": tag * 32}})


UNSPENT = json.dumps({"spent": False})


def base_paths():
    p = {
        "/blocks/tip/height": "332560",
        "/tx/%s/hex" % COIN_TXID: COIN_HEX,
        "/tx/%s/hex" % FUND_TXID: FUND_HEX,
        "/tx/%s/hex" % ROOT_TXID: ROOT_HEX,
        "/tx/%s/hex" % SWEEP_TXID: SWEEP_HEX,
        "/tx/%s/status" % FUND_TXID: FUND_STATUS,
        "/tx/%s/status" % ROOT_TXID: status(332400, "0a"),
        "/tx/%s/status" % SWEEP_TXID: status(332549, "0b"),
        "/tx/%s/outspend/0" % FUND_TXID: spent(ROOT_TXID, 0, 332400, "0a"),
        "/tx/%s/outspend/1" % FUND_TXID: UNSPENT,
        "/tx/%s/outspend/0" % ROOT_TXID: spent(SWEEP_TXID, 0, 332549, "0b"),
        "/tx/%s/outspend/1" % ROOT_TXID: spent(SWEEP_TXID, 1, 332549, "0b"),
        "/tx/%s/outspend/2" % ROOT_TXID: UNSPENT,
        "/tx/%s/outspend/0" % SWEEP_TXID: UNSPENT,
    }
    return {k: {"status": 200, "body": v} for k, v in p.items()}


HOST_GROUPS = ["--group", "host=" + CHANGE_SPK, "--group", "host=" + HOST_FIRST]
GROUPS = HOST_GROUPS + ["--expect", "host=99701"]     # every named group has its expected total
EXPECT = ["--expect", "in=100000", "--expect", "fees=59", "--expect", "host=99701", "--expect", "anchor=240",
          "--expect-fee", "%s=16" % FUND_TXID, "--expect-fee", "%s=17" % ROOT_TXID,
          "--expect-fee", "%s=26" % SWEEP_TXID]
FOLLOW = ["--follow", FUND_TXID + ":0", "--funding", "100000", "--tree", ROOT_TXID] + GROUPS
LIST = [FUND_TXID, ROOT_TXID, SWEEP_TXID]
LISTED = LIST + ["--funding", "100000", "--tree", ROOT_TXID] + GROUPS
STRANGER = "5120" + "ee" * 32           # a script nobody named


def with_txs(p, *txs):
    """Adds (txid, hex, height, tag) transactions to a path table."""
    for txid, hx, height, tag in txs:
        p["/tx/%s/hex" % txid] = {"status": 200, "body": hx}
        p["/tx/%s/status" % txid] = {"status": 200, "body": status(height, tag)}
    return p


def setp(p, path, body):
    p[path] = {"status": 200, "body": body}
    return p


def run(work, name, a_paths, b_paths, args):
    fa = os.path.join(work, name + "-a.json")
    fb = os.path.join(work, name + "-b.json")
    for f, p in ((fa, a_paths), (fb, b_paths)):
        with open(f, "w", encoding="utf-8") as h:
            json.dump({"paths": p}, h)
    r = subprocess.run([sys.executable, "-I", TOOL, "--server", "fixture:" + fa, "--server", "fixture:" + fb] + args,
                       capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout, r.stderr


def check(cond, what, detail=""):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)
        if detail:
            print("     " + detail.strip().replace("\n", "\n     "))


def expect_code(work, name, b_paths, args, code, words):
    c, out, err = run(work, name, base_paths(), b_paths, args)
    check(c == code and all(w in err for w in words), "%s: exit %d with %s" % (name, code, words),
          "exit %d\nstdout %s\nstderr %s" % (c, out[-400:], err[-400:]))


def mutate(**changes):
    p = base_paths()
    for k, v in changes.items():
        path = {"fund_hex": "/tx/%s/hex" % FUND_TXID, "sweep_hex": "/tx/%s/hex" % SWEEP_TXID,
                "coin_hex": "/tx/%s/hex" % COIN_TXID, "sweep_status": "/tx/%s/status" % SWEEP_TXID,
                "root_status": "/tx/%s/status" % ROOT_TXID, "root_out1": "/tx/%s/outspend/1" % ROOT_TXID,
                "tip": "/blocks/tip/height"}[k]
        if v is None:
            del p[path]
        elif isinstance(v, tuple):
            p[path] = {"status": v[0], "body": v[1]}
        else:
            p[path] = {"status": 200, "body": v}
    return p


def main():
    with tempfile.TemporaryDirectory() as work:
        # 1. Run 1, followed from the factory output: the whole recovery balances.
        c, out, err = run(work, "follow", base_paths(), base_paths(), FOLLOW + EXPECT)
        check(c == 0, "run 1 followed from the funding: every check passes", out + err)
        check("balance 100000 = 59 (fees) + 240 (anchor) + 99701 (host)" in out,
              "the balance line: 100,000 = fees 59 (16 + 17 + 26) + anchor 240 + host 99,701 (17,173 + 82,528)", out)
        check(("tx %s version 2" % FUND_TXID) in out and ("tx %s version 3" % ROOT_TXID) in out,
              "the real funding parsed (its own txid) and the root kickoff is version 3", out)

        c, out, err = run(work, "json", base_paths(), base_paths(), FOLLOW + ["--json"])
        try:
            j = json.loads(out)
            fees = [t["fee"] for t in j["transactions"]]
            ok = (c == 0 and j["money_in"] == 100000 and j["fees"] == 59 and fees == [16, 17, 26]
                  and j["groups"] == {"host": 99701, "anchor": 240}
                  and [t["txid"] for t in j["transactions"]] == LIST
                  and j["transactions"][2]["confirmations"] == 12)
        except (ValueError, KeyError, IndexError, TypeError):
            ok = False
        check(ok, "--json: the same totals, per-transaction fees 16, 17, 26, the sweep 12 blocks deep", out + err)

        # 2. The same transactions given as a list.
        c, out, err = run(work, "list", base_paths(), base_paths(), LISTED + EXPECT)
        check(c == 0 and "balance 100000 = 59 (fees) + 240 (anchor) + 99701 (host)" in out,
              "run 1 given as a list of txids: the same balance", out + err)

        # 3. Expectations.
        expect_code(work, "expect-host", base_paths(), FOLLOW + ["--expect", "host=99700"], 1,
                    ["host is 99701, expected 99700"])
        expect_code(work, "expect-fee", base_paths(), FOLLOW + ["--expect-fee", "%s=25" % SWEEP_TXID], 1,
                    ["expected 25"])

        # 4. Servers that disagree.
        expect_code(work, "other-tx", mutate(sweep_hex=ROOT_HEX), FOLLOW, 1, ["answered another transaction"])
        expect_code(work, "block-differs", mutate(root_status=status(332400, "0c")), FOLLOW, 1,
                    ["disagree on the block"])
        expect_code(work, "height-differs", mutate(root_status=status(332401, "0a")), FOLLOW, 1,
                    ["disagree on the block"])
        expect_code(work, "unconfirmed-on-one", mutate(sweep_status='{"confirmed":false}'), FOLLOW, 1,
                    ["is not confirmed on"])
        expect_code(work, "spender-differs", mutate(root_out1=UNSPENT), FOLLOW, 1, ["disagree on the spender"])
        pending = json.dumps({"spent": True, "txid": SWEEP_TXID, "vin": 1, "status": {"confirmed": False}})
        expect_code(work, "spender-pending-on-one", mutate(root_out1=pending), FOLLOW, 1, ["disagree on the spender"])

        # 5. Malformed or missing answers.
        expect_code(work, "not-hex", mutate(fund_hex="zz" + FUND_HEX[2:]), FOLLOW, 3, ["is not hex"])
        expect_code(work, "truncated", mutate(fund_hex=FUND_HEX[:-10]), FOLLOW, 3, ["ends early"])
        expect_code(work, "trailing", mutate(fund_hex=FUND_HEX + "00"), FOLLOW, 3, ["bytes after"])
        expect_code(work, "status-not-json", mutate(root_status="{confirmed"), FOLLOW, 3, ["not JSON"])
        expect_code(work, "status-no-flag", mutate(root_status="{}"), FOLLOW, 3, ["no confirmed flag"])
        expect_code(work, "prev-missing", mutate(coin_hex=None), FOLLOW, 3, ["HTTP 404"])
        expect_code(work, "server-error", mutate(coin_hex=(500, "oops")), FOLLOW, 3, ["HTTP 500"])
        expect_code(work, "tip-not-number", mutate(tip="tip"), FOLLOW, 3, ["not a number"])
        expect_code(work, "redirect", mutate(coin_hex=(302, "")), FOLLOW, 3, ["HTTP 302"])
        expect_code(work, "tip-not-ascii", mutate(tip="３３２５６０"), FOLLOW, 3,
                    ["not a number"])
        for name, h in (("height-bool", True), ("height-negative", -1), ("height-text", "332400")):
            bad = json.dumps({"confirmed": True, "block_height": h, "block_hash": "0a" * 32})
            expect_code(work, name, mutate(root_status=bad), FOLLOW, 3, ["has no block"])

        # 6. Not buried: the lower tip of the two counts.
        expect_code(work, "shallow", mutate(tip="332550"), FOLLOW + ["--min-conf", "3"], 1,
                    ["has 2 confirmations, fewer than 3"])

        # 7. A negative fee, and an output spent twice in the set.
        bad_txid, bad_hex = serialise(2, [(COIN_TXID, 0, 0xffffffff)], [(100001, CHANGE_SPK)], 0)
        bp = with_txs(base_paths(), (bad_txid, bad_hex, 332380, "0d"))
        plain = ["--funding", "100000", "--no-tree", "--allow-unnamed"]
        c, out, err = run(work, "negative-fee", bp, bp, [bad_txid] + plain)
        check(c == 1 and "pays out 1 more than it spends" in err, "a transaction paying out more than it spends: exit 1",
              err)
        c, out, err = run(work, "twice", bp, bp, [FUND_TXID, bad_txid] + plain)
        check(c == 1 and "spent twice in the set" in err, "two transactions of the set spending one output: exit 1", err)

        # 8. Imbalances the tool must refuse by itself: no --expect anywhere below.
        # 8a. The funding the caller knows is one satoshi more than went in.
        c, out, err = run(work, "funding-off", base_paths(), base_paths(),
                          ["--follow", FUND_TXID + ":0", "--funding", "100001", "--tree", ROOT_TXID] + GROUPS)
        check(c == 1 and "is not the funding 100001" in err, "funding one satoshi off: exit 1", err)

        # 8b. An extra unknown spend: the sweep left out of the list, though it spends the root's outputs.
        c, out, err = run(work, "list-omits-sweep", base_paths(), base_paths(),
                          [FUND_TXID, ROOT_TXID, "--funding", "100000", "--tree", ROOT_TXID] + GROUPS)
        check(c == 1 and ("is spent by %s, which is not in the set" % SWEEP_TXID) in err,
              "a list missing the sweep: the root's outputs are spent outside the set, exit 1", err)

        # 8c. Both servers hide the sweep: the root's outputs would be left to scripts nobody named.
        hide = base_paths()
        setp(hide, "/tx/%s/outspend/0" % ROOT_TXID, UNSPENT)
        setp(hide, "/tx/%s/outspend/1" % ROOT_TXID, UNSPENT)
        c, out, err = run(work, "servers-hide-sweep", hide, hide, FOLLOW)
        check(c == 1 and "left to a script in no group" in err and "5120a1" in err,
              "both servers hiding the sweep: the root's outputs left unnamed, exit 1", err)

        # 8d. One satoshi of the sweep paid to a script nobody named instead of the host.
        s_txid, s_hex = serialise(2, [(ROOT_TXID, 0, 0xfffffffe), (ROOT_TXID, 1, 0xfffffffe)],
                                  [(82527, HOST_FIRST), (1, STRANGER)], 332548,
                                  [[b"\x22" * 64], [b"\x55" * 64]])
        sp = with_txs(base_paths(), (s_txid, s_hex, 332549, "0b"))
        setp(sp, "/tx/%s/outspend/0" % ROOT_TXID, spent(s_txid, 0, 332549, "0b"))
        setp(sp, "/tx/%s/outspend/1" % ROOT_TXID, spent(s_txid, 1, 332549, "0b"))
        setp(sp, "/tx/%s/outspend/0" % s_txid, UNSPENT)
        setp(sp, "/tx/%s/outspend/1" % s_txid, UNSPENT)
        c, out, err = run(work, "satoshi-to-stranger", sp, sp, FOLLOW)
        check(c == 1 and "left to a script in no group" in err and STRANGER in err,
              "one satoshi of the sweep to a script nobody named: exit 1", err)
        c, out, err = run(work, "satoshi-to-stranger-allowed", sp, sp,
                          ["--follow", FUND_TXID + ":0", "--funding", "100000", "--tree", ROOT_TXID] + HOST_GROUPS
                          + ["--expect", "host=99700", "--allow-unnamed"])
        check(c == 0 and ("group script:%s 1" % STRANGER) in out,
              "the same with --allow-unnamed, the explicit opt-in: it balances and names the script", out + err)

        # 8e. One satoshi altered in the root kickoff (fee 16, a branch 41,278): a tree
        # transaction the host never printed spends the funding.
        a_root, a_root_hex = serialise(3, [(FUND_TXID, 0, 0xfffffffd)],
                                       [(41278, BRANCH_A), (41277, BRANCH_B), (240, P2A)], 0, [[b"\x11" * 64]])
        a_sweep, a_sweep_hex = serialise(2, [(a_root, 0, 0xfffffffe), (a_root, 1, 0xfffffffe)],
                                         [(82529, HOST_FIRST)], 332548, [[b"\x22" * 64], [b"\x55" * 64]])
        ap = with_txs(base_paths(), (a_root, a_root_hex, 332400, "0a"), (a_sweep, a_sweep_hex, 332549, "0b"))
        setp(ap, "/tx/%s/outspend/0" % FUND_TXID, spent(a_root, 0, 332400, "0a"))
        for n in range(3):
            setp(ap, "/tx/%s/outspend/%d" % (a_root, n), spent(a_sweep, n, 332549, "0b") if n < 2 else UNSPENT)
        setp(ap, "/tx/%s/outspend/0" % a_sweep, UNSPENT)
        ap["/tx/%s/status" % ROOT_TXID] = {"status": 404, "body": "Transaction not found"}
        c, out, err = run(work, "root-satoshi-altered", ap, ap, FOLLOW)
        check(c == 1 and "not a tree transaction of the host's set" in err,
              "a root kickoff with one satoshi moved: not the host's tree, exit 1", err)

        # 8f. A server answers the funding's txid with one satoshi altered in its bytes.
        alt = FUND_HEX.replace("7b43010000000000", "7c43010000000000")
        check(alt != FUND_HEX, "(the funding's 82,811-sat output found in its bytes)")
        expect_code(work, "bytes-satoshi-altered", mutate(fund_hex=alt), FOLLOW, 1, ["answered another transaction"])

        # 8g. A stranger's transaction, shaped like a tree transaction, spends a root branch.
        x_txid, x_hex = serialise(3, [(ROOT_TXID, 0, 0xfffffffd)], [(41037, HOST_FIRST), (240, P2A)], 0,
                                  [[b"\x77" * 64]])
        xp = with_txs(base_paths(), (x_txid, x_hex, 332549, "0b"))
        setp(xp, "/tx/%s/outspend/0" % ROOT_TXID, spent(x_txid, 0, 332549, "0b"))
        setp(xp, "/tx/%s/outspend/1" % ROOT_TXID, UNSPENT)
        setp(xp, "/tx/%s/outspend/0" % x_txid, UNSPENT)
        setp(xp, "/tx/%s/outspend/1" % x_txid, UNSPENT)
        c, out, err = run(work, "stranger-tree-tx", xp, xp, ["--follow", FUND_TXID + ":0", "--funding", "100000",
                                                            "--tree", ROOT_TXID, "--allow-unnamed"] + GROUPS)
        check(c == 1 and ("%s looks like a tree transaction" % x_txid) in err,
              "a version-3 transaction with a P2A anchor spending a branch, not in the host's set: exit 1", err)

        # 8h. A tree transaction of the host's set is confirmed, but the servers say the funding is unspent.
        hp = base_paths()
        setp(hp, "/tx/%s/outspend/0" % FUND_TXID, UNSPENT)
        c, out, err = run(work, "tree-tx-unreached", hp, hp, FOLLOW + ["--allow-unnamed"])
        check(c == 1 and ("%s of the host's set is confirmed" % ROOT_TXID) in err,
              "a confirmed tree transaction the funding does not lead to: exit 1", err)

        # 8i. A transaction of the host's set that is not version 3 with its 240-sat P2A last.
        c, out, err = run(work, "tree-shape", base_paths(), base_paths(), FOLLOW + ["--tree", SWEEP_TXID])
        check(c == 1 and ("%s is in the host's set but is not version 3" % SWEEP_TXID) in err,
              "a tree transaction of version 2 without an anchor: exit 1", err)

        # 8j. The host's set read from its sweep-tree lines.
        tf = os.path.join(work, "tree.txt")
        with open(tf, "w", encoding="utf-8") as h:
            h.write("sweep-round id=1 members=2 nodes=1 end=332548 funding=%s:0 amount=82811 finals=1\n" % FUND_TXID)
            h.write("sweep-tree node=0 parent=-1 vout=0 kind=0 depth=0 first=0 count=2 cltv=0 txid=%s vsize=167 tx=%s\n"
                    % (ROOT_TXID, ROOT_HEX))
        c, out, err = run(work, "tree-file", base_paths(), base_paths(),
                          ["--follow", FUND_TXID + ":0", "--funding", "100000", "--tree-file", tf] + GROUPS)
        check(c == 0, "the host's set read from its sweep-tree lines", out + err)

        # 8k. 8e as a list: the altered root and its sweep listed, the host's root not on chain.
        c, out, err = run(work, "list-root-satoshi-altered", ap, ap,
                          [FUND_TXID, a_root, a_sweep, "--funding", "100000", "--tree", ROOT_TXID] + GROUPS)
        check(c == 1 and ("%s looks like a tree transaction" % a_root) in err,
              "8e as a list: a tree-shaped transaction outside the host's set, exit 1", err)

        # 8l. A host's set unrelated to the list: run 1's root is then a tree-shaped stranger;
        # and a list with no transaction of the host's set at all.
        c, out, err = run(work, "list-tree-unrelated", base_paths(), base_paths(),
                          LIST + ["--funding", "100000", "--tree", "00" * 32] + GROUPS)
        check(c == 1 and ("%s looks like a tree transaction" % ROOT_TXID) in err,
              "a list whose root is not in the (unrelated) host's set: exit 1", err)
        c, out, err = run(work, "list-no-tree-tx", base_paths(), base_paths(),
                          [FUND_TXID, "--funding", "100000", "--tree", "00" * 32, "--allow-unnamed"] + GROUPS)
        check(c == 1 and "none of the host's tree transactions is in the set" in err,
              "a list with no transaction of the host's set: exit 1", err)

        # 8m. A named group with no expected total: all the money could go to it unchecked.
        client = "5120" + "dd" * 32
        c, out, err = run(work, "group-no-expect", base_paths(), base_paths(), FOLLOW + ["--group", "client=" + client])
        check(c == 2 and "client" in err and "--expect" in err, "a --group without its --expect: usage, exit 2", err)
        c, out, err = run(work, "group-unchecked", base_paths(), base_paths(),
                          FOLLOW + ["--group", "client=" + client, "--unchecked-groups"])
        check(c == 0, "the same with --unchecked-groups, the explicit opt-out", out + err)

        # 8n, 8o. Money to a pay-to-anchor output of more than 240 sat, and burnt in an OP_RETURN:
        # neither is the automatic anchor or data group.
        for name, spk, what in (("value-to-p2a", P2A, "a pay-to-anchor output of 42,528 sat"),
                                ("burn-op-return", "6a00", "42,528 sat in an OP_RETURN")):
            v_txid, v_hex = serialise(2, [(ROOT_TXID, 0, 0xfffffffe), (ROOT_TXID, 1, 0xfffffffe)],
                                      [(40000, HOST_FIRST), (42528, spk)], 332548, [[b"\x22" * 64], [b"\x55" * 64]])
            vp = with_txs(base_paths(), (v_txid, v_hex, 332549, "0b"))
            setp(vp, "/tx/%s/outspend/0" % ROOT_TXID, spent(v_txid, 0, 332549, "0b"))
            setp(vp, "/tx/%s/outspend/1" % ROOT_TXID, spent(v_txid, 1, 332549, "0b"))
            setp(vp, "/tx/%s/outspend/0" % v_txid, UNSPENT)
            setp(vp, "/tx/%s/outspend/1" % v_txid, UNSPENT)
            c, out, err = run(work, name, vp, vp, FOLLOW)
            check(c == 1 and "left to a script in no group" in err and ("42528 sat to " + spk) in err,
                  "%s is not an automatic group: exit 1" % what, err)

        # 8p. The host's set: an anchor of 239 sat.
        r_txid, r_hex = serialise(3, [(FUND_TXID, 0, 0xfffffffd)],
                                  [(41277, BRANCH_A), (41278, BRANCH_B), (239, P2A)], 0, [[b"\x11" * 64]])
        rp = with_txs(base_paths(), (r_txid, r_hex, 332400, "0a"))
        setp(rp, "/tx/%s/outspend/0" % FUND_TXID, spent(r_txid, 0, 332400, "0a"))
        for n in range(3):
            setp(rp, "/tx/%s/outspend/%d" % (r_txid, n), UNSPENT)
        c, out, err = run(work, "anchor-239", rp, rp,
                          ["--follow", FUND_TXID + ":0", "--funding", "100000", "--tree", r_txid,
                           "--allow-unnamed"] + GROUPS)
        check(c == 1 and ("%s is in the host's set but is not version 3 with a 240-sat" % r_txid) in err,
              "a tree transaction whose anchor is 239 sat: exit 1", err)

        # 8s. F10 of signet run 3: a stranger's anchor sweeper spends our 240-sat anchor (the root's
        # output 2) together with another party's anchor. The anchor ends there, as one left on chain:
        # the sweeper's other input is not ours, so money in stays the funding (the tool counted it
        # before: "money in 100240 is not the funding 100000").
        other_txid, other_hex = serialise(3, [("99" * 32, 0, 0xfffffffd)], [(1000, STRANGER), (240, P2A)], 0,
                                          [[b"\x88" * 64]])
        w_txid, w_hex = serialise(3, [(ROOT_TXID, 2, 0xfffffffd), (other_txid, 1, 0xfffffffd)],
                                  [(0, "6a1365766572797468696e6727732066696e6521")], 0)
        wp = with_txs(base_paths(), (w_txid, w_hex, 332550, "0e"), (other_txid, other_hex, 332545, "0f"))
        setp(wp, "/tx/%s/outspend/2" % ROOT_TXID, spent(w_txid, 0, 332550, "0e"))
        setp(wp, "/tx/%s/outspend/0" % w_txid, UNSPENT)
        c, out, err = run(work, "stranger-sweeps-anchor", wp, wp, FOLLOW + EXPECT)
        check(c == 0 and "balance 100000 = 59 (fees) + 240 (anchor) + 99701 (host)" in out
              and ("out 2 240 p2a left, group anchor (taken by %s:0" % w_txid) in out and w_txid not in out.split("taken by")[0]
              and other_txid not in out.replace("taken by %s:0" % w_txid, ""),
              "a stranger sweeps our anchor with another party's: the anchor is ours to the end (240, taken by the "
              "sweeper), money in is the funding 100,000, the sweeper is not in the set", out + err)
        c, out, err = run(work, "stranger-sweeps-anchor-json", wp, wp, FOLLOW + ["--json"])
        try:
            j = json.loads(out)
            ok = (c == 0 and j["money_in"] == 100000 and j["fees"] == 59 and j["groups"] == {"host": 99701, "anchor": 240}
                  and [t["txid"] for t in j["transactions"]] == LIST
                  and j["anchors_taken"] == ["%s:2 by %s:0" % (ROOT_TXID, w_txid)])
        except (ValueError, KeyError, TypeError):
            ok = False
        check(ok, "--json: the same totals, the set unchanged, anchors_taken names the root's anchor and the sweeper",
              out + err)
        c, out, err = run(work, "stranger-sweeps-anchor-list", wp, wp, LISTED + EXPECT)
        check(c == 0 and "balance 100000 = 59 (fees) + 240 (anchor) + 99701 (host)" in out
              and ("taken by %s:0" % w_txid) in out,
              "the same set given as a list: the stranger's spend of the anchor is not refused, the same balance",
              out + err)
        c, out, err = run(work, "stranger-sweeps-anchor-off", wp, wp,
                          FOLLOW + ["--expect", "anchor=239", "--expect", "in=100000"])
        check(c == 1 and "anchor is 240, expected 239" in err, "the taken anchor still counts to the satoshi: exit 1",
              err)

        # 8t. Our own child on our anchor (every input it spends is an output of the set): followed,
        # its 240 sat a fee, as before.
        k_txid, k_hex = serialise(3, [(ROOT_TXID, 2, 0xfffffffd)], [(0, "6a04677a7037")], 0)
        kp = with_txs(base_paths(), (k_txid, k_hex, 332550, "0e"))
        setp(kp, "/tx/%s/outspend/2" % ROOT_TXID, spent(k_txid, 0, 332550, "0e"))
        setp(kp, "/tx/%s/outspend/0" % k_txid, UNSPENT)
        c, out, err = run(work, "own-anchor-child", kp, kp, FOLLOW + ["--expect", "fees=299", "--expect", "in=100000"])
        check(c == 0 and "balance 100000 = 299 (fees) + 0 (data) + 99701 (host)" in out and ("tx %s" % k_txid) in out
              and "taken by" not in out,
              "our own anchor-only child: in the set, its 240 sat a fee (59 + 240 = 299)", out + err)
        c, out, err = run(work, "own-anchor-child-unlisted", kp, kp, LISTED)
        check(c == 1 and ("is spent by %s, which is not in the set" % k_txid) in err,
              "our own anchor child left out of a list: refused as before, exit 1", err)

        # 8u. Fail closed: a spender of our anchor that also spends a non-anchor output of ours (the
        # host's sweep output) and a stranger's input is followed through that output, and its foreign
        # input breaks the funding: exit 1.
        y_txid, y_hex = serialise(3, [(ROOT_TXID, 2, 0xfffffffd), (SWEEP_TXID, 0, 0xfffffffd),
                                      (other_txid, 1, 0xfffffffd)], [(82000, STRANGER)], 0,
                                  [[], [b"\x22" * 64], []])
        yp = with_txs(base_paths(), (y_txid, y_hex, 332550, "0e"), (other_txid, other_hex, 332545, "0f"))
        setp(yp, "/tx/%s/outspend/2" % ROOT_TXID, spent(y_txid, 0, 332550, "0e"))
        setp(yp, "/tx/%s/outspend/0" % SWEEP_TXID, spent(y_txid, 1, 332550, "0e"))
        setp(yp, "/tx/%s/outspend/0" % y_txid, UNSPENT)
        c, out, err = run(work, "anchor-and-ours-spent", yp, yp, FOLLOW + ["--allow-unnamed"])
        check(c == 1 and "money in 100240 is not the funding 100000" in err,
              "a spender of our anchor and of the host's output with a foreign input: followed, exit 1", err)

        # 8q. A tree file: an uppercase txid, or a line that is not the host's, is a usage error.
        for name, line in (("treefile-uppercase", SWEEP_TXID.upper()), ("treefile-unknown", "node txid=" + SWEEP_TXID)):
            with open(tf, "w", encoding="utf-8") as h:
                h.write(ROOT_TXID + "\n" + line + "\n")
            c, out, err = run(work, name, base_paths(), base_paths(),
                              ["--follow", FUND_TXID + ":0", "--funding", "100000", "--tree-file", tf] + GROUPS)
            check(c == 2 and "tree.txt" in err, "a tree file with %r: usage, exit 2" % line[:20], err)

        # 8r. A real redirect, from a loopback server: refused, never followed.
        class Redirect(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(302)
                self.send_header("Location", "http://ledger.invalid/elsewhere")
                self.end_headers()

            def log_message(self, *a):
                pass

        srv = http.server.HTTPServer(("127.0.0.1", 0), Redirect)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        try:
            url = "http://127.0.0.1:%d" % srv.server_address[1]
            r = subprocess.run([sys.executable, "-I", TOOL, "--server", url, "--server", url, FUND_TXID,
                                "--funding", "100000", "--no-tree"], capture_output=True, text=True, timeout=60)
        finally:
            srv.shutdown()
        check(r.returncode == 3 and "HTTP 302" in r.stderr, "a server's redirect: refused as HTTP 302, exit 3", r.stderr)

        # 8s. A server that hangs (driverretry; D-signetrun-18: one ledger server hung, the driver's 600 s
        # limit ended the run). Each request has --timeout for its whole answer; with --retries the same
        # server is asked again and the ledger still needs both servers' answers to every question.
        class Fixture(http.server.BaseHTTPRequestHandler):
            paths, hang, drip, cut, served, hung = {}, set(), set(), set(), [], []
            lock = threading.Lock()

            def do_GET(self):
                with self.lock:
                    first = self.path in self.hang and self.path not in self.hung
                    drip = self.path in self.drip and self.path not in self.hung
                    cut = self.path in self.cut and self.path not in self.hung
                    if first or drip or cut:
                        self.hung.append(self.path)
                if first:
                    time.sleep(5)                     # no answer at all within the client's timeout
                    return
                e = self.paths.get(self.path)
                body = (e["body"] if e else "not found").encode()
                self.send_response(e["status"] if e else 404)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                if cut:                               # half the answer, then the connection closes
                    self.wfile.write(body[:len(body) // 2])
                    self.wfile.flush()
                    self.close_connection = True
                    return
                if drip:
                    for b in body[:8]:                # a byte every 0.4 s: each read is quick, the whole is not
                        self.wfile.write(bytes([b]))
                        self.wfile.flush()
                        time.sleep(0.4)
                    return
                with self.lock:
                    self.served.append(self.path)
                self.wfile.write(body)

            def log_message(self, *a):
                pass

        class Quiet(http.server.ThreadingHTTPServer):
            daemon_threads = True

            def handle_error(self, request, client_address):
                pass

        Fixture.paths = base_paths()
        hang_path = "/tx/%s/hex" % FUND_TXID
        drip_path = "/tx/%s/status" % SWEEP_TXID
        srv_a = Quiet(("127.0.0.1", 0), type("A", (Fixture,), {}))
        srv_b = Quiet(("127.0.0.1", 0), type("B", (Fixture,), {"hang": {hang_path, "/blocks/tip/height"},
                                                                "drip": {drip_path}, "served": [], "hung": []}))
        for srv in (srv_a, srv_b):
            threading.Thread(target=srv.serve_forever, daemon=True).start()
        urls = ["--server", "http://127.0.0.1:%d" % srv_a.server_address[1],
                "--server", "http://localhost:%d" % srv_b.server_address[1]]
        try:
            t0 = time.time()
            r = subprocess.run([sys.executable, "-I", TOOL] + urls + ["--timeout", "2"] + FOLLOW,
                               capture_output=True, text=True, timeout=60)
            took = time.time() - t0
            check(r.returncode == 3 and "no whole answer within 2 s" in r.stderr and took < 20,
                  "a ledger server that hangs, no retries: cut off at --timeout 2, exit 3 after %.1f s, not a hang" % took,
                  r.stderr)
            b = srv_b.RequestHandlerClass
            b.hang, b.hung = set(), []
            t0 = time.time()
            r = subprocess.run([sys.executable, "-I", TOOL] + urls + ["--timeout", "2"] + FOLLOW,
                               capture_output=True, text=True, timeout=60)
            took = time.time() - t0
            check(r.returncode == 3 and "no whole answer within 2 s" in r.stderr and b.hung == [drip_path] and took < 20,
                  "a ledger server that answers a byte at a time, no retries: cut off at the whole answer's 2 s, "
                  "exit 3 after %.1f s" % took, r.stderr)
            b.hang, b.hung, b.served = {hang_path, "/blocks/tip/height"}, [], []
            r = subprocess.run([sys.executable, "-I", TOOL] + urls + ["--timeout", "2", "--retries", "2", "--json"]
                               + FOLLOW, capture_output=True, text=True, timeout=120)
            try:
                j = json.loads(r.stdout)
                ok = (r.returncode == 0 and j["money_in"] == 100000 and j["fees"] == 59
                      and j["groups"] == {"host": 99701, "anchor": 240}
                      and [t["txid"] for t in j["transactions"]] == LIST)
            except (ValueError, KeyError, TypeError):
                ok = False
            b = srv_b.RequestHandlerClass
            check(ok and sorted(b.hung) == sorted([hang_path, "/blocks/tip/height", drip_path])
                  and all(p in b.served for p in b.hung),
                  "the same server hanging twice and dripping once, --retries 2: each request asked again of that "
                  "server, which answered; the same totals from both servers (100,000 = 59 + 240 + 99,701)",
                  r.stdout[-300:] + r.stderr)
            cut_path = "/tx/%s/hex" % ROOT_TXID
            b.hang, b.drip, b.cut, b.hung, b.served = set(), set(), {cut_path}, [], []
            r = subprocess.run([sys.executable, "-I", TOOL] + urls + ["--timeout", "2"] + FOLLOW,
                               capture_output=True, text=True, timeout=60)
            check(r.returncode == 3 and "the answer was cut off" in r.stderr and b.hung == [cut_path],
                  "a connection dropped mid-answer, no retries: a transient failure, exit 3", r.stderr)
            b.hung, b.served = [], []
            r = subprocess.run([sys.executable, "-I", TOOL] + urls + ["--timeout", "2", "--retries", "1", "--json"]
                               + FOLLOW, capture_output=True, text=True, timeout=60)
            try:
                j = json.loads(r.stdout)
                ok = r.returncode == 0 and j["money_in"] == 100000 and j["fees"] == 59 and j["requests_asked_again"]
            except (ValueError, KeyError, TypeError):
                ok = False
            check(ok and b.hung == [cut_path] and cut_path in b.served,
                  "a connection dropped mid-answer, --retries 1: that request asked again of the same server, the "
                  "same totals (100,000 in, 59 fees)", r.stdout[-300:] + r.stderr)
        finally:
            srv_a.shutdown()
            srv_b.shutdown()
        for bad in (["--timeout", "0"], ["--timeout", "x"], ["--retries", "101"]):
            r = subprocess.run([sys.executable, "-I", TOOL, "--server", "fixture:x", "--server", "fixture:x"] + bad
                               + FOLLOW, capture_output=True, text=True, timeout=60)
            check(r.returncode == 2, "%s: usage, exit 2" % " ".join(bad), r.stderr)

        # 9. Usage.
        fa = os.path.join(work, "follow-a.json")
        r = subprocess.run([sys.executable, "-I", TOOL, "--server", "fixture:" + fa] + FOLLOW,
                           capture_output=True, text=True, timeout=60)
        check(r.returncode == 2 and "at least two" in r.stderr, "one server without --one-server: usage, exit 2",
              r.stderr)
        r = subprocess.run([sys.executable, "-I", TOOL, "--server", "http://ledger.invalid", "--server", "fixture:" + fa]
                           + FOLLOW, capture_output=True, text=True, timeout=60)
        check(r.returncode == 2, "plain http to a non-loopback server: usage, exit 2", r.stderr)
        r = subprocess.run([sys.executable, "-I", TOOL, "--server", "fixture:" + fa, "--server", "fixture:" + fa,
                            FUND_TXID] + FOLLOW, capture_output=True, text=True, timeout=60)
        check(r.returncode == 2, "txids and --follow together: usage, exit 2", r.stderr)
        for name, args, words in (
                ("no --funding", ["--follow", FUND_TXID + ":0", "--tree", ROOT_TXID] + GROUPS, "--funding"),
                ("no tree set", ["--follow", FUND_TXID + ":0", "--funding", "100000"] + GROUPS, "--tree"),
                ("an --expect for a group nobody named", FOLLOW + ["--expect", "memebrs=0"], "memebrs"),
                ("a --funding not in ASCII digits", ["--follow", FUND_TXID + ":0", "--funding", "１００",
                                                     "--tree", ROOT_TXID] + GROUPS, "not an amount")):
            r = subprocess.run([sys.executable, "-I", TOOL, "--server", "fixture:" + fa, "--server", "fixture:" + fa]
                               + args, capture_output=True, text=True, timeout=60)
            check(r.returncode == 2 and words in r.stderr, "%s: usage, exit 2" % name, r.stderr)

    print("%d failed" % len(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
