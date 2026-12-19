#!/usr/bin/env python3
"""The dry run's stand-in for the paying wallet (program_signet_dryrun, the funding faults of runbook 8).

    fund_stub.py ADDRESS SAT RPC_HOST:PORT COOKIE_FILE COUNT_FILE MODE [SECONDS]

Pays SAT to ADDRESS from the regtest node's "miner" wallet at 0.1 sat/vB, mines one block so that it
confirms, appends one line to COUNT_FILE (each run of the command, whether it pays or not), prints the
txid, then: MODE "ok" exits 0; "fail" exits 1 (it paid, then failed); "hang" sleeps SECONDS (it paid, then
never ends: the driver's --fund-timeout-s stops it). Regtest only: it refuses any other chain."""
import base64
import http.client
import json
import sys
import time


def rpc(host, port, cookie, method, *params, wallet=None):
    with open(cookie) as f:
        auth = base64.b64encode(f.read().strip().encode()).decode()
    c = http.client.HTTPConnection(host, port, timeout=60)
    c.request("POST", "/wallet/%s" % wallet if wallet else "/",
              json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}),
              {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
    r = json.loads(c.getresponse().read())
    c.close()
    if r.get("error"):
        raise SystemExit("fund_stub: %s: %s" % (method, r["error"]))
    return r["result"]


def main(argv):
    address, sat, hostport, cookie, count, mode = argv[:6]
    host, port = hostport.rsplit(":", 1)
    port = int(port)
    with open(count, "a") as f:
        f.write("%s %s %s\n" % (address, sat, mode))
    if rpc(host, port, cookie, "getblockchaininfo")["chain"] != "regtest":
        raise SystemExit("fund_stub: regtest only")
    # sendtoaddress address amount comment comment_to subtractfee replaceable conf_target estimate_mode
    # avoid_reuse fee_rate (sat/vB)
    txid = rpc(host, port, cookie, "sendtoaddress", address, "%.8f" % (int(sat) / 1e8), "", "", False, True,
               None, "unset", False, 0.1, wallet="miner")
    rpc(host, port, cookie, "generatetoaddress", 1, rpc(host, port, cookie, "getnewaddress", wallet="miner"))
    print("paid %s sat to %s: txid %s" % (sat, address, txid), flush=True)
    if mode == "fail":
        return 1
    if mode == "hang":
        time.sleep(int(argv[6]) if len(argv) > 6 else 3600)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
