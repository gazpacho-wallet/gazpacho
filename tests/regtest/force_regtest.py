#!/usr/bin/env python3
"""RD2-4 on a real Bitcoin Core regtest node: the host forces member 1 out on
time (design 2, H6; DESIGN-2-BUILD.md 4.1 piece H2, 4.2 RD2-4).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

A T1-4 design-2 tree at 0.1 sat/vB (funding 804,835), built and signed by
tests/regtest/force_regtest with the test keys, funded and buried. The host's
forcing scheduler (core/exit/exit_force.h) is asked at every tip what is due
for member 1 (the others have moved). When it says FORCE, the host publishes
member 1's path one step per block, then its latest co-signed commitment
(member 1's balance b = 30,000), then sweeps the spare liquidity by its CSV
leaf once it is valid. Asserted:
  - the notice comes at notice_at = host_spare_by - FORCE_NOTICE_LEAD (144),
    and forcing starts exactly FORCE_NOTICE_LEAD blocks after it, at
    host_spare_by, never in the notice's block (owner row 240);
  - path and commitment confirmed by E - (B - 1); member 1's output on the
    commitment holds exactly 30,000 to its key;
  - the spare sweep is refused (non-BIP68-final) one block before the leaf
    transaction has S_spare = 144 confirmations, confirms then, before E + 1;
  - at tip E the channel payout and the spare payout are refused (inputs spent);
  - the host's ended_how is forced_by_host (9); no end_loss is due;
  - a ledger: every satoshi of the funding is in an output or a fee.
Then the schedule switched off (mutant 20 of DESIGN-2-BUILD.md 4.4: forcing
starts at host_force_by): end_loss is due at host_force_by with the capacity,
member 1's balance (30,000) and the spare, the spare sweep is
still not valid at tip E, and member 1's spare payout (100,000) is accepted at
tip E: the host loses the spare. Then a host whose scheduler first runs at
host_force_by + 1 (it was off): the notice and end_loss come, forcing never
does, through tip E + 1 (a start that late would race the member's payout);
member 1 publishes its own path, and at E its channel payout of 100,000
confirms to its key while the host's commitment can no longer confirm.
Last, mid-life, a failed channel with an HTLC in flight (decision review row
250): the host offered member 1 an HTLC of 10,000 (forwarded from upstream)
expiring at X; member 1 withholds the preimage and the channel fails at X.
The host is told nothing earlier is due, then at X the notice and the
forcing in the same block (no lead for a failed channel); it publishes the
path and its commitment with the HTLC, then its HTLC-timeout (member 1's
signature, the host's, and an anchor child, as a package). Since claim
safety's CE-1 (CLAIM-SAFETY.md 1.4; regtest CS-11a) the timeout carries
nSequence D = 144: it is refused as non-BIP68-final at every tip from the
commitment's confirmation until D blocks after it, whatever X, and accepted
then. The host's upstream expiry therefore carries D too (payment.md's
route hint, I-1): U = X + 46 + D (H18 at d = 2, plus D). The timeout is
buried with M_host to spare by U; 144 blocks later (the lead, the rule
switched off) it would miss U.
The test passes only if all four hold.

It starts its own regtest bitcoind (own datadir, a free RPC port on
127.0.0.1, listen=0, no peers), runs, and stops it.

usage: force_regtest.py FORCE_REGTEST WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import base64
import http.client
import json
import os
import shutil
import socket
import subprocess
import sys
import time

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-force"
B = 3
S_SPARE = 144
RATE = 100   # sat/kvB: the owner's 0.1 sat/vB
BAL = 30000
CAPACITY = 100000
LEAD = 144   # FORCE_NOTICE_LEAD, the lobby term's default
A = 6
M_HOST = 8
HTLC = 10000
D = 144      # CE-1: the claim delay, the host's HTLC-timeout's nSequence (channel.md 5.1)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Node:
    def __init__(self, bindir, datadir):
        self.datadir, self.port = datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1",
                        f"-rpcport={self.port}", "-minrelaytxfee=0.000001", "-fallbackfee=0.0001",
                        "-printtoconsole=0", "-txindex=1"], check=True)
        self.cookie = os.path.join(datadir, "regtest", ".cookie")
        for _ in range(100):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)

    def rpc(self, method, *params, wallet=None):
        with open(self.cookie) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=120)
        c.request("POST", "/wallet/" + wallet if wallet else "/",
                  json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}),
                  {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
        r = json.loads(c.getresponse().read())
        c.close()
        if r.get("error"):
            raise RuntimeError(f"{method}: {r['error']}")
        return r["result"]

    def stop(self):
        try:
            self.rpc("stop")
        except Exception:
            pass
        for _ in range(300):
            if not os.path.exists(os.path.join(self.datadir, "regtest", "bitcoind.pid")):
                return
            time.sleep(0.1)


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed: {r.stderr.strip()}")
    return r.stdout


def kv(words):
    return dict(zip(words[0::2], words[1::2]))


def sats(v):
    return round(v * 1e8)


def accept(node, tx):
    return node.rpc("testmempoolaccept", [tx])[0]


def conf_height(node, txid):
    try:
        t = node.rpc("getrawtransaction", txid, True)
    except RuntimeError:
        return None                                             # not sent yet
    if t.get("confirmations", 0) < 1:
        return None
    return node.rpc("getblockheader", t["blockhash"])["height"]


def scenario(node, tool, mode):
    off, late, failed = mode == "off", mode == "late", mode == "failed"
    tag = mode
    addr = node.rpc("getnewaddress", wallet=WALLET)
    w = run([tool, "params"]).split()
    amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
    assert amount == 804835, amount
    info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
    fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
    ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
    mine_blocks(node.rpc, B, addr)                      # buried: B confirmations
    ftx = node.rpc("getrawtransaction", ftxid, True)
    vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
    tip0 = node.rpc("getblockcount")
    ewd = tip0 + 150                                            # the wind-down ends here (notice after tip0)
    E = ewd + 190                                               # placement: E - E_wd = 190 >= 184 at d = 2
    X = tip0 + 6                                                # "failed": the HTLC's expiry and the failure
    U = X + (2 + 3 + 1) * A + (B - 1) + M_HOST + D              # the host's upstream expiry: H18 at d = 2, plus D (I-1)
    nodes, payouts, depths, commit, sweep, htlc = [], [], {}, None, None, None
    for line in run([tool, "build", ftxid, str(vout), str(amount), str(E)] + ([str(X)] if failed else [])).splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] == "node":
            nodes.append(kv(w))
        elif w[0] == "payout":
            d = kv(w)
            d["pays"] = []
            payouts.append(d)
        elif w[0] == "pays":
            payouts[int(w[1])]["pays"].append((int(w[2]), int(w[3]), w[4]))
        elif w[0] == "member":
            depths[int(w[1])] = (int(w[3]), int(w[5]))
        elif w[0] == "commit":
            commit = kv(w[1:])
        elif w[0] == "sweep":
            sweep = kv(w[1:])
        elif w[0] == "htlc":
            htlc = kv(w[1:])
    chan = next(q for q in payouts if q["kind"] == "3" and q["first"] == "0")
    spare = next(q for q in payouts if q["kind"] == "4" and q["first"] == "0")
    leaf = int(chan["node"])
    path = []
    i = leaf
    while i >= 0:
        path.append(i)
        i = int(nodes[i]["parent"])
    path.reverse()
    d1, plen = depths[0]
    assert plen == len(path) == d1 + 2 == 4, (depths, path)
    assert [a for _, a, _ in chan["pays"]] == [CAPACITY] and [a for _, a, _ in spare["pays"]] == [CAPACITY]
    assert int(commit["member_value"]) == BAL
    spare_value = sats(node.rpc("decoderawtransaction", nodes[leaf]["tx"])["vout"][1]["value"])
    print(f"[{tag}] T1-4 design 2: funding {ftxid}:{vout}, {amount} sat; E_wd {ewd}, E {E}; member 1 depth {d1}")

    dep = [str(depths[m][0]) for m in sorted(depths)]
    flags = {"f": 0, "o": 0, "l": 0}
    told = "-"
    seen = {}
    queue = [(nodes[i]["txid"], nodes[i]["tx"]) for i in path] + [(commit["txid"], commit["tx"])]
    sent = []
    mpath = [(nodes[i]["txid"], nodes[i]["tx"]) for i in path]
    msent = []
    plan = None
    while True:
        tip = node.rpc("getblockcount")
        if tip >= E + (2 if late else 0):
            break
        if failed and (("htlc_conf" in seen and tip - seen["htlc_conf"] + 1 >= B) or tip > U + 10):
            break
        if late and tip <= E - 40:                              # the host is off until host_force_by + 1
            node.rpc("generatetoaddress", 1, addr)
            continue
        cf = 1 if failed and tip >= X else 0
        out = run([tool, "due", str(E), str(ewd), str(tip), told, f"{flags['f']}{flags['o']}{flags['l']}{cf}",
                   str(CAPACITY), str(BAL), str(spare_value), "off" if off else "on"] + dep).splitlines()
        p = kv(out[0].split()[1:])
        plan = {k: int(v) for k, v in p.items()}
        acts = [line.split()[1] for line in out[1:]]
        if not failed:                                          # never told and forced out at end of life in one block
            assert not ("NOTICE" in acts and "FORCE" in acts), (tip, acts)
        for line in out[1:]:
            w = line.split()
            act = w[1]
            assert act not in seen, (act, tip)
            seen[act] = (tip, line)
            if act == "NOTICE":
                told = str(tip)                                 # saved in force_plan before it is sent
            elif act == "FORCE":
                flags["f"] = 1
            elif act == "END_LOSS":
                flags["l"] = 1
        if late:
            assert "FORCE" not in seen, (tip, seen)
            # member 1 publishes its own path (its exit stays open), one step per block
            if mpath:
                if not msent or conf_height(node, msent[-1]) is not None:
                    txid, tx = mpath.pop(0)
                    assert node.rpc("sendrawtransaction", tx) == txid, txid
                    msent.append(txid)
            # at tip E the channel payout (lock time E) is valid for block E + 1: member 1 sends it
            if tip == E:
                assert node.rpc("sendrawtransaction", chan["tx"]) == chan["txid"]
                seen["payout_sent"] = tip
            node.rpc("generatetoaddress", 1, addr)
            continue
        # the host publishes one step per block once forcing has started, each after its parent confirmed
        if flags["f"] and queue:
            if not sent or conf_height(node, sent[-1]) is not None:
                txid, tx = queue.pop(0)
                assert node.rpc("sendrawtransaction", tx) == txid, txid
                sent.append(txid)
        # the HTLC-timeout with its anchor child, once the commitment is in a block (its lock time X has passed)
        # CS-11a: non-final (BIP 68) until D blocks after the commitment, whatever X; tried at every tip
        cc = conf_height(node, commit["txid"])
        if failed and "htlc_sent" not in seen and cc is not None and tip >= X:
            if tip + 1 < cc + D:
                r = node.rpc("testmempoolaccept", [htlc["tx"], htlc["child"]])
                assert not r[0]["allowed"] and r[0].get("reject-reason") == "non-BIP68-final", (tip, cc, r)
                seen.setdefault("htlc_refused_first", tip)
                seen["htlc_refused_last"] = tip
                r = node.rpc("submitpackage", [htlc["tx"], htlc["child"]])
                assert r.get("package_msg") != "success", (tip, r)
            else:
                r = node.rpc("submitpackage", [htlc["tx"], htlc["child"]])
                assert r.get("package_msg") == "success", r
                seen["htlc_sent"] = tip
        if failed and "htlc_sent" in seen and "htlc_conf" not in seen:
            hc = conf_height(node, htlc["txid"])
            if hc is not None:
                seen["htlc_conf"] = hc
        # the spare sweep, once the leaf transaction is in a block
        lh = conf_height(node, nodes[leaf]["txid"])
        if lh is not None and "sweep" not in seen:
            r = accept(node, sweep["tx"])
            if tip + 1 < lh + S_SPARE:
                assert not r["allowed"] and r.get("reject-reason") == "non-BIP68-final", (tip, r)
                if tip + 2 == lh + S_SPARE:
                    seen["sweep_refused"] = tip
            else:
                assert r["allowed"], (tip, r)
                assert node.rpc("sendrawtransaction", sweep["tx"]) == sweep["txid"]
                seen["sweep"] = tip
        ch = conf_height(node, commit["txid"])
        if ch is not None and tip - ch + 1 >= B:
            flags["o"] = 1
        node.rpc("generatetoaddress", 1, addr)

    if failed:
        nt, ft = seen["NOTICE"][0], seen["FORCE"][0]
        assert nt == X and ft == X, seen                        # told and forced at the failure, no lead
        hc = seen.get("htlc_conf")
        assert hc is not None, seen
        for t in sent:
            assert conf_height(node, t) is not None, t
        assert len(sent) == len(path) + 1                       # the path, then the commitment
        ctx = node.rpc("getrawtransaction", commit["txid"], True)
        mo = ctx["vout"][int(commit["member_vout"])]
        assert sats(mo["value"]) == BAL, mo
        assert node.rpc("gettxout", commit["txid"], int(htlc["vout"]), False) is None   # spent by the timeout
        htx = node.rpc("getrawtransaction", htlc["txid"], True)
        assert htx["vin"][0]["txid"] == commit["txid"] and htx["vin"][0]["vout"] == int(htlc["vout"]), htx["vin"]
        assert htx["locktime"] == X and sats(htx["vout"][0]["value"]) == HTLC == int(htlc["amount"]), htx
        cc = conf_height(node, commit["txid"])
        assert seen["htlc_refused_first"] == cc and seen["htlc_refused_last"] == cc + D - 2, (seen, cc)   # CS-11a
        assert seen["htlc_sent"] == cc + D - 1 and hc == cc + D, (seen, cc, hc)   # the first block it may enter
        assert hc + (B - 1) + M_HOST <= U, (hc, U)              # buried, M_host to spare, by the upstream expiry
        assert hc + LEAD + (B - 1) + M_HOST > U and hc + LEAD > U   # with the lead: not even mined by U
        print(f"[failed] HTLC of {HTLC} offered to member 1, expiry X = {X}; upstream expiry U = X + 46 + D = {U}")
        print(f"[failed] CS-11a: the commitment confirmed at {cc}; the HTLC-timeout (nSequence D = {D}) was refused "
              f"non-BIP68-final at every tip from {cc} to {cc + D - 2}, accepted at {cc + D - 1}, mined at {hc}")
        print(f"[failed] channel failed at {X}: notice and forcing at {ft}, same block; path and commitment confirmed; "
              f"HTLC-timeout (package with its anchor child) confirmed at {hc}, buried by {hc + B - 1}, "
              f"+ M_host = {hc + B - 1 + M_HOST} <= U")
        print(f"[failed] switched off (the 144-block lead on a failed channel): the timeout at {hc + LEAD} > U = {U}: "
              f"the upstream HTLC times out first and member 1 can still claim {HTLC} with the preimage")
        return True
    tip = node.rpc("getblockcount")
    assert tip == E + (2 if late else 0)
    lh = conf_height(node, nodes[leaf]["txid"])
    ch = conf_height(node, commit["txid"])
    print(f"[{tag}] plan: notice {plan['notice']}, spare_by {plan['spare_by']}, force_by {plan['force_by']}, "
          f"stop_credit {plan['stop_credit']}")
    assert plan["spare_by"] == E - 184 and plan["force_by"] == E - 40 and plan["stop_credit"] == E - 46
    assert plan["lead"] == LEAD and plan["notice"] == plan["spare_by"] - LEAD
    if late:
        fb = plan["force_by"]
        assert "FORCE" not in seen, seen                        # never, from host_force_by + 1 through E + 1
        assert seen["NOTICE"][0] == fb + 1 and seen["END_LOSS"][0] == fb + 1, seen
        assert f"capacity {CAPACITY} balance {BAL} spare {spare_value}" in seen["END_LOSS"][1], seen
        assert sent == [], sent                                 # the host broadcast nothing
        for t in msent:
            assert conf_height(node, t) is not None, t
        pc = conf_height(node, chan["txid"])
        assert seen["payout_sent"] == E and pc == E + 1, (seen, pc)
        ptx = node.rpc("getrawtransaction", chan["txid"], True)
        _, amt, scr = chan["pays"][0]
        assert [(sats(o["value"]), o["scriptPubKey"]["hex"]) for o in ptx["vout"] if sats(o["value"]) == amt] == \
            [(CAPACITY, scr)], ptx["vout"]
        assert node.rpc("gettxout", chan["txid"], [o["n"] for o in ptx["vout"] if sats(o["value"]) == amt][0]) is not None
        cr = accept(node, commit["tx"])
        assert not cr["allowed"] and cr.get("reject-reason") in ("missing-inputs", "bad-txns-inputs-missingorspent"), cr
        print(f"[late] host off until {fb + 1} = host_force_by + 1: notice and end_loss there (capacity {CAPACITY}, "
              f"balance {BAL}), no forcing through tip {E + 1}; the host broadcast nothing")
        print(f"[late] member 1 published its path ({len(msent)} steps); its channel payout confirmed at {pc} = E + 1 "
              f"paying {CAPACITY} to its key; the host's commitment refused ({cr.get('reject-reason')})")
        return True
    assert seen["NOTICE"][0] == plan["notice"], seen
    chan_r = accept(node, chan["tx"])
    spare_r = accept(node, spare["tx"])
    assert not chan_r["allowed"], chan_r                        # the commitment spent the channel output
    assert chan_r.get("reject-reason") in ("missing-inputs", "bad-txns-inputs-missingorspent"), chan_r
    # the spare sweep pays the owner's 0.1 sat/vB on its own size, rounded up
    sv = node.rpc("decoderawtransaction", sweep["tx"])["vsize"]
    assert int(sweep["fee"]) == (sv * RATE + 999) // 1000, (sweep["fee"], sv)
    if not off:
        assert seen["FORCE"][0] == plan["spare_by"], seen
        assert seen["FORCE"][0] - seen["NOTICE"][0] == LEAD, seen
        for t in sent:
            assert conf_height(node, t) is not None, t
        assert ch is not None and ch <= E - (B - 1), (ch, E)
        ctx = node.rpc("getrawtransaction", commit["txid"], True)
        mo = ctx["vout"][int(commit["member_vout"])]
        assert sats(mo["value"]) == BAL and mo["scriptPubKey"]["hex"] == commit["member_script"], mo
        sh = conf_height(node, sweep["txid"])
        assert "sweep_refused" in seen and seen["sweep_refused"] == lh + S_SPARE - 2, (seen, lh)
        assert sh == lh + S_SPARE and sh <= E, (sh, lh, E)
        assert not spare_r["allowed"], spare_r                  # the host swept it before E + 1
        assert "END_LOSS" not in seen, seen
        how = run([tool, "how", str(ch), str(E)]).split()
        assert how == ["ended_how", "9"], how
        # the ledger: every satoshi of the funding is in an unspent output or a fee
        txs = [node.rpc("getrawtransaction", t, True) for t in sent + [sweep["txid"]]]
        fees = 0
        unspent = 0
        for t in txs:
            ins = 0
            for vin in t["vin"]:
                prev = node.rpc("getrawtransaction", vin["txid"], True)
                ins += sats(prev["vout"][vin["vout"]]["value"])
            outs = sum(sats(o["value"]) for o in t["vout"])
            fees += ins - outs
            for o in t["vout"]:
                if node.rpc("gettxout", t["txid"], o["n"], False) is not None:
                    unspent += sats(o["value"])
        assert fees + unspent == amount, (fees, unspent, amount)
        print(f"[on] notice at {seen['NOTICE'][0]}, forcing from {seen['FORCE'][0]} (= host_spare_by, "
              f"notice + {LEAD})")
        print(f"[on] path of {len(path)} confirmed, leaf transaction at {lh}; commitment at {ch} <= E - (B - 1) = {E - B + 1}; "
              f"member 1's output {BAL} to its key")
        print(f"[on] spare sweep refused at tip {seen['sweep_refused']} (non-BIP68-final), confirmed at {sh} = leaf + {S_SPARE}, "
              f"<= E = {E}")
        print(f"[on] at tip E: channel payout refused ({chan_r.get('reject-reason')}), spare payout refused "
              f"({spare_r.get('reject-reason')}); ended_how 9 forced_by_host; no end_loss")
        print(f"[on] ledger: {unspent} in unspent outputs + {fees} in fees = {amount}")
        return True
    # switched off: forcing starts at host_force_by
    assert seen["FORCE"][0] == plan["force_by"], seen
    assert seen["NOTICE"][0] == plan["notice"] and seen["FORCE"][0] - seen["NOTICE"][0] >= LEAD, seen
    loss = seen.get("END_LOSS")
    assert loss and loss[0] == plan["force_by"], seen
    assert f"capacity {CAPACITY} balance {BAL} spare {spare_value}" in loss[1], loss
    assert ch is not None and ch <= E - (B - 1)                 # the balance itself was still recovered
    sw = accept(node, sweep["tx"])
    assert not sw["allowed"] and sw.get("reject-reason") == "non-BIP68-final", sw
    assert spare_r["allowed"], spare_r                           # member 1 takes the spare at E: the host's loss
    assert [a for _, a, _ in spare["pays"]] == [CAPACITY]
    print(f"[off] forcing from {seen['FORCE'][0]} (= host_force_by); end_loss at {loss[0]}: capacity {CAPACITY}, "
          f"balance {BAL}, spare {spare_value}: the host stands to lose {CAPACITY - BAL} + {spare_value}")
    print(f"[off] leaf transaction at {lh}: sweep not valid before {lh + S_SPARE} > E = {E}; at tip E member 1's spare "
          f"payout of {CAPACITY} is accepted: the host lost the spare")
    return True


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    for mode in ("on", "off", "late", "failed"):
        node = Node(bindir, os.path.join(work, mode))
        try:
            node.rpc("createwallet", WALLET)
            addr = node.rpc("getnewaddress", wallet=WALLET)
            mine_blocks(node.rpc, 101, addr)
            scenario(node, tool, mode)
        finally:
            node.stop()
    print("PASS: RD2-4, the host forces member 1 out from host_spare_by; switched off, it loses the spare; "
          "started late, it never forces and member 1 takes its channel payout; a failed channel's HTLC is "
          "enforced within H18's delta")
    return 0


if __name__ == "__main__":
    sys.exit(main())
