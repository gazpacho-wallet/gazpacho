"""The hostile-host suite's oracle (THREAT-MODEL-2 section 5.3; EX 11.1's
independent accounting).

It reads the regtest chain through bitcoind's RPC only, never the program's
logs or state: which transactions confirmed on the active chain since the
case began, which outpoints they spent, and what each script received, to the
satoshi. It shares no code with core/ or the program.
"""


def sat(btc):
    """BTC as bitcoind prints it, in satoshis (exact for 8 decimals)."""
    return int(round(float(btc) * 1e8))


class Oracle:
    def __init__(self, rt):
        self.rt = rt
        self.start = int(rt.cli("getblockcount"))

    def blocks(self):
        """Every block of the active chain above the start height, in order (verbosity 2)."""
        tip = int(self.rt.cli("getblockcount"))
        for h in range(self.start + 1, tip + 1):
            yield self.rt.cli("getblock", self.rt.cli("getblockhash", str(h)), "2")

    def ledger(self):
        """What the active chain holds since the start:
        confirmed  {txid: height}
        spends     {"txid:vout": spending txid}
        paid       {script hex: [(txid, vout, sat)]}"""
        confirmed, spends, paid = {}, {}, {}
        for b in self.blocks():
            for tx in b["tx"]:
                confirmed[tx["txid"]] = b["height"]
                for i in tx["vin"]:
                    if "txid" in i:
                        spends["%s:%d" % (i["txid"], i["vout"])] = tx["txid"]
                for o in tx["vout"]:
                    paid.setdefault(o["scriptPubKey"]["hex"], []).append((tx["txid"], o["n"], sat(o["value"])))
        return confirmed, spends, paid

    def mempool_spends(self):
        """{"txid:vout": spending txid} of the node's mempool."""
        out = {}
        for txid in self.rt.cli("getrawmempool"):
            try:
                tx = self.rt.cli("getrawtransaction", txid, "1")
            except RuntimeError:
                continue
            for i in tx["vin"]:
                if "txid" in i:
                    out["%s:%d" % (i["txid"], i["vout"])] = txid
        return out

    def unspent(self, outpoint):
        """The amount of an unspent confirmed output (mempool spends not counted as spent), or None."""
        txid, vout = outpoint.split(":")
        r = self.rt.cli("gettxout", txid, vout, "false")
        return sat(r["value"]) if r else None

    def in_chain(self, txid):
        """The confirmations of txid on the active chain (0: not confirmed, or unknown)."""
        try:
            return int(self.rt.cli("getrawtransaction", txid, "1").get("confirmations", 0))
        except RuntimeError:
            return 0

    def coin_ends(self, outpoint, script, amount):
        """A member's own coin: it is unspent on chain and in the mempool, still worth `amount`,
        and since the start the chain paid its script nothing else and spent nothing of it.
        Returns (ok, what) with what the oracle saw."""
        confirmed, spends, paid = self.ledger()
        got = self.unspent(outpoint)
        pool = self.mempool_spends().get(outpoint)
        others = [p for p in paid.get(script, []) if "%s:%d" % (p[0], p[1]) != outpoint]
        spent_of = [o for o in spends if o == outpoint]
        ok = got == amount and pool is None and not others and not spent_of
        return ok, "unspent=%s mempool-spender=%s other-payments=%s spent=%s" % (got, pool, others, spent_of)
