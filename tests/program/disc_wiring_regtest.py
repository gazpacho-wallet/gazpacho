#!/usr/bin/env python3
"""hostile_disc_wiring (spec/discovery.md design C: 3, 6.1, 6.3 to
6.5, 14 DQ2; local-api.md 21.1): discovery in the running program, every
party a separate gazpacho-test process over the real transport, the chain a
real Bitcoin Core regtest node behind the Esplora look-alike.

    python3 -I disc_wiring_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Exits 77 (skipped) without bitcoind. Test builds only: the host's listing,
withdrawal and index signatures come through the test program's hook
(GZP_DISC_SIG_INPUT, program/disc.h): the host writes each digest
("disc-sig-wanted") and this test signs it with the host's key, derived
here from the host's test words (tools/keys_ref.py), and hands it back
("disc-sig"); the host's seal verifies it. The release program has no such
hook: it answers "listing signing is not enabled" (D-disc1-1).

  1. An honest host H lists a lobby. Member m1 polls H as a host of the
     built-in list (--test-disc-builtin), member m2 as a host the person
     added (--disc-host). Each member's GET /api/v1/lobbies shows the lobby
     once verified, with the terms H signed (target, minimum, channel_sat,
     deadline), "verified": true, and where it came from.
  2. Five lying hosts, each polled by m1 from the built-in list: a listing
     whose signature does not verify (badsig), one already expired at the
     tip (expired), one backed by a coin that is spent (anchor: a real
     regtest coin, its anchor signed by the coin's key, then spent), an
     answer over the size limit (oversize), and a flood of unasked answers
     (flood). m1 drops each for its reason (the reader's code in m1's
     output), never shows any of their lobbies, and still shows H's.
  3. H cancels its lobby: its withdrawal is signed and served; m2's person
     asks H again (POST /api/v1/discovery/query) and the lobby is gone from
     m2's list. (m1 polls H once an hour at most, DQ2: it learns the
     withdrawal at its next poll or at the listing's expiry.)
Every process is checked for no node-error, repair or fatal line.
"""
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
from gzp_harness import Proc, free_port, passphrase_file  # noqa: E402
import channel_ref as CR  # noqa: E402
import keys_ref as KR  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import CANCEL, cmd, parse_tlv, started  # noqa: E402
from recover_api import Api  # noqa: E402

_check = slice1.check


def check(cond, what, extra=None):
    """slice1's check, with what was seen printed when it fails."""
    r = _check(bool(cond), what)
    if not cond and extra is not None:
        print("     " + repr(extra)[:600])
    return r


LIES = ("badsig", "expired", "anchor", "oversize", "flood")


def disc_errors():
    """The reader's codes, by name, from gazpacho/listing.h (gz_disc_err_t, GZ_DISC_OK = 0)."""
    src = open(os.path.join(HERE, "..", "..", "core", "discovery", "include", "gazpacho", "listing.h")).read()
    body = src[src.index("GZ_DISC_OK"):src.index("} gz_disc_err_t;")]
    names = re.findall(r"\b(GZ_DISC_(?:OK|E_[A-Z_]+))\b", body)
    out, seen = {}, set()
    for n in names:
        if n not in seen:
            seen.add(n)
            out[n] = len(out)
    return out


ERR = disc_errors()


def wordlist():
    text = open(os.path.join(HERE, "..", "..", "web", "js", "bip39.js"), encoding="utf-8").read()
    words = " ".join(re.findall(r'"([a-z ]+)"', text)).split()
    return words[words.index("abandon"):][:2048]


def phrase_of(entropy):
    wl = wordlist()
    bits = int.from_bytes(entropy, "big") << 8 | hashlib.sha256(entropy).digest()[0]
    return " ".join(wl[(bits >> (11 * (23 - i))) & 2047] for i in range(24))


def host_secret(entropy):
    """The host's long-term key from its test words (keys.md: m/254315617'/net'/1'/k')."""
    return KR.host(KR.bip39_seed(phrase_of(entropy)), "regtest")[1]


def pub_hex(sk):
    return KR.ser33(KR.mul(sk)).hex()


class Signer(threading.Thread):
    """Answers a host's disc-sig-wanted lines with the host key's BIP 340 signature."""

    def __init__(self, proc, sk):
        super().__init__(daemon=True)
        self.p, self.sk, self.done, self.stop_ = proc, sk, 0, False

    def run(self):
        at = 0
        rx = re.compile(r"disc-sig-wanted what=\w+ digest=([0-9a-f]{64})")
        while not self.stop_ and self.p.p.poll() is None:
            n = self.p.mark()
            for i in range(at, n):
                m = rx.search(self.p.lines[i])
                if m:
                    d = bytes.fromhex(m.group(1))
                    s = CR.schnorr_sign(d, self.sk, os.urandom(32))
                    try:
                        self.p.send("disc-sig %s %s" % (d.hex(), s.hex()))
                    except (BrokenPipeError, ValueError):
                        return
                    self.done += 1
            at = n
            time.sleep(0.05)


class World(slice1.ChainWorld):
    """Hosts with known words; members with their interface on."""

    def __init__(self, exe, work, name, rt):
        super().__init__(exe, work, name, rt)
        self.api_ports = {}

    def args(self, who, role):
        a = super().args(who, role)
        if who in self.api_ports:
            a[a.index("--no-interface")] = "--interface-port"
            a.insert(a.index("--interface-port") + 1, str(self.api_ports[who]))
        return a

    def other_host(self, who, port, entropy, *extra):
        """A second host process on its own port and folder."""
        a = self.args(who, "host")
        a[a.index("--listen") + 1] = "127.0.0.1:%d" % port
        p = Proc(who, a + ["--test-entropy-hex", entropy.hex()] + list(extra), self.logs, stdin=True)
        self.procs.append(p)
        return p


def js(v):
    return json.loads(v) if isinstance(v, str) else v


def fund(w, rt, args):
    """A host folder made with these arguments, its first receive address read
    (--check-chain) and paid from a real regtest coin, before it runs."""
    a = list(args) + ["--check-chain", "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    m = re.search(r"first-address=(bcrt1[a-z0-9]+)", r.stdout + r.stderr)
    if m:
        rt.pay(m.group(1), slice1.FUNDED_SAT)
    return m is not None


def lobby_items(api):
    st, j = api.call("GET", "/lobbies")
    return st, [x for x in ((j or {}).get("items") or []) if x.get("source") == "listing"]


def wait_items(api, cond, timeout=60):
    end, items = time.time() + timeout, []
    while time.time() < end:
        st, items = lobby_items(api)
        if st == 200 and cond(items):
            return items
        time.sleep(0.5)
    return items


def p2tr_coin(rt, sk):
    """A real regtest coin paying the BIP 86 output of sk, in a wallet that can spend it;
    (outpoint 36 bytes as messages.md 1, output key x, tweaked secret)."""
    pt = KR.mul(sk)
    xp = pt[0].to_bytes(32, "big")
    d = sk if pt[1] % 2 == 0 else CR.N - sk
    t = int.from_bytes(KR.tagged("TapTweak", xp), "big")
    q = (d + t) % CR.N
    xq = KR.mul(q)[0].to_bytes(32, "big")
    # WIF (regtest), compressed
    raw = b"\xef" + sk.to_bytes(32, "big") + b"\x01"
    chk = hashlib.sha256(hashlib.sha256(raw).digest()).digest()[:4]
    alphabet = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"
    n, wif = int.from_bytes(raw + chk, "big"), ""
    while n:
        n, r = divmod(n, 58)
        wif = alphabet[r] + wif
    info = js(rt.cli("getdescriptorinfo", "tr(%s)" % wif))
    rt.cli("-named", "createwallet", "wallet_name=anch", "blank=true")
    rt.cli("-rpcwallet=anch", "importdescriptors",
           json.dumps([{"desc": "tr(%s)#%s" % (wif, info["checksum"]), "timestamp": "now"}]))
    addr = js(rt.cli("deriveaddresses", info["descriptor"]))[0]
    txid = rt.cli("-rpcwallet=miner", "-named", "sendtoaddress", "address=" + addr, "amount=0.01", "fee_rate=1")
    rt.mine(7)
    tx = js(rt.cli("-rpcwallet=miner", "gettransaction", txid, "false", "true"))["decoded"]
    vout = next(o["n"] for o in tx["vout"] if o["scriptPubKey"].get("address") == addr)
    outpoint = bytes.fromhex(txid)[::-1] + struct.pack(">I", vout)
    return outpoint, xq, q


def anchor_value(chain, host_key, outpoint, valid_until, xq, q):
    """9.1's coin anchor (records 4, 6, 8; 110 bytes), coin_sig by the output key."""
    dg = lobby.th("gazpacho/anchor", chain + host_key + outpoint + struct.pack(">I", valid_until))
    sig = CR.schnorr_sign(dg, q, os.urandom(32))
    assert CR.schnorr_verify(dg, xq, sig)
    return (bytes([4, 36]) + outpoint + bytes([6, 4]) + struct.pack(">I", valid_until) + bytes([8, 64]) + sig)


def run(exe, work, rt):
    w = World(exe, work, "discw", rt)
    signers = []
    try:
        # ---- the honest host
        h_ent = b"\x00" * 32
        h_sk = host_secret(h_ent)
        check(fund(w, rt, w.args("host", "host") + ["--test-entropy-hex", h_ent.hex()]), "H's folder made and funded")
        h = w.host("--test-entropy-hex", h_ent.hex())
        check(started(h) and w.hkey == pub_hex(h_sk), "H starts; its key is the one its test words give")
        check(h.wait_for(r"wallet-coins count=1 ", timeout=60) is not None, "H: its coin found")
        sg = Signer(h, h_sk)
        sg.start()
        signers.append(sg)
        t = slice1.Terms(w.hkey, 3600, lifetime=144)
        w.open(h, t)
        check(h.wait_for(r"disc-listed", timeout=60) is not None, "H: its lobby is listed (the listing signed and sealed)")
        check(h.wait_for(r"disc-index-signed as_of=\d+", timeout=60) is not None, "H: its index is signed")
        chain = dict(parse_tlv(t.outer))[2]

        # ---- the lying hosts
        liars = {}
        for i, how in enumerate(LIES):
            ent = hashlib.sha256(("disc liar %d" % i).encode()).digest()
            sk = host_secret(ent)
            la = w.args("liar-" + how, "host")
            check(fund(w, rt, la + ["--test-entropy-hex", ent.hex()]), "liar %s: folder made and funded" % how)
            port = free_port()   # chosen just before it listens: the funding run above takes seconds
            p = w.other_host("liar-" + how, port, ent)
            k = p.wait_for(r"host key=([0-9a-f]{66})", timeout=60)
            check(k is not None and k.group(1) == pub_hex(sk) and started(p), "liar %s starts with its known key" % how)
            s = Signer(p, sk)
            s.start()
            signers.append(s)
            check(p.wait_for(r"wallet-coins count=1 ", timeout=60) is not None, "liar %s: its coin found" % how)
            p.send("disc-lie " + how)
            if how == "anchor":
                coin_sk = int.from_bytes(hashlib.sha256(b"disc anchor coin").digest(), "big") % CR.N
                outpoint, xq, q = p2tr_coin(rt, coin_sk)
                tip = int(rt.cli("getblockcount"))
                av = anchor_value(chain, bytes.fromhex(pub_hex(sk)), outpoint, tip + 500, xq, q)
                p.send("disc-anchor " + av.hex())
                check(p.wait_for(r"disc-anchor result=0", timeout=30) is not None, "liar anchor: its anchor taken")
                # the coin is spent before any member asks
                miner = rt.cli("-rpcwallet=miner", "getnewaddress")
                rt.cli("-rpcwallet=anch", "-named", "sendall", 'recipients=["%s"]' % miner, "fee_rate=1")
                rt.mine(1)
            lt = slice1.Terms(pub_hex(sk), 3600, lifetime=144)
            p.send(cmd(lobby.OPEN, (12, lt.outer), (14, lt.current), (16, b"\x01")))
            check(p.wait_for(r"disc-lie-index", timeout=60) is not None, "liar %s: its lying index is ready" % how)
            liars[how] = (p, pub_hex(sk), port, lt)

        # ---- the members
        builtin = ["--test-disc-builtin", "%s@127.0.0.1:%d" % (w.hkey, w.port)]
        for how, (_, key, port, _) in liars.items():
            builtin += ["--test-disc-builtin", "%s@127.0.0.1:%d" % (key, port)]
        w.api_ports["m1"], w.api_ports["m2"] = free_port(), free_port()
        # Every process here asks from 127.0.0.1, one address group: H answers it one index request
        # per 10 s window (H2), so m2 starts once m1 has had its answer and that window is over.
        m1 = w.member("m1", *builtin)
        a1, a2 = Api(w.api_ports["m1"]), Api(w.api_ports["m2"])
        check(started(m1), "m1 starts")
        check(m1.wait_for(r"interface listening", timeout=30) is not None and a1.sign_in(), "m1: signed in")
        check(m1.wait_for(r"disc-listing peer=%s kind=2 result=0\b" % w.hkey[:16], timeout=60) is not None,
              "m1 takes H's listing")
        time.sleep(11)
        m2 = w.member("m2", "--disc-host", "%s@127.0.0.1:%d" % (w.hkey, w.port))
        check(started(m2), "m2 starts")
        check(m2.wait_for(r"interface listening", timeout=30) is not None and a2.sign_in(), "m2: signed in")

        digest = t.scope.hex()

        def honest(items):
            return [x for x in items if x.get("lobby_digest") == digest]

        i1 = honest(wait_items(a1, lambda it: honest(it), 90))
        x = i1[0] if i1 else {}
        tm = dict(parse_tlv(t.outer))
        check(len(i1) == 1 and x.get("verified") is True and x.get("host_key") == w.hkey and
              x.get("host") == "%s@127.0.0.1:%d" % (w.hkey, w.port) and x.get("join_by") == "discovery_query",
              "1: m1's GET /lobbies shows H's lobby, verified, with its host", x)
        terms = x.get("terms") or {}
        check(terms.get("target") == 3 and terms.get("minimum") == 3 and terms.get("channel_sat") == struct.unpack(">Q", tm[30])[0] and
              terms.get("lifetime_blocks") == 144, "1: with the terms H signed (target, minimum, channel, lifetime)", terms)
        check(terms.get("deadline") == struct.unpack(">Q", tm[14])[0], "1: and its deadline", terms)
        lst = x.get("listing") or {}
        check(lst.get("from") == "host_list" and lst.get("coin_backed") is False and
              lst.get("expiry_height", 0) > lst.get("start_height", 0), "1: from the built-in list, no coin, live", lst)
        st, one = a1.call("GET", "/lobbies/" + x.get("id", "lob_listing_"))
        check(st == 200 and (one or {}).get("lobby_digest") == digest, "1: GET /lobbies/{id} answers the same lobby")
        i2 = honest(wait_items(a2, lambda it: honest(it), 90))
        check(len(i2) == 1 and (i2[0].get("listing") or {}).get("from") == "host_you_added",
              "1: m2 shows it too, as from a host it added", i2)
        check(m1.count(r"disc-shown-changed") >= 1, "1: m1 said its list changed (the lobby event)")

        # ---- the liars: each dropped for its reason, never shown
        want = {"badsig": ERR["GZ_DISC_E_SIG"], "expired": ERR["GZ_DISC_E_EXPIRED"],
                "anchor": ERR["GZ_DISC_E_ANCHOR_SPENT"]}
        for how, (p, key, port, lt) in liars.items():
            pid = key[:16]
            if how in want:
                m = m1.wait_for(r"disc-listing peer=%s kind=2 result=%d\b" % (pid, want[how]), timeout=90)
                check(m is not None, "2: liar %s: m1 drops its listing (code %d)" % (how, want[how]))
            elif how == "oversize":
                m = m1.wait_for(r"disc-listing peer=%s kind=\d+ result=([1-9]\d*)" % pid, timeout=90)
                check(m is not None, "2: liar oversize: m1 drops the answer (%s)" % (m.group(1) if m else None))
            else:
                m = m1.wait_for(r"disc-listing peer=%s kind=2 result=([1-9]\d*)" % pid, timeout=90)
                check(m is not None and m1.count(r"disc-listing peer=%s kind=\d+ result=0\b" % pid) == 0,
                      "2: liar flood: m1 takes none of its answers")
        time.sleep(3)
        st, items = lobby_items(a1)
        liar_digests = {lt.scope.hex() for (_, _, _, lt) in liars.values()}
        check(st == 200 and not [x for x in items if x.get("lobby_digest") in liar_digests],
              "2: no lying host's lobby is ever shown", [x.get("lobby_digest") for x in items])
        check(len(honest(items)) == 1, "2: and H's is still shown (not pushed out)")

        # ---- the withdrawal
        h.send(cmd(CANCEL, (12, t.scope)))
        check(h.wait_for(r"disc-withdrawn", timeout=60) is not None, "3: H's withdrawal is signed and served")
        time.sleep(11)   # the person's own limit: one query per host per 10 s (local-api.md 21)
        st, q = a2.call("POST", "/discovery/query", {"host": "%s@127.0.0.1:%d" % (w.hkey, w.port)})
        check(st == 202, "3: m2's person asks H again", (st, q))
        gone = wait_items(a2, lambda it: not honest(it), 60)
        check(not honest(gone), "3: m2 no longer shows the withdrawn lobby", gone)
        check(m2.wait_for(r"disc-listing peer=%s kind=6 result=0\b" % w.hkey[:16], timeout=10) is not None,
              "3: m2 took H's withdrawal")
        w.clean("disc")
    finally:
        for s in signers:
            s.stop_ = True
        w.stop()


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        run(exe, work, rt)
    finally:
        rt.stop()
    return _check.result("hostile_disc_wiring", work)


if __name__ == "__main__":
    sys.exit(main())
