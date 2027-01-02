"""Each party's own words and wallet in the stage 1 run: what the words give, what its API says, whether its coins can be spent.

Test side only, standard library only. The chain says an output exists; only its owner can say it is its own. Three
questions, asked apart, because the answers come from three places:
  - the words (tools/keys_ref.py, the keys reference, no code of the program): whether a script is one this wallet's
    words give, at m/86'/1'/0'/0/j, or /1/j for a host's change;
  - the running program, over its local API as its page asks (GET /wallet): the total, and the coins;
  - Bitcoin Core, given the words' account key and nothing else: whether the coin can be spent, mined and confirmed.
Every party of the run has words of its own, BIP 39's test phrases: no script here belongs to two of them.

Words is the run's baseline of keys: every key a channel may have, derived here from the phrases the test itself made
(docs/notes/keys.md 12.1, spec/channel.md CN-2 and 3.1), so that no program under test can choose what its own keys are
compared with.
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
IDLE_LOCK = "wallet_lock_after_idle_s"     # the setting of a wallet's own idle lock (local-api.md 4.10 IL-2)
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
def _seed(who):
    return KR.bip39_seed(WORDS[who][1])


@functools.lru_cache(maxsize=None)
def secret(who, net, *tail):
    """The secret at m/254315617'/net'/tail', every step hardened (keys.md 12.1)."""
    return KR.derive(_seed(who), [x | KR.HARD for x in (KR.PURPOSE, KR.NET_LEVEL[net]) + tail])


@functools.lru_cache(maxsize=None)
def public(who, net, *tail):
    return KR.ser33(KR.mul(secret(who, net, *tail)))


LOOK_C, LOOK_F = 64, 8          # channel indexes, and factory keys, looked at: a run has one factory and a few attempts
EPOCH = 0                       # of a wallet never restored, as every one here


@functools.lru_cache(maxsize=None)
def channel_keys(who, net, c):
    """{name: key, hex}: every key of one's own in a channel of index c."""
    own, rev, names = (6, 7, ("delayed", "htlc", "anchor", "payment")) if who == "host" else (4, 5, ("delayed", "htlc", "anchor"))
    out = {k: public(who, net, own, EPOCH, c, i).hex() for i, k in enumerate(names)}
    return dict(out, revocation=public(who, net, rev, EPOCH, c).hex())


def member_point(who, net, c, txid, vout, n):
    """A member's per-commitment point n of the channel at (txid, in a transaction's own byte order, vout): keys.md 12.3."""
    s3 = secret(who, net, 4, EPOCH, c, 3).to_bytes(32, "big")
    seed = KR.tagged("gazpacho/chan-pcs", s3 + txid + vout.to_bytes(4, "little"))
    return KR.ser33(KR.mul(int.from_bytes(channel_ref.shachain(seed, (1 << 48) - 1 - n), "big")))


@functools.lru_cache(maxsize=None)
def channel_scripts(who, net):
    """{script, hex: (the host's factory index, the member's)}: what a channel output of this member can be (CN-2)."""
    return {channel_ref.bip86_script(KR.ser33(channel_ref.keyagg([public("host", net, 2, EPOCH, i), public(who, net, 0, EPOCH, j)]))).hex():
            (i, j) for i in range(LOOK_F) for j in range(LOOK_F)}


class Words:
    """What a channel of the run may hold, said by the words alone."""

    def __init__(self, net="regtest"):
        self.net, self.script = net, {}

    def host_key(self):
        """The host's own key, which the terms name and every member connects to."""
        return KR.ser33(KR.mul(KR.host(_seed("host"), self.net)[1])).hex()

    def index(self, who, got):
        """(the channel index whose keys `got`, {name: hex}, are, or are most of; the names that are not that index's)."""
        best = None, sorted(channel_keys(who, self.net, 1))
        for c in range(1, LOOK_C + 1):
            want = channel_keys(who, self.net, c)
            wrong = sorted(k for k in want if want[k] != got.get(k))
            if len(wrong) < len(best[1]):
                best = c, wrong
            if not wrong:
                break
        return best

    def pays(self, n, c, key):
        """Whether `key`, hex, is one the host's commitment may pay member n at: a receive key of its wallet (CH-16)."""
        return channel_ref.bip86_script(bytes.fromhex(key)).hex() in scripts(n)

    def payout(self, n, script):
        return script in scripts(n)

    def node(self, n, key):
        """Whether `key` is a node key of member n: what its invoices name as the payee."""
        return key in {public(n, self.net, 4, EPOCH, c, 4).hex() for c in range(1, LOOK_C + 1)}

    def indexes(self, n, keys):
        """{party: its index()} of n's channel, `keys` as own_commit.keys gives them."""
        return {who: self.index(who, {k.split(".")[1]: v for k, v in keys.items() if k.startswith(side + ".")})
                for who, side in (("host", "host"), (n, "member"))}

    def strangers(self, n, o, sat):
        """What in the commitment `o` (own_commit.Own) of n's channel of `sat` is not by the words, as names."""
        at = self.indexes(n, o.keys)
        out = ["%s key %s" % ("the host's" if who == "host" else "the member's", k) for who, (_, wrong) in at.items() for k in wrong]
        c = at[n][0]
        if not self.pays(n, c, o.keys["member.K"]):
            out.append("the member's key K, which the host's commitment pays")
        if o.side == 1 and (c is None or o.point != member_point(n, self.net, c, o.outpoint[0], o.outpoint[1], o.n).hex()):
            out.append("the member's per-commitment point %d" % o.n)
        if o.side == 0 and (not o.secret or KR.ser33(KR.mul(int.from_bytes(o.secret, "big"))).hex() != o.point):
            out.append("the host's per-commitment point %d, whose secret its journal does not hold" % o.n)
        if o.tx is not None and not self.signed(n, o, sat):
            out.append("the signature: it is by none of the channel keys the host's and the member's words give")
        return out

    def signed(self, n, o, sat):
        """Whether `o`'s signature is by n's channel key (CN-2); the first that fits stays n's: script[n]."""
        for s in [self.script[n]] if n in self.script else channel_scripts(n, self.net):
            if o.signed_for(s, sat):
                self.script[n] = s
                return True
        return False


@functools.lru_cache(maxsize=None)
def scripts(who, change=0):
    """The script, hex, at index 0, 1 and on that the party's words give on regtest."""
    seed = _seed(who)
    return tuple(KR.bip86(seed, "regtest", change, j)[2].hex() for j in range(LOOK))


def descriptor(who):
    """tr() over the party's receive chain, from its words, for Bitcoin Core."""
    k, c = KR.master(_seed(who))[:2]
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
        """(GET /wallet's answer, GET /status's), None for one that is no answer."""
        return tuple(j if s == 200 and isinstance(j, dict) else None for s, j in (self.call("GET", p) for p in ("/wallet", "/status")))

    def address(self):
        """(status, code) of POST /wallet/address: a member's is refused, 501 not_in_this_release (local-api.md 18)."""
        s, j = self.call("POST", "/wallet/address", {})
        return s, (j or {}).get("code")


def lock_after(port):
    """After how many idle seconds the wallet behind `port` locks itself: None for never, False when it does not say."""
    api = Api(port)
    s, j = api.call("GET", "/settings/application") if api.session else (None, None)
    return j.get(IDLE_LOCK, False) if s == 200 and isinstance(j, dict) else False


def no_idle_lock(port):
    """The wallet behind `port` told never to lock itself, as its owner would: signed in just now, the new value said twice
    (local-api.md 4.10 IL-2). Only a test network takes it. It is saved: a later start keeps it. (It is so, what it said)."""
    api = Api(port)
    said = api.call("PATCH", "/settings/application", {IDLE_LOCK: None, "confirm_" + IDLE_LOCK: None}) if api.session else "no sign-in"
    return said == (200, {IDLE_LOCK: None}) and lock_after(port) is None, said


def says(wallet, status, coins, member):
    """Whether these answers show exactly `coins`, {(txid, vout): sat}, and their sum.

    A host's: that list, and free, set aside and unconfirmed together the sum. A member's (local-api.md 18, "A member's own
    wallet", branch member-wallet-shown): the wallet says by name that it has read its coins (state complete), all of it is
    free and nothing stands beside it, and the status says the same. `not_open`, `scanning`, a figure that is null and a 0
    with no state, which is what a member's program answers before that branch, are all no."""
    total = sum(coins.values())
    figures = [(wallet or {}).get(k) for k in ("free_sat", "set_aside_sat", "unconfirmed_sat")]
    if any(type(v) is not int for v in figures) or wallet.get("state", "complete") != "complete":
        return False
    if {(c["txid"], c["vout"]): c["amount_sat"] for c in wallet["coins"]} != coins or sum(figures) != total:
        return False
    st = status or {}
    return not member or ("state" in wallet and figures == [total, 0, 0] and (st.get("coins") or {}).get("state") == "complete" and
                          (st.get("money") or {}).get("on_chain_free_sat") == total)


def shows(port, coins, timeout=60, member=False):
    """Until the wallet behind `port` says() exactly `coins`: (it does, what it says)."""
    api, end, ok, said = Api(port), time.time() + timeout, False, None
    while api.session and not ok:
        said = api.wallet()
        ok = says(*said, coins, member)
        if time.time() > end:
            break
        time.sleep(0 if ok else 0.5)
    return ok, {k: v for k, v in (said[0] or {}).items() if k != "set_aside_for"} if said else None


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
