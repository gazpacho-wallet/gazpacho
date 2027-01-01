"""Each party's own wallet in the stage 1 run: what its words give, what its API says, and whether its coins can be spent.

Test side only, standard library only. The chain says an output exists; only its owner can say it is its own. Three
questions, asked apart, because the answers come from three places:
  - the words (tools/keys_ref.py, the keys reference, no code of the program): whether a script is one this wallet's
    words give, at m/86'/1'/0'/0/j, or /1/j for a host's change;
  - the running program, over its local API as its page asks (GET /wallet): the total, and the coins;
  - Bitcoin Core, given the words' account key and nothing else: whether the coin can be spent, mined and confirmed.
Every party of the run has words of its own, BIP 39's test phrases: no script here belongs to two of them.
"""
import functools
import hashlib
import http.client
import json
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import channel_ref  # noqa: E402
import keys_ref as KR  # noqa: E402
from gzp_harness import TEST_PASSPHRASE  # noqa: E402
from lobby import free_port  # noqa: E402
from slice1 import ChainWorld  # noqa: E402

KR.mul = lambda k, pt=KR.G: channel_ref.pmul(pt, k)      # the other reference's multiplication: the same points, sooner
LOOK = 40                       # indexes looked at on each chain: a run takes a handful
B58 = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"


def _phrase(eight, last):
    return " ".join((eight.split() * 3)[:23] + [last])


# who: (256 bits of entropy, the phrase they are)
WORDS = {"host": ("80" * 32, _phrase("letter advice cage absurd amount doctor acoustic avoid", "bless")),
         "m1": ("00" * 32, KR.ART), "m2": ("ff" * 32, KR.VOTE),
         "m3": ("7f" * 32, _phrase("legal winner thank year wave sausage worth useful", "title"))}


def entropy(who):
    return ("--test-entropy-hex", WORDS[who][0])


@functools.lru_cache(maxsize=None)
def scripts(who, change=0):
    """The script, hex, at index 0, 1 and on that the party's words give on regtest."""
    seed = KR.bip39_seed(WORDS[who][1])
    return tuple(KR.bip86(seed, "regtest", change, j)[2].hex() for j in range(LOOK))


def descriptor(who):
    """tr() over the party's receive chain, from its words, for Bitcoin Core."""
    k, c = KR.master(KR.bip39_seed(WORDS[who][1]))[:2]
    k = k if isinstance(k, bytes) else k.to_bytes(32, "big")
    raw = bytes.fromhex("04358394") + bytes(9) + c + b"\0" + k
    raw += hashlib.sha256(hashlib.sha256(raw).digest()).digest()[:4]
    n, out = int.from_bytes(raw, "big"), ""
    while n:
        n, r = divmod(n, 58)
        out = B58[r] + out
    return "tr(%s/86h/1h/0h/0/*)" % out


class World(ChainWorld):
    """slice1.ChainWorld with every program's local API open, at a port of its own at each start (a port just left can
    stay taken for a minute), and the host's wallet made from its words above."""

    def __init__(self, *a):
        super().__init__(*a)
        self.ports = {}

    def args(self, who, role):
        a = super().args(who, role)
        i = a.index("--no-interface")
        self.ports[who] = free_port()
        return a[:i] + ["--interface-port", str(self.ports[who])] + a[i + 1:] + (list(entropy("host")) if role == "host" else [])


class Api:
    """One program's local API, signed in with the tests' passphrase as its own page does."""

    def __init__(self, port):
        self.port, self.session = port, None
        end = time.time() + 60
        while time.time() < end:
            try:
                s, j = self.call("POST", "/session", {"passphrase": TEST_PASSPHRASE})
            except OSError:
                s, j = None, None
            if s == 200:
                self.session = j["session"]
                return
            time.sleep((j or {}).get("params", {}).get("retry_after_s", 0.3) + 0.1)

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

    def wallet(self):
        """(total in satoshis, {(txid, vout): amount}) as GET /wallet says, or (None, {})."""
        s, j = self.call("GET", "/wallet")
        if s != 200 or not isinstance(j, dict):
            return None, {}
        return j["free_sat"] + j["set_aside_sat"] + j["unconfirmed_sat"], {(c["txid"], c["vout"]): c["amount_sat"] for c in j["coins"]}


def shows(port, coins, timeout=60):
    """Until the wallet behind `port` lists exactly `coins`, {(txid, vout): sat}, and their sum: (it does, what it says)."""
    api, end, said = Api(port), time.time() + timeout, None
    while api.session:
        said = api.wallet()
        if said == (sum(coins.values()), coins) or time.time() > end:
            break
        time.sleep(0.5)
    return said == (sum(coins.values()), coins), said


def spend(rt, who, coin, label):
    """The coin (txid, vout) spent by Bitcoin Core from the party's words alone, mined and confirmed: (done, why not)."""
    name = "words-%s-%s" % (who, label)
    try:
        d = descriptor(who)
        rt.cli("-named", "createwallet", "wallet_name=" + name, "blank=true")
        imp = [{"desc": "%s#%s" % (d, rt.cli("getdescriptorinfo", d)["checksum"]), "timestamp": 0, "range": [0, LOOK - 1]}]
        got = rt.cli("-rpcwallet=" + name, "importdescriptors", json.dumps(imp))
        if not got[0]["success"]:
            return False, str(got)
        sent = rt.cli("-rpcwallet=" + name, "-named", "sendall", "recipients=" + json.dumps([rt.miner]), "fee_rate=1",
                      "inputs=" + json.dumps([{"txid": coin[0], "vout": coin[1]}]))
        rt.mine(1)
        n = rt.cli("-rpcwallet=" + name, "gettransaction", sent["txid"])["confirmations"]
        return n >= 1, "confirmations %s" % n
    except (RuntimeError, KeyError, TypeError) as e:
        return False, str(e)[-300:]
