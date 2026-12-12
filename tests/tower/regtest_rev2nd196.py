"""rev2nd196 F3 (the second review of #196, kept as the fix's regtest): a state blob the tower acknowledges
after its trigger T has already confirmed is never armed while the tower
runs; the same tower arms it after a restart (the start's rescan).

Usage: regtest_rev2nd196.py TOWER CLIENT WORK (as regtest_tower.py)."""
import os
import sys
import hashlib
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import regtest_tower as rt  # noqa: E402  (reads sys.argv at import)
from regtest_kit import Coins, Net, Node, core_bins, ser_tx  # noqa: E402


def run(node):
    net = Net([node])
    net.mine(101)
    coins = Coins(net)
    coins.split(4, 200000)
    payout = node.script_of(node.address("member"))
    tip = node.tip

    wt = rt.Tower(node, "late", listen=True)
    wt.start()
    R = os.urandom(32)
    H = hashlib.sha256(R).digest()
    txid, vout, value, spk = coins.take()
    outs = [(100000, rt.p2wsh(rt.s_local(H)))]
    raw = bytes.fromhex(coins.sign(ser_tx(2, [(txid, vout, 0xFFFFFFFD)], outs + [(value - 100000 - 1000, spk)])))
    T = rt.txid_of(raw)
    p_local = rt.seg_tx(2, [(T, 0, 0xFFFFFFFD, [R, b"\x01", rt.s_local(H)])], [(100000 - 300, payout)])
    pt_path = os.path.join(rt.WORK, "late-pt")
    with open(pt_path, "wb") as f:
        f.write(rt.plaintext([(0, T, 0, [p_local])]))
    # the host publishes the just-revoked state at once; it confirms before the member's upload lands
    time.sleep(5)                      # the tower has finished its start's rescan and follows the tip
    node.rpc("sendrawtransaction", raw.hex())
    net.mine(1)
    time.sleep(3)                      # the tower has read the block holding T
    wm = rt.WireMember(wt)
    out = wm.w("store", T, pt_path, tip() + 5000)
    rt.check(out.startswith("reason=0 signature=ok"), "late store: acknowledged (%s)" % out)
    # the member goes offline; blocks pass, the host's to_local delay (D = 20) runs down
    pid = rt.txid_of(p_local)
    for _ in range(5):
        net.mine(1)
        time.sleep(2)
    sent_live = node.in_mempool(pid) or rt.height_of(node, pid)
    rt.check(sent_live, "late store: the tower answers T that confirmed before the store (it acknowledged the blob)")
    net.mine(1)
    tx, _ = rt.spender_of(node, T, 0, tip() - 8)
    got = tx and [(round(o["value"] * 1e8), o["scriptPubKey"]["hex"]) for o in tx["vout"]]
    rt.check(tx is not None and tx["txid"] == pid and got == [(100000 - 300, payout)],
             "late store: the penalty pays the member's payout script exactly %d sat" % (100000 - 300))

    # the same with T in the mempool, not yet in a block, when the blob is stored
    R2 = os.urandom(32)
    H2 = hashlib.sha256(R2).digest()
    txid, vout, value, spk = coins.take()
    raw2 = bytes.fromhex(coins.sign(ser_tx(2, [(txid, vout, 0xFFFFFFFD)],
                                           [(80000, rt.p2wsh(rt.s_local(H2))), (value - 80000 - 1000, spk)])))
    T2 = rt.txid_of(raw2)
    p2 = rt.seg_tx(2, [(T2, 0, 0xFFFFFFFD, [R2, b"\x01", rt.s_local(H2)])], [(80000 - 280, payout)])
    pt2 = os.path.join(rt.WORK, "late-pt2")
    with open(pt2, "wb") as f:
        f.write(rt.plaintext([(0, T2, 0, [p2])]))
    node.rpc("sendrawtransaction", raw2.hex())
    time.sleep(3)                      # the tower has seen T2 in the mempool
    out = wm.w("store", T2, pt2, tip() + 5000)
    rt.check(out.startswith("reason=0 signature=ok"), "late store (mempool): acknowledged (%s)" % out)
    rt.wait(lambda: node.in_mempool(rt.txid_of(p2)), "late store (mempool): the penalty joins T2 in the mempool")
    net.mine(1)
    tx, _ = rt.spender_of(node, T2, 0, tip())
    got = tx and [(round(o["value"] * 1e8), o["scriptPubKey"]["hex"]) for o in tx["vout"]]
    rt.check(tx is not None and got == [(80000 - 280, payout)],
             "late store (mempool): the penalty confirms with T2 and pays exactly %d sat" % (80000 - 280))
    # the same tower after a restart: the rescan finds T and arms the blob
    wt.stop()
    wt.start()
    deadline = time.time() + 60
    while time.time() < deadline and not (node.in_mempool(pid) or rt.height_of(node, pid)):
        time.sleep(0.5)
    print("info: after a restart the same tower %s the penalty" %
          ("sends" if (node.in_mempool(pid) or rt.height_of(node, pid)) else "does NOT send"))
    wt.stop()
    if rt.FAILS:
        print("%d failure(s)" % len(rt.FAILS))
        return 1
    print("regtest_rev2nd196: ok")
    return 0


rt.run = run
if __name__ == "__main__":
    sys.exit(rt.main())
