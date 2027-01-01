#!/usr/bin/env python3
"""program_member_wallet_regtest (spec/local-api.md 11.2, 18): what a member's own program shows of its own wallet, on a
real Bitcoin Core regtest node and real programs.

    python3 -I member_wallet_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

  1. Before its payout wallet is open: m1 already owns a coin, and its API says not_open, with no figure: never 0.
  2. Its design-2 round opens the wallet: the API shows that coin and the sum. The calls the spec gives a host alone
     (an address, a refresh) still answer 501, and nothing in the program can spend the coin.
  3. A coin paid to the seat's payout script, as the end date pays it, shows beside the first at the next block.
  4. m1 killed and started again: both coins show, with nothing asked and no index taken.
  5. A reorganisation takes the payout's block back: the coin leaves the list and stands as unconfirmed; mined again it
     is back; taken back once more and its input spent elsewhere, it is in neither, and the sum is the first coin's.
The host funds nothing here (program_d2_open_regtest 3): the payout is paid by the test, to the script the seat saved.
Exits 77 (skipped) without bitcoind. Test builds only: a release opens no member's wallet."""
import http.client
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d2_ready_regtest as D  # noqa: E402
from gzp_harness import TEST_PASSPHRASE, kill_all  # noqa: E402
from lobby import conditions, free_port, started  # noqa: E402
from slice1 import FUNDED_SAT, ChainWorld, Regtest, Terms, has  # noqa: E402

check = D.check
OWN_SAT, PAYOUT_SAT = 6619, 99000
FIGURES = ("free_sat", "unconfirmed_sat", "set_aside_sat", "waiting_sat", "as_of_height")


class World(ChainWorld):
    """ChainWorld with m1's local API open, at a port of its own at each start."""
    port_m1 = None

    def args(self, who, role):
        a = super().args(who, role)
        if who != "m1":
            return a
        self.port_m1 = free_port()
        i = a.index("--no-interface")
        return a[:i] + ["--interface-port", str(self.port_m1)] + a[i + 1:]


class Api:
    """m1's local API, signed in as its own page does."""

    def __init__(self, port):
        self.port, self.session, end = port, None, time.time() + 60
        while not self.session and time.time() < end:
            try:
                s, j = self.call("POST", "/session", {"passphrase": TEST_PASSPHRASE})
            except OSError:
                s, j = None, None
            if s == 200:
                self.session = j["session"]
            else:
                time.sleep(((j or {}).get("params") or {}).get("retry_after_s", 0.3) + 0.1)

    def call(self, method, path, body=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=60)
        h = {"Origin": "http://127.0.0.1:%d" % self.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
             "Sec-Fetch-Dest": "empty", "Content-Type": "application/json"}
        if self.session:
            h["X-Gazpacho-Session"] = self.session
        try:
            c.request(method, "/api/v1" + path, body=None if body is None else json.dumps(body), headers=h)
            r = c.getresponse()
            raw = r.read()
            return r.status, json.loads(raw) if raw else None
        finally:
            c.close()

    def shows(self, coins, unconfirmed=0, timeout=60):
        """Until GET /wallet lists exactly `coins`, {(txid, vout): sat}, their sum free and `unconfirmed` beside it, and the
        status says the same of the money: (it does, the last answer). An answer that gives a figure while the wallet does
        not know, or none when it does, ends the wait as a failure."""
        end = time.time() + timeout
        while True:
            s, w = self.call("GET", "/wallet")
            known = s == 200 and w.get("state") in ("complete", "incomplete")
            if s != 200 or (w.get("state") == "not_open" and any(w[k] is not None for k in FIGURES)) or \
                    (known and any(w[k] is None for k in FIGURES)):
                return False, w
            got = {(c["txid"], c["vout"]): c["amount_sat"] for c in w["coins"]}
            if known and got == coins and w["free_sat"] == sum(coins.values()) and w["unconfirmed_sat"] == unconfirmed and \
                    w["set_aside_sat"] == w["waiting_sat"] == 0 and all(c["confirmations"] >= 1 and c["held_for"] is None for c in w["coins"]):
                _, st = self.call("GET", "/status")
                if st["money"]["on_chain_free_sat"] == w["free_sat"] and (st["coins"] or {}).get("state") == "complete":
                    return True, w
            if time.time() > end:
                return False, w
            time.sleep(0.5)


def pay(rt, addr, sat):
    """(txid, vout) of a coin of `sat` paid to addr, mined."""
    txid = rt.pay(addr, sat)
    outs = rt.cli("getrawtransaction", txid, "1")["vout"]
    return txid, next(o["n"] for o in outs if o["scriptPubKey"].get("address") == addr)


def spent_elsewhere(rt, txid):
    """A signed transaction that spends the first input of `txid` back to the miner."""
    i = rt.cli("getrawtransaction", txid, "1")["vin"][0]
    prev = rt.cli("getrawtransaction", i["txid"], "1")["vout"][i["vout"]]
    raw = rt.cli("createrawtransaction", json.dumps([{"txid": i["txid"], "vout": i["vout"]}]),
                 json.dumps([{rt.miner: "%.8f" % (float(prev["value"]) - 0.0001)}]))
    spent = [{"txid": i["txid"], "vout": i["vout"], "scriptPubKey": prev["scriptPubKey"]["hex"], "amount": prev["value"]}]
    signed = rt.cli("-rpcwallet=miner", "signrawtransactionwithwallet", raw, json.dumps(spent))
    check(signed["complete"], "the miner signs another spend of the payout's input")
    return signed["hex"]


def run(exe, work, rt):
    w = World(exe, work, "mw", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        rt.pay(addr, FUNDED_SAT)
        h = w.host(*tick)
        check(started(h) and h.wait_for(r"wallet-coins count=1 ", timeout=30) is not None, "the host starts and finds its coin")
        t = D.design2(Terms(w.hkey, 900))
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "a design-2 lobby opens")
        ms = {n: D.member(w, n, tick) for n in ("m1", "m2", "m3")}
        m1 = ms["m1"]
        if not check(all(started(m) for m in ms.values()), "three members start"):
            return

        name = "1 not open"
        own = m1.wait_for(r"first-address=(bcrt1[a-z0-9]+)", timeout=30).group(1)
        mine = pay(rt, own, OWN_SAT)
        api = Api(w.port_m1)
        s, j = api.call("GET", "/wallet")
        check(s == 200 and not has(m1, r"member-payout-wallet") and j.get("state") == "not_open" and j["coins"] == [] and
              all(j[k] is None for k in FIGURES), "%s: m1 owns %d sat; its wallet says not_open and no figure (%s)" % (name, OWN_SAT, j))
        s, j = api.call("GET", "/status")
        check(s == 200 and j["coins"] is None and j["money"]["on_chain_free_sat"] is None, "%s: nor does its status" % name)

        name = "2 open"
        for m in ms.values():
            w.join(m, t, conditions(max_tree_feerate=5000))
        check(m1.wait_for(r"member-payout-wallet opened", timeout=120) is not None, "%s: the seat's payout index opens it" % name)
        ok, said = api.shows({mine: OWN_SAT})
        check(ok, "%s: it shows the coin m1 had all along (%s)" % (name, said))
        idx = m1.wait_for(r"payout-index-take index=(\d+)", timeout=60)
        check(all(m.wait_for(r"chan-open-stored channel=", timeout=240) is not None for m in ms.values()),
              "%s: every member's channel is stored" % name)
        check(h.wait_for(r"lobby scope=%s role=host state=7" % t.tag, timeout=120) is not None, "%s: the host funds nothing" % name)
        for path in ("/wallet/address", "/wallet/refresh"):
            s, j = api.call("POST", path, {})
            check(s == 501 and j["code"] == "not_in_this_release", "%s: POST %s is still a host's alone (%s)" % (name, path, s))
        check(m1.count(r"payout-index-take index=") == 1 and not has(m1, r"wallet-address|wallet-coins rescan why=asked"),
              "%s: no index taken and no read asked by them" % name)

        name = "3 paid"
        script = D.KR.bip86(D.KR.bip39_seed(D.WORDS["m1"][1]), "regtest", 0, int(idx.group(1)))[2].hex()
        payout = pay(rt, rt.cli("decodescript", script)["address"], PAYOUT_SAT)
        both = {mine: OWN_SAT, payout: PAYOUT_SAT}
        ok, said = api.shows(both)
        check(ok, "%s: the payout shows beside the first coin (%s)" % (name, said))

        name = "4 restart"
        m1.p.kill()
        m1.exit_code(timeout=10)
        m1 = D.member(w, "m1", tick)
        check(started(m1), "%s: m1 starts again" % name)
        api = Api(w.port_m1)
        ok, said = api.shows(both)
        check(ok and not has(m1, r"payout-index-take"), "%s: both coins show, no index taken (%s)" % (name, said))

        name = "5 reorg"
        block = rt.cli("getrawtransaction", payout[0], "1")["blockhash"]
        double = spent_elsewhere(rt, payout[0])
        rt.cli("invalidateblock", block)
        ok, said = api.shows({mine: OWN_SAT}, unconfirmed=PAYOUT_SAT)
        check(ok, "%s: its block gone, the payout is unconfirmed and no longer a coin (%s)" % (name, said))
        again = rt.mine(1)[0]
        ok, said = api.shows(both)
        check(ok, "%s: mined again, it is back (%s)" % (name, said))
        rt.cli("invalidateblock", again)
        rt.cli("generateblock", rt.miner, json.dumps([double]))
        rt.mine(1)
        ok, said = api.shows({mine: OWN_SAT})
        check(ok, "%s: its input spent elsewhere, it is gone, and the first coin stays (%s)" % (name, said))
        w.stop()
        w.clean("every process")
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = Regtest(bindir, work)
    try:
        run(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_member_wallet_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
