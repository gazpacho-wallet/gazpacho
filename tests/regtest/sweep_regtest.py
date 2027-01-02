#!/usr/bin/env python3
"""The member's sweeps after leaving alone, on a real Bitcoin Core regtest
node (spec/exit.md 6.3 step 7; docs/design-2026-12/UPSTREAM-COMPARE.md X-9,
X-10 and section 3a's gate line; docs/SLICE-3-PLAN.md S3-T4 branch (a)).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS. The sweeps are signed through
the test-only hook (signer/tests/sweep_test_hook.c), behind the proposed
signer purpose 0x0612's check: the purpose itself is reserved (D-sweeps-1).

Member 1 of T1-4 (design 2) leaves alone: its path, then its own commitment
(to_local = its balance exactly: the host pays the commitment's fee, so the
member's share of it is 0). The host is stopped from the start and is never
asked for anything: a host that stalls changes nothing here. At every tip the
sweep engine (core/exit/exit_sweep.c, through tests/regtest/sweep_regtest.c)
reads the chain's heights and acts; its record is kept in a file across runs.

Scenarios (all run by default):
  plain   S3-T4 (a) with b = 60,000: "back at block C + 144" from the
          commitment's confirmation C; nothing built at any tip before
          C + 143; at C + 142 the same sweep is refused by the node
          (non-BIP68-final), at C + 143 the engine builds it, saves it, sends
          it; buried, it is RETURNED. A restart at each save point: killed
          after the build (nothing saved, nothing sent), after the save
          (nothing sent; the restart sends the same txid), after the return
          is written (nothing more). Asserted from the chain: the sweep pays
          member 1's fresh address exactly 60,000 - fee, the fee exactly
          ceil(0.1 x vsize), and that address holds exactly that.
  reorg   The commitment's block is invalidated at C + 10; it confirms again
          at C + 5; nothing is built at the old due tip C + 143, the sweep
          goes at C + 148, paying exactly 60,000 - fee.
  htlcs   b = 60,000 with two payments in flight: A (20,000, received, its
          preimage held) claimed by HTLC-success, B (15,000, sent) timed out
          by HTLC-timeout at its expiry. to_local, then each second stage
          after its own delay, each swept alone; member 1 receives exactly
          60,000 + 20,000 + 15,000 less the three sweep fees.
  batch   As htlcs, the wallet offline until every output is due: one sweep
          of all three, 95,000 - 29 at 0.1 sat/vB.
  release ENABLED 0 (a release build): nothing is ever built; every due output
          shows not_enabled ("sweeping is not enabled in this release; your
          coins are waiting and safe").
  spent   (fix round 1 of #410, the reviewers' High) As batch: the engine's
          batch of all three is sent; another copy of the same wallet (a
          restored older backup) sweeps second stage A alone to its own next
          receive index at a higher fee, which replaces the batch and
          confirms. The engine's batch is refused; the engine learns which
          input is spent and by what (every output pays the wallet's own
          receive chain: "already returned in transaction T", no alarm), the
          batch is recorded dead once that spend is buried, and the OTHER TWO
          are rebuilt and swept, exactly 75,000 - 22, to the channel's one
          destination. A wallet restored from its words finds every swept
          coin on its receive chain within the gap of 20: exactly
          74,978 + 19,000.
  refee   (job sweeps2, D-sweeps2-4) b = 60,000: the sweep is sent at fee 14
          and no block takes it for a day and a half at a steady estimate:
          it stays the one version, fee 14 (the clock alone raises no fee).
          The estimate at 1,099 sat/kvB changes nothing; at 5,000 the engine
          builds the second version at exactly that rate, fee 690, which the
          node accepts as a replacement (BIP 125) and which confirms:
          member 1 receives exactly 60,000 - 690.
  refused (job sweeps3; reviews of #410: rev a M3, rev b M2 and M4) b =
          60,000, a wallet that gave out 25 receive addresses before the
          exit, so the channel's destination is index 25. A restored
          (frozen) signer signs no sweep; a channel signer that pinned
          nothing allows only indexes 0 to 19. Each is REFUSED by the real
          signer operation: nothing is built, nothing reaches a mempool, the
          60,000 sat stay where only member 1's key spends them, and the
          screen shows the alert "refused" with its reason (2: restored;
          1: the address), not "coming back now". With a signer whose own
          mark covers the address (what pieces A2 and A4 would give; here a
          payout pin at index 10) the same sweep is signed; after that
          signer restarts without its pin, the saved sweep cannot be signed
          again and is shown refused, not "returning"; with the pin back it
          is sent and member 1 receives exactly 60,000 - 14 at index 25.
  unreturned (job sweeps3; rev a M4, rev b L1) As plain to "returned"; then
          the block that confirmed the sweep is reorganised away: at the
          next tip the engine records the sweep as saved again and sends it
          again; it confirms again and is returned again, 60,000 - 14.

usage: sweep_regtest.py SWEEP_REGTEST WORKDIR [SCENARIO...]
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import math
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from force_regtest import Node, run, kv, sats, conf_height  # noqa: E402
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-sweep"
B = 3
W = 144
RATE = 100         # sat/kvB: 0.1 sat/vB, the test networks' rate
BAL = 60000
A_SAT, B_SAT = 20000, 15000


def fund(node, tool, addr):
    w = run([tool, "params"]).split()
    amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
    info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
    fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
    ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
    mine_blocks(node.rpc, B, addr)
    ftx = node.rpc("getrawtransaction", ftxid, True)
    vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
    return ftxid, vout, amount


def build(node, tool, tag, htlc):
    addr = node.rpc("getnewaddress", wallet=WALLET)
    ftxid, vout, amount = fund(node, tool, addr)
    tip0 = node.rpc("getblockcount")
    E = tip0 + 2000
    X = tip0 + 60 if htlc else 0       # B's expiry: after the commitment, before to_local matures
    f = {"addr": addr, "base": [ftxid, str(vout), str(amount), str(E), str(BAL), str(X)], "X": X, "nodes": [],
         "htlc": {}, "items": [], "sweeps": {}, "tag": tag}
    for line in run([tool, "build"] + f["base"]).splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] == "node":
            f["nodes"].append(kv(w[2:]))
        elif w[0] == "own":
            f["own"] = kv(w[1:])
        elif w[0] == "htlc":
            f["htlc"][w[1]] = kv(w[2:])
        elif w[0] == "item":
            d = kv(w[2:])
            d["i"] = int(w[1])
            f["items"].append(d)
        elif w[0] == "dest":
            f["dest"] = w[4]
    assert int(f["own"]["to_local"]) == BAL and int(f["own"]["delay"]) == W, f["own"]
    kinds = sorted(int(it["kind"]) for it in f["items"])
    assert kinds == ([1, 2, 3] if htlc else [1]), kinds
    print(f"[{tag}] T1-4 design 2: funding {ftxid}:{vout}; member 1's path of {len(f['nodes'])} transactions, its own "
          f"commitment {f['own']['txid'][:16]}.. with to_local exactly {BAL} (delay {W}; fee {f['own']['fee']} from the "
          f"host's side)" + (f"; payments A {A_SAT} (received) and B {B_SAT} (sent, expiry {X})" if htlc else ""))
    return f


def mine(node, f, n=1):
    mine_blocks(node.rpc, n, f["addr"])


def leave(node, f):
    """The path, one block per level, then the own commitment; returns its confirmation height."""
    for nd in f["nodes"]:
        assert node.rpc("sendrawtransaction", nd["tx"]) == nd["txid"]
        mine(node, f)
    assert node.rpc("sendrawtransaction", f["own"]["tx"]) == f["own"]["txid"]
    mine(node, f)
    c = conf_height(node, f["own"]["txid"])
    assert c == node.rpc("getblockcount"), c
    return c


def item_of(f, kind):
    return next(it for it in f["items"] if int(it["kind"]) == kind)


def spender_of(node, f, it, h):
    """The confirmed transaction spending item `it` (its parent confirmed at h), asked per outpoint: None when
    unspent; else (height, txid, raw hex)."""
    if node.rpc("gettxout", it["txid"], int(it["vout"]), False) is not None:
        return None
    key = (it["txid"], int(it["vout"]))
    if key in f.setdefault("spenders", {}):
        hh, txid, raw = f["spenders"][key]
        if conf_height(node, txid) == hh:
            return f["spenders"][key]
    for height in range(h, node.rpc("getblockcount") + 1):
        blk = node.rpc("getblock", node.rpc("getblockhash", height), 2)
        for tx in blk["tx"]:
            if any(i.get("txid") == key[0] and i.get("vout") == key[1] for i in tx["vin"]):
                f["spenders"][key] = (height, tx["txid"], tx["hex"])
                return f["spenders"][key]
    return None


def tick(node, tool, f, state, est=RATE, enabled=1, kill="-", send=True):
    tip = node.rpc("getblockcount")
    args = [tool, "run"] + f["base"] + [state, str(tip), str(est), str(enabled), kill]
    for it in f["items"]:
        h = conf_height(node, it["txid"])
        if h:
            args.append(f"p{it['i']}={h}")
            sp = spender_of(node, f, it, h)
            if sp:
                args.append(f"q{it['i']}={sp[0]}:{sp[1]}:{sp[2]}")
    for k, txid in sorted(f["sweeps"].items()):
        h = conf_height(node, txid)
        if h:
            args.append(f"s{k}={h}")
        if k in f.setdefault("refused", set()):
            args.append(f"x{k}=1")
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode not in (0, 3) or (r.returncode == 3 and kill == "-"):
        sys.exit(f"{' '.join(args[:2])} at {tip} failed ({r.returncode}): {r.stderr.strip()}")
    out = {"tip": tip, "built": [], "saved": [], "send": [], "returned": [], "dead": [], "view": {}, "alert": [],
           "dest": [], "refused": [], "signer_refused": [], "unreturned": [], "killed": r.returncode == 3}
    for line in r.stdout.splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] in ("built", "bumped"):
            d = kv(w[2:])
            d["k"] = int(w[1])
            out["built"].append(d)
            f["sweeps"][d["k"]] = d["txid"]
            f.setdefault("refused", set()).discard(d["k"])
        elif w[0] in ("dest_taken", "dest_saved"):
            out["dest"].append((w[0], int(w[1])))
        elif w[0] == "alert":
            d = kv(w[2:])
            d["i"] = int(w[1])
            out["alert"].append(d)
        elif w[0] == "saved":
            out["saved"].append(int(w[1]))
        elif w[0] == "send":
            d = kv(w[2:])
            d["k"] = int(w[1])
            out["send"].append(d)
        elif w[0] == "returned":
            d = kv(w[2:])
            d["k"] = int(w[1])
            out["returned"].append(d)
        elif w[0] == "dead":
            out["dead"].append(int(w[1]))
        elif w[0] == "unreturned":
            out["unreturned"].append(int(w[1]))
        elif w[0] == "refused":
            # the signer refused: "refused build|bump|send K why R index I"
            d = kv(w[3:])
            out["signer_refused"].append((w[1], int(w[2]), int(d["why"]), int(d["index"])))
        elif w[0] == "view":
            d = kv(w[2:])
            out["view"][int(w[1])] = d
    if send:
        for s in out["send"]:
            try:
                assert node.rpc("sendrawtransaction", s["tx"]) == s["txid"], s
            except RuntimeError as e:
                if f.get("tolerate_in_mempool") and "already in mempool" in str(e).replace("-", " "):
                    continue    # put back by a reorganisation: it is where the engine wants it
                if not f.get("tolerate_refusal"):
                    raise
                # refused (an input spent or in conflict): the next tick tells the engine (xK=1)
                f.setdefault("refused", set()).add(s["k"])
                out["refused"].append((s["k"], str(e)))
    return out


def check_sweep(node, f, txid, items, tag, dest=None, rate=RATE):
    """From the chain: the sweep spends exactly `items`, pays the fresh address exactly their sum less a fee of
    ceil(rate x vsize / 1000) (0.1 sat/vB unless given); returns (amount, fee)."""
    tx = node.rpc("getrawtransaction", txid, True)
    spent = sorted((i["txid"], i["vout"]) for i in tx["vin"])
    want = sorted((it["txid"], int(it["vout"])) for it in items)
    assert spent == want, (spent, want)
    assert all(i["sequence"] == W for i in tx["vin"]), tx["vin"]
    assert len(tx["vout"]) == 1 and tx["vout"][0]["scriptPubKey"]["hex"] == (dest or f["dest"]), tx["vout"]
    total = sum(int(it["value"]) for it in items)
    amount = sats(tx["vout"][0]["value"])
    fee = total - amount
    assert fee == math.ceil(rate * tx["vsize"] / 1000), (fee, tx["vsize"])
    print(f"[{tag}] sweep {txid[:16]}.. spends {len(items)} output(s) of {total} sat, vsize {tx['vsize']}, fee {fee} "
          f"(ceil({rate / 1000:g} x {tx['vsize']})), pays member 1's receive address exactly {amount}")
    return amount, fee


def wallet_holds(node, f):
    r = node.rpc("scantxoutset", "start", [f"raw({f['dest']})"])
    return sats(r["total_amount"])


def run_until_returned(node, tool, f, state, last_tip, due_tips):
    """Each tip from the current one to last_tip: builds only at the tips in due_tips (each a set of item kinds);
    returns {k: (txid, built tip)}."""
    built = {}
    while True:
        o = tick(node, tool, f, state)
        tip = o["tip"]
        if tip in due_tips:
            assert len(o["built"]) == 1 and o["saved"] == [o["built"][0]["k"]] and len(o["send"]) == 1, (tip, o)
            built[o["built"][0]["k"]] = (o["built"][0]["txid"], tip)
        else:
            assert o["built"] == [], (tip, o["built"])
        if tip >= last_tip:
            return built
        mine(node, f)


def scenario_plain(node, tool, work, tag):
    f = build(node, tool, tag, False)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    tl = item_of(f, 1)
    # confirmed: shown "back at C + 144"; nothing built before C + 143
    o = tick(node, tool, f, state)
    v = o["view"][tl["i"]]
    assert v["state"] == "maturing" and int(v["back_at"]) == c + W, v
    mine(node, f, W - 3)                                       # tip C + 141
    for _ in range(2):
        o = tick(node, tool, f, state)
        assert o["built"] == [] and o["send"] == [] and o["view"][tl["i"]]["state"] == "maturing", o
        if o["tip"] == c + W - 2:
            # the too-early case: the very sweep the engine will make is refused by the node one block early
            e = kv(run([tool, "early"] + f["base"] + [str(1 << tl["i"]), "14"]).split()[1:])
            r = node.rpc("testmempoolaccept", [e["tx"]])[0]
            assert not r["allowed"] and r["reject-reason"] == "non-BIP68-final", r
            early_txid = e["txid"]
        else:
            mine(node, f)
    assert o["tip"] == c + W - 2
    mine(node, f)                                              # C + 143: due
    # save point 1: killed after the build, before the save: nothing saved, nothing sent
    o = tick(node, tool, f, state, kill="after_build")
    assert o["killed"] and len(o["built"]) == 1 and o["saved"] == [] and o["send"] == [], o
    # the destination was taken and saved in a batch of its own first (exit.md 3.4, register row 89): the record
    # holds it alone (16 bytes, no sweep)
    assert o["dest"] == [("dest_taken", 0), ("dest_saved", 0)], o["dest"]
    assert os.path.getsize(state) == 16 and node.rpc("getrawmempool") == []
    txid = o["built"][0]["txid"]
    assert txid == early_txid, (txid, early_txid)
    # save point 2: built again (the same txid), saved, killed before the send: nothing in any mempool
    o = tick(node, tool, f, state, kill="after_save")
    assert o["killed"] and o["built"][0]["txid"] == txid and o["saved"] == [0] and o["send"] == [], o
    assert os.path.exists(state) and node.rpc("getrawmempool") == []
    # the restart sends the saved sweep, signed again with the same txid
    o = tick(node, tool, f, state)
    assert o["built"] == [] and [s["txid"] for s in o["send"]] == [txid], o
    assert node.rpc("getrawmempool") == [txid]
    v = o["view"][tl["i"]]
    assert v["state"] == "sent" and int(v["returned"]) == BAL - 14 and v["txid"] == txid, v
    print(f"[{tag}] own commitment confirmed at {c}: nothing built at any tip to {c + W - 2} (where the node refuses the "
          f"same sweep: non-BIP68-final); at {c + W - 1} built {txid[:16]}.., killed before its save (nothing saved, "
          f"nothing sent), built again with the same txid, saved, killed before the send (nothing sent), then sent "
          f"by the restart")
    mine(node, f)                                              # confirmed at C + 144
    assert conf_height(node, txid) == c + W
    o = tick(node, tool, f, state)
    assert o["send"] == [] and o["returned"] == [], o          # confirmed: not resent; not yet buried
    mine(node, f, 2)                                           # three confirmations
    # save point 3: the return written, then killed; the restart does nothing more
    o = tick(node, tool, f, state, kill="after_done")
    assert o["killed"] and len(o["returned"]) == 1 and int(o["returned"][0]["height"]) == c + W, o
    o = tick(node, tool, f, state)
    assert o["built"] == [] and o["send"] == [] and o["returned"] == [], o
    v = o["view"][tl["i"]]
    assert v["state"] == "returned" and int(v["height"]) == c + W and v["txid"] == txid, v
    amount, fee = check_sweep(node, f, txid, [tl], tag)
    assert amount == BAL - fee and fee == 14, (amount, fee)
    assert wallet_holds(node, f) == BAL - fee
    restored_finds(node, tool, f, tag, BAL - fee)
    print(f"[{tag}] returned: {amount} sat in transaction {txid[:16]}.. (confirmed at {c + W}, buried at {c + W + 2}); "
          f"member 1's wallet holds exactly {BAL} - 0 (its commitment fee share) - {fee} = {amount}; the host was never "
          f"asked for anything")


def scenario_reorg(node, tool, work, tag):
    f = build(node, tool, tag, False)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    tl = item_of(f, 1)
    mine(node, f, 10)
    o = tick(node, tool, f, state)
    assert int(o["view"][tl["i"]]["back_at"]) == c + W
    # the commitment's block reorganised away; five empty blocks; it confirms again at C + 5
    node.rpc("invalidateblock", node.rpc("getblockhash", c))
    assert conf_height(node, f["own"]["txid"]) is None
    # the wallet rebroadcasts its commitment as every sent step until buried (exit.md 6.3 step 4); Bitcoin Core
    # does not put a version 3 transaction back in its mempool at a reorganisation by itself
    if f["own"]["txid"] not in node.rpc("getrawmempool"):
        assert node.rpc("sendrawtransaction", f["own"]["tx"]) == f["own"]["txid"]
    for _ in range(5):
        node.rpc("generateblock", f["addr"], [])
    o = tick(node, tool, f, state)
    assert o["view"][tl["i"]]["state"] == "waiting", o["view"]
    node.rpc("generateblock", f["addr"], [f["own"]["txid"]])
    c2 = conf_height(node, f["own"]["txid"])
    assert c2 == c + 5, (c, c2)
    o = tick(node, tool, f, state)
    assert int(o["view"][tl["i"]]["back_at"]) == c2 + W, o["view"]
    mine(node, f, c + W - 1 - node.rpc("getblockcount"))       # the old due tip
    o = tick(node, tool, f, state)
    assert o["tip"] == c + W - 1 and o["built"] == [] and o["send"] == [], o
    mine(node, f, c2 + W - 2 - o["tip"])
    o = tick(node, tool, f, state)
    assert o["tip"] == c2 + W - 2 and o["built"] == [], o
    mine(node, f)
    o = tick(node, tool, f, state)
    assert o["tip"] == c2 + W - 1 and len(o["send"]) == 1, o
    txid = o["send"][0]["txid"]
    mine(node, f, B)
    o = tick(node, tool, f, state)
    assert len(o["returned"]) == 1, o
    amount, fee = check_sweep(node, f, txid, [tl], tag)
    assert amount == BAL - fee and wallet_holds(node, f) == BAL - fee
    print(f"[{tag}] commitment confirmed at {c}, reorganised away at {c + 10}, confirmed again at {c2}: nothing built "
          f"at the old due tip {c + W - 1}; swept at {c2 + W - 1} (the delay restarted), exactly {amount}")


def claim_htlcs(node, f, c):
    """HTLC-success of A right after the commitment, HTLC-timeout of B at its expiry, each with its anchor-only
    child as a package; returns their confirmation heights."""
    hs, ht = f["htlc"]["success"], f["htlc"]["timeout"]
    assert int(hs["amount"]) == A_SAT and int(ht["amount"]) == B_SAT and int(ht["locktime"]) == f["X"], (hs, ht)
    r = node.rpc("submitpackage", [hs["tx"], hs["child"]])
    assert r["package_msg"] == "success", r
    mine(node, f)
    s = conf_height(node, hs["txid"])
    assert s == c + 1, (s, c)
    while node.rpc("getblockcount") < f["X"]:
        mine(node, f)
    r = node.rpc("submitpackage", [ht["tx"], ht["child"]])
    assert r["package_msg"] == "success", r
    mine(node, f)
    t = conf_height(node, ht["txid"])
    assert t == f["X"] + 1, (t, f["X"])
    return s, t


def scenario_htlcs(node, tool, work, tag):
    f = build(node, tool, tag, True)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    s, t = claim_htlcs(node, f, c)
    tl, su, tm = item_of(f, 1), item_of(f, 2), item_of(f, 3)
    o = tick(node, tool, f, state)
    backs = {k: int(o["view"][it["i"]]["back_at"]) for k, it in (("to_local", tl), ("success", su), ("timeout", tm))}
    assert backs == {"to_local": c + W, "success": s + W, "timeout": t + W}, backs
    mine(node, f, c + W - 3 - o["tip"])
    built = run_until_returned(node, tool, f, state, t + W + 2, {c + W - 1, s + W - 1, t + W - 1})
    assert len(built) == 3, built
    total = 0
    fees = []
    for (txid, tip), items in zip(sorted(built.values(), key=lambda x: x[1]), ([tl], [su], [tm])):
        amount, fee = check_sweep(node, f, txid, items, tag)
        total += amount
        fees.append(fee)
    owed = BAL + A_SAT + B_SAT
    assert total == owed - sum(fees) and wallet_holds(node, f) == total, (total, owed, fees)
    print(f"[{tag}] to_local swept at {c + W - 1}, A's second stage (HTLC-success at {s}) at {s + W - 1}, B's (HTLC-timeout "
          f"at {t}) at {t + W - 1}: member 1 holds exactly {BAL} + {A_SAT} + {B_SAT} - {' - '.join(map(str, fees))} = {total}")


def scenario_batch(node, tool, work, tag):
    f = build(node, tool, tag, True)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    s, t = claim_htlcs(node, f, c)
    mine(node, f, t + W - 1 - node.rpc("getblockcount"))      # the wallet comes back once all three are due
    o = tick(node, tool, f, state)
    assert len(o["built"]) == 1 and len(o["send"]) == 1, o
    txid = o["send"][0]["txid"]
    mine(node, f, B)
    o = tick(node, tool, f, state)
    assert len(o["returned"]) == 1, o
    amount, fee = check_sweep(node, f, txid, f["items"], tag)
    assert fee == 29 and amount == BAL + A_SAT + B_SAT - 29 and wallet_holds(node, f) == amount, (amount, fee)
    print(f"[{tag}] the wallet offline until {t + W - 1}: one sweep of all three outputs, exactly "
          f"{BAL + A_SAT + B_SAT} - {fee} = {amount}")


def scenario_release(node, tool, work, tag):
    f = build(node, tool, tag, False)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    mine(node, f, W + 20)
    o = tick(node, tool, f, state, enabled=0)
    tl = item_of(f, 1)
    assert o["built"] == [] and o["send"] == [] and o["view"][tl["i"]]["state"] == "not_enabled", o
    assert not os.path.exists(state) and node.rpc("getrawmempool") == []
    out = node.rpc("gettxout", f["own"]["txid"], int(f["own"]["to_local_vout"]))
    assert out and sats(out["value"]) == BAL, out
    print(f"[{tag}] a release build at {o['tip']} (commitment at {c}): nothing built or sent; the screen shows "
          f"not_enabled, and to_local's {BAL} sat stay unspent where only member 1's key can spend them")


def restored_finds(node, tool, f, tag, want):
    """A wallet restored from its words alone: walk the receive chain, stop after 20 unused in a row; returns the
    total it finds, which must be `want`."""
    scripts = [w.split()[3] for w in run([tool, "restore", "100"]).splitlines()]
    total, unused, i = 0, 0, 0
    while unused < 20:
        r = node.rpc("scantxoutset", "start", [f"raw({scripts[i]})"])
        amt = sats(r["total_amount"])
        total += amt
        unused = 0 if amt else unused + 1
        i += 1
    assert total == want, (total, want)
    print(f"[{tag}] a wallet restored from its words finds {total} sat on its receive chain (indexes 0 to {i - 21}, "
          f"gap 20): every swept coin")


def scenario_spent(node, tool, work, tag):
    f = build(node, tool, tag, True)
    f["tolerate_refusal"] = True
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    s, t = claim_htlcs(node, f, c)
    tl, su, tm = item_of(f, 1), item_of(f, 2), item_of(f, 3)
    mine(node, f, t + W - 1 - node.rpc("getblockcount"))      # every output due
    T = node.rpc("getblockcount")
    o = tick(node, tool, f, state)
    assert len(o["built"]) == 1 and len(o["send"]) == 1 and int(o["built"][0]["fee"]) == 29, o
    batch = o["send"][0]["txid"]
    assert node.rpc("getrawmempool") == [batch]
    # another copy of this wallet sweeps A alone to its own next receive index (1) at 1,000 sat: it replaces
    # the batch (full replacement) and confirms
    e = kv(run([tool, "early"] + f["base"] + [str(1 << su["i"]), "1000", "1"]).split()[1:])
    assert node.rpc("sendrawtransaction", e["tx"]) == e["txid"]
    assert node.rpc("getrawmempool") == [e["txid"]], node.rpc("getrawmempool")
    mine(node, f)                                              # T + 1
    o = tick(node, tool, f, state)
    # the engine knows the input is spent (asked per outpoint): the batch is not sent again; not buried yet
    assert o["send"] == [] and o["built"] == [] and o["dead"] == [] and o["alert"] == [], o
    assert o["view"][su["i"]]["state"] == "elsewhere" and o["view"][su["i"]]["txid"] == e["txid"], o["view"]
    mine(node, f)                                              # T + 2
    o = tick(node, tool, f, state)
    assert o["dead"] == [] and o["built"] == [], o
    mine(node, f)                                              # T + 3: the spend buried
    o = tick(node, tool, f, state)
    assert len(o["dead"]) == 1 and o["built"] == [], o
    assert len(o["alert"]) == 1 and o["alert"][0]["i"] == su["i"] and o["alert"][0]["class"] == "1" and \
        o["alert"][0]["serious"] == "0" and o["alert"][0]["txid"] == e["txid"], o["alert"]
    assert o["view"][tl["i"]]["state"] == "retry", o["view"]
    mine(node, f)                                              # T + 4: the other two
    o = tick(node, tool, f, state)
    assert len(o["built"]) == 1 and len(o["send"]) == 1 and o["dest"] == [], o   # the same destination, no new index
    rebuilt = o["send"][0]["txid"]
    mine(node, f, B)
    o = tick(node, tool, f, state)
    assert len(o["returned"]) == 1, o
    amount, fee = check_sweep(node, f, rebuilt, [tl, tm], tag)
    assert fee == 22 and amount == BAL + B_SAT - 22, (amount, fee)
    other_amount = A_SAT - 1000
    print(f"[{tag}] batch {batch[:16]}.. replaced by another copy's sweep of A ({e['txid'][:16]}.., {other_amount} to "
          f"receive index 1), never sent again, dead once that spend was buried at {T + 3}, shown \"already returned\" (no alarm); "
          f"the other two swept at {T + 4}: exactly {BAL} + {B_SAT} - {fee} = {amount} to the one destination")
    restored_finds(node, tool, f, tag, amount + other_amount)


def scenario_refee(node, tool, work, tag):
    f = build(node, tool, tag, False)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    tl = item_of(f, 1)
    mine(node, f, W - 1)                                       # tip C + 143: due
    o = tick(node, tool, f, state)
    assert o["tip"] == c + W - 1 and len(o["built"]) == 1 and int(o["built"][0]["fee"]) == 14, o
    first = o["built"][0]["txid"]
    assert node.rpc("getrawmempool") == [first]
    # a day and a half of blocks that leave it out, the estimate steady: the one version is offered at every tip
    # (not sent again here: the node still holds it), no other is built, and the node holds it alone
    for _ in range(W + W // 2):
        node.rpc("generateblock", f["addr"], [])
        o = tick(node, tool, f, state, send=False)
        assert o["built"] == [] and [x["txid"] for x in o["send"]] == [first], o
    assert node.rpc("getrawmempool") == [first] and conf_height(node, first) is None
    days = node.rpc("getblockcount") - (c + W - 1)
    # the estimate a little higher, short of the rate plus the incremental relay fee: nothing
    o = tick(node, tool, f, state, est=1099, send=False)
    assert o["built"] == [] and [x["txid"] for x in o["send"]] == [first], o
    # the estimate at 5 sat/vB: the second version, at exactly that rate, saved, then sent; the node takes it as
    # the replacement of the first
    o = tick(node, tool, f, state, est=5000, send=False)
    assert len(o["built"]) == 1 and o["saved"] == [0] and int(o["built"][0]["fee"]) == 690 and \
        int(o["built"][0]["rate"]) == 5000 and int(o["built"][0]["amount"]) == BAL - 690, o
    second = o["built"][0]["txid"]
    assert second != first and o["send"][-1]["txid"] == second, o
    assert node.rpc("sendrawtransaction", o["send"][-1]["tx"]) == second
    assert node.rpc("getrawmempool") == [second]
    mine(node, f)
    h = conf_height(node, second)
    assert h == node.rpc("getblockcount") and conf_height(node, first) is None
    mine(node, f, B - 1)
    o = tick(node, tool, f, state, est=5000)
    assert len(o["returned"]) == 1 and int(o["returned"][0]["height"]) == h and o["built"] == [] and o["send"] == [], o
    v = o["view"][tl["i"]]
    assert v["state"] == "returned" and v["txid"] == second and int(v["returned"]) == BAL - 690, v
    amount, fee = check_sweep(node, f, second, [tl], tag, rate=5000)
    assert fee == 690 and amount == BAL - 690 and wallet_holds(node, f) == BAL - 690, (amount, fee)
    print(f"[{tag}] sent at fee 14 and left out of {days} blocks at a steady estimate: still the one version, fee 14; "
          f"at an estimate of 1,099 sat/kvB nothing; at 5,000 the second version {second[:16]}.. at fee 690 replaced "
          f"it in the node's mempool and confirmed at {h}: member 1's wallet holds exactly {BAL} - 690 = {amount}")


def scenario_refused(node, tool, work, tag):
    f = build(node, tool, tag, False)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    tl = item_of(f, 1)
    scripts = [w.split()[3] for w in run([tool, "restore", "30"]).splitlines()]

    def unspent():
        out = node.rpc("gettxout", f["own"]["txid"], int(f["own"]["to_local_vout"]))
        return out is not None and sats(out["value"]) == BAL and node.rpc("getrawmempool") == []

    def refused_view(o, why):
        v = o["view"][tl["i"]]
        return v["state"] == "refused" and v["alert"] == "1" and int(v["why"]) == why

    with open(state + ".mark", "w") as m:
        m.write("25\n")                                        # the wallet gave out indexes 0 to 24 before the exit
    mine(node, f, W - 1)                                       # C + 143: due
    # 1. a wallet restored from its words during the wait: its signer is frozen and signs no sweep
    open(state + ".frozen", "w").close()
    o = tick(node, tool, f, state)
    assert o["dest"] == [("dest_taken", 25), ("dest_saved", 25)], o["dest"]
    assert o["signer_refused"] == [("build", 0, 2, 25)] and o["built"] == [] and o["send"] == [], o
    assert refused_view(o, 2) and unspent(), o["view"]
    os.remove(state + ".frozen")
    # 2. the channel signer pinned nothing: its own mark is 0, so index 25 is outside its window, at every try
    for _ in range(3):
        o = tick(node, tool, f, state)
        assert o["signer_refused"] == [("build", 0, 1, 25)] and o["built"] == [] and o["send"] == [], o
        assert refused_view(o, 1) and unspent(), o["view"]
        mine(node, f)
    print(f"[{tag}] a wallet at receive mark 25: the restored signer refuses (reason 2), then the channel signer whose "
          f"own mark is 0 refuses the address at three tips in a row (reason 1); nothing built, nothing sent, the "
          f"screen shows the alert 'refused', and to_local's {BAL} sat stay unspent")
    # 3. a signer whose own mark covers the address (a payout pin at 10: indexes up to 30): signed and saved
    with open(state + ".signer_mark", "w") as m:
        m.write("10\n")
    o = tick(node, tool, f, state, kill="after_save")
    assert o["killed"] and len(o["built"]) == 1 and o["saved"] == [0] and o["signer_refused"] == [], o
    txid = o["built"][0]["txid"]
    # 4. that signer restarts and has lost its pin: the saved sweep cannot be signed again for the broadcast
    os.remove(state + ".signer_mark")
    o = tick(node, tool, f, state)
    assert o["signer_refused"] == [("send", 0, 1, 25)] and o["send"] == [] and o["built"] == [], o
    assert refused_view(o, 1) and unspent(), o["view"]
    # 5. with the pin back it is sent, confirms and is returned, to the wallet's index 25, to the sat
    with open(state + ".signer_mark", "w") as m:
        m.write("10\n")
    o = tick(node, tool, f, state)
    assert [x["txid"] for x in o["send"]] == [txid] and o["signer_refused"] == [], o
    assert o["view"][tl["i"]]["state"] == "sent", o["view"]
    mine(node, f, 3)
    o = tick(node, tool, f, state)
    assert len(o["returned"]) == 1 and o["view"][tl["i"]]["state"] == "returned", o
    amount, fee = check_sweep(node, f, txid, [tl], tag, dest=scripts[25])
    assert amount == BAL - 14 and fee == 14, (amount, fee)
    r = node.rpc("scantxoutset", "start", [f"raw({scripts[25]})"])
    assert sats(r["total_amount"]) == BAL - 14
    print(f"[{tag}] with a signer whose own mark covers index 25 the sweep is signed; after that signer lost its pin "
          f"the saved sweep is refused for the broadcast and shown refused; with the pin back it is sent: returned "
          f"{amount} sat (commitment at {c})")


def scenario_unreturned(node, tool, work, tag):
    f = build(node, tool, tag, False)
    state = os.path.join(work, tag + ".sweep")
    c = leave(node, f)
    tl = item_of(f, 1)
    mine(node, f, W - 1)
    o = tick(node, tool, f, state)
    assert len(o["built"]) == 1 and len(o["send"]) == 1, o
    txid = o["built"][0]["txid"]
    mine(node, f, 3)                                           # confirmed at C + 144, buried at C + 146
    o = tick(node, tool, f, state)
    assert len(o["returned"]) == 1 and int(o["returned"][0]["height"]) == c + W, o
    o = tick(node, tool, f, state)                             # still confirmed: nothing
    assert o["unreturned"] == [] and o["send"] == [] and o["view"][tl["i"]]["state"] == "returned", o
    # the block that confirmed the sweep is reorganised away, with the two above it
    node.rpc("invalidateblock", node.rpc("getblockhash", c + W))
    assert conf_height(node, txid) is None and node.rpc("getblockcount") == c + W - 1
    f["tolerate_in_mempool"] = True
    o = tick(node, tool, f, state)
    assert o["unreturned"] == [0] and [x["txid"] for x in o["send"]] == [txid] and o["built"] == [], o
    assert o["view"][tl["i"]]["state"] == "sent", o["view"]
    assert txid in node.rpc("getrawmempool")
    for _ in range(4):                                         # four blocks without it: sent again at each
        node.rpc("generateblock", f["addr"], [])
        o = tick(node, tool, f, state)
        assert o["unreturned"] == [] and [x["txid"] for x in o["send"]] == [txid], o
    node.rpc("generateblock", f["addr"], [txid])
    h = conf_height(node, txid)
    assert h == c + W + 4, (h, c)
    mine(node, f, 2)
    o = tick(node, tool, f, state)
    assert len(o["returned"]) == 1 and int(o["returned"][0]["height"]) == h, o
    v = o["view"][tl["i"]]
    assert v["state"] == "returned" and int(v["height"]) == h and v["txid"] == txid, v
    amount, fee = check_sweep(node, f, txid, [tl], tag)
    assert amount == BAL - 14 and wallet_holds(node, f) == BAL - 14
    print(f"[{tag}] returned at {c + W}; that block reorganised away: recorded saved again and sent again at "
          f"{c + W - 1} and the four tips after it; confirmed again at {h}, returned again: {amount} sat")


SCENARIOS = {"plain": scenario_plain, "reorg": scenario_reorg, "htlcs": scenario_htlcs, "batch": scenario_batch,
             "release": scenario_release, "spent": scenario_spent, "refee": scenario_refee, "refused": scenario_refused,
             "unreturned": scenario_unreturned}


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    names = sys.argv[3:] or list(SCENARIOS)
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    for name in names:
        node = Node(bindir, os.path.join(work, name))
        try:
            node.rpc("createwallet", WALLET)
            addr = node.rpc("getnewaddress", wallet=WALLET)
            mine_blocks(node.rpc, 101, addr)
            SCENARIOS[name](node, tool, work, name)
        finally:
            node.stop()
    print("PASS: the member's sweeps (X-9, X-10): to_local and each second stage swept after its own delay, never "
          "early, exact to the sat, across a restart at every save point and a reorganised commitment; " + ", ".join(names))
    return 0


if __name__ == "__main__":
    sys.exit(main())
