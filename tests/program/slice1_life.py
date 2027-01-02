#!/usr/bin/env python3
"""program_slice1_life (docs/SLICES.md, Slice 1 "Done when"; docs/notes/integration.md 11):
the life run through the local API only, on a regtest node of its own.

    python3 -I slice1_life.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

A host and four members, each a separate gazpacho-test process on an empty
data folder with its own local API, do every step a person does in the
interface, as the interface's own HTTP calls (same Origin and fetch headers,
a session from the first-run link, the passphrase in each kind A request):

  1. Each makes its wallet: create, the 24 words revealed, the backup check of
     three of them, a preset. GET /backup then shows the words checked.
  2. Each sets its conditions (PUT /conditions). The fourth member, mr, sets a
     highest joining fee below the host's terms.
  3. The host asks its wallet for an address; the test's miner pays it (the
     person's "coins from elsewhere"); GET /wallet shows the coin, no restart.
  4. The host previews and opens a lobby (target 3, minimum 3).
  5. Every member finds it by the host's address (POST /discovery/query).
     mr's list shows it as not fitting, naming the joining fee with both
     numbers, and its join is refused: 409 conditions_not_met, the failures
     carrying both numbers. m1, m2, m3 join ready.
  6. The start rule is met at the target; the round is signed; the host funds;
     the funding confirms and is buried; every seated process shows the
     factory live (GET /factories/{id}), all with the same funding outpoint
     and the same tree, and the host's lobby and each member's lobby Active.
  7. Straight after, with the same processes and no restart: a second lobby
     and a second factory the same way, funded from the host's change. mr,
     its conditions loosened (a fresh sign-in, as the interface asks), joins
     ready first, then tightens them (fewest members 4): its app leaves, and
     both mr's lobby (you.outcome left / conditions_tightened) and the host's
     seats (state refused) say so. The other three form the factory.
  8. Every process is stopped and started again on its folder. Locked, each
     answers 423 wallet_locked for its factories and its backup state. Signed
     in with its passphrase: both factories are listed again with the same ids,
     still live with the same tree, and GET /backup still shows the words
     checked at the same time.

What every seated process shows of each factory (local-api.md 16.1): live,
the same fingerprint, funding outpoint and amount, its confirmations at least
those needed, the same tree shape (a member's with its own path down to its
leaf, the host's in host_view), three members, and the same end date.

Command-line switches given to every process are start-up only, none skips a
step a person does: --test-regtest (the release program has no regtest; the
test build allows the local chain), --test-kdf-floor (the passphrase's
derivation at the storage library's test cost), --test-engines 0 (the real
engines, the program's default made explicit), and the chain server address.
No --test-commands, no --test-passphrase-file: everything goes through the API.

Exits 77 (skipped) without bitcoind (BITCOIN_BIN_DIR, else GZ_BITCOIN_BIN).
Every step is logged to WORK_DIR/life.log; the first step that fails is the
finding, printed as "FAILED at step N: ...".
"""
import importlib.util
import json
import os
import re
import secrets
import shutil
import socket
import sys
import time
import types

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
FUND_SAT = 400000
CHANNEL_SAT = 10000
LIFETIME, WINDDOWN = 144, 1
HOST_JOINING_FEE = 1000           # the terms' joining fee now (min 500, max 1500)
MR_MAX_JOINING_FEE = 200          # mr's highest: below anything the terms allow
STEP_S = 300                      # every wait on regtest
# Known gaps: none. LIFE-1 (the words check never saved) and LIFE-2 (no factory through the API) were
# closed by the factories view (program/factories.c) and the words_checked record (local-api.md 7.5).
KNOWN_GAPS = {}


def load_tool():
    """tools/slice1-run.py: its Party (one process and its local API, called as the interface
    calls it) and its regtest chain (node, Esplora look-alike, a miner that buries)."""
    spec = importlib.util.spec_from_file_location("slice1_run", os.path.join(ROOT, "tools", "slice1-run.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


class Failed(Exception):
    pass


class Life:
    def __init__(self, tool, program, work, bindir):
        self.tool, self.work = tool, work
        self.log = tool.Log(os.path.join(work, "life.log"))
        self.args = types.SimpleNamespace(program=program, chain="regtest", idle_ms=0)
        self.out = os.path.join(work, "out")
        self.priv = os.path.join(work, "PRIVATE")
        os.makedirs(self.out)
        os.makedirs(self.priv)
        self.step_no, self.step_name = 0, ""
        self.chain = tool.RegtestChain(bindir, os.path.join(work, "chain"), self.log)
        self.parties, self.pw = {}, {}
        self.facts = []          # (lobby id at the host, funding txid) per factory
        self.ids = {}            # (factory, party) -> the factory's local id, the same across the restart
        self.gaps_seen = set()

    # ------------------------------------------------------------ helpers
    def step(self, name):
        self.step_no += 1
        self.step_name = name
        self.log("== step %d: %s" % (self.step_no, name))

    def expect(self, cond, what):
        if not cond:
            raise Failed(what)
        self.log("  ok: " + what)

    def gap(self, gid, works, what):
        """A known gap's check: still there, it is recorded and the run goes on."""
        if works:
            raise Failed("%s now works (%s): take it off KNOWN_GAPS" % (gid, what))
        self.gaps_seen.add(gid)
        self.log("  EXPECTED RED %s: %s" % (gid, what))

    def wait(self, fn, what, timeout=STEP_S):
        end = time.time() + timeout
        last = None
        while time.time() < end:
            last = fn()
            if last:
                return last
            time.sleep(2)
        raise Failed("timed out after %d s: %s" % (timeout, what))

    def kind_a(self, p, method, path, body, codes=(200, 201, 202)):
        """A call carrying the passphrase: one check a second (4.3); on 429 the interface waits
        retry_after_s and asks again, at most ten times."""
        for _ in range(10):
            s, j = p.call(method, path, body)
            if s == 429 and (j or {}).get("code") == "rate_limited":
                time.sleep(((j.get("params") or {}).get("retry_after_s") or 1) + 0.2)
                continue
            if s == 503 and (j or {}).get("code") == "node_stopped":   # the node is still starting: try again
                time.sleep(1.2)
                continue
            if s not in codes:
                raise Failed("%s: %s %s answered %d %s" % (p.name, method, path, s, json.dumps(j)[:400]))
            return j
        raise Failed("%s: %s %s rate limited ten times" % (p.name, method, path))

    def party(self, name, role, extra):
        p = self.tool.Party(self.args, self.chain, self.out, self.priv, name, role, extra, self.log)
        self.parties[name] = p
        p.start()
        return p

    # ------------------------------------------------------------ 1, 2: wallet, backup check, conditions
    def make_wallet(self, p):
        pw = "life run %s passphrase, test only, %s" % (p.name, secrets.token_hex(6))
        self.pw[p.name] = pw
        with open(os.path.join(p.data, "first-run.html")) as f:
            tok = re.search(r"#start=([A-Za-z0-9_-]{43})", f.read()).group(1)
        p.session = p.ok("POST", "/session/start", {"start_token": tok})["session"]
        p.ok("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": pw, "confirm_passphrase": pw})
        words = self.kind_a(p, "POST", "/wallet/phrase/reveal", {"confirm": "show_words", "passphrase": pw})["words"]
        self.expect(len(words) == 24, "%s: the 24 words shown" % p.name)
        chk = p.ok("POST", "/wallet/phrase/check-start", {})
        pos = chk["positions"]
        r = self.kind_a(p, "POST", "/wallet/phrase/check", {"check_id": chk["check_id"], "passphrase": pw,
                                                   "words": [words[i - 1] for i in pos]})
        words = None
        self.expect(r.get("ok") is True and isinstance(r.get("checked_at"), int),
                    "%s: the backup check of words %s passed" % (p.name, pos))
        p.ok("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
        p.note_session()
        p.passphrase = pw
        b = p.ok("GET", "/backup")
        p.checked_at = r["checked_at"]
        self.expect((b.get("words") or {}).get("checked_at") == r["checked_at"],
                    "%s: GET /backup shows the words checked at %d, the check's own time (words_checked, 7.5)"
                    % (p.name, r["checked_at"]))

    def set_conditions(self, p, **change):
        c = p.ok("GET", "/conditions")
        cond = dict(c["conditions"], **change)
        pv = p.ok("POST", "/conditions/preview", {"conditions": cond})
        loosens = pv.get("loosens") or []
        if loosens:   # kind B: the interface asks for the passphrase again first (4.8)
            self.kind_a(p, "POST", "/session/fresh", {"passphrase": self.pw[p.name]})
        r = p.ok("PUT", "/conditions", {"conditions": cond, "based_on_version": c["version"],
                                         "preset": "custom" if change else c.get("preset"), "confirm_loosens": loosens})
        got = p.ok("GET", "/conditions")
        for k, v in change.items():
            self.expect(got["conditions"].get(k) == v, "%s: conditions saved, GET /conditions shows %s = %s" % (p.name, k, v))
        if change:
            # G4 (docs/notes/integration.md 11): the answer is read from the program's view, which the core's
            # change can reach a moment later, so it sometimes still shows the old values. A race, logged here
            # every time and not gated: a check that passes or fails by timing proves nothing either way.
            ans = {k: ((r or {}).get("conditions") or {}).get(k) for k in change}
            if any(ans[k] != v for k, v in change.items()):
                self.log("  OBSERVED G4: %s: the PUT /conditions answer shows %s, not the saved %s"
                         % (p.name, json.dumps(ans), json.dumps(change)))
        return r

    # ------------------------------------------------------------ 3, 4: the host's coin and lobby
    def host_coin(self, host):
        s, j = self.wait(lambda: (lambda r: r if r[0] == 200 else None)(host.call("POST", "/wallet/address", {})),
                         "the host's POST /wallet/address answers 200")
        addr = j["address"]
        self.expect(re.fullmatch(r"bcrt1p[a-z0-9]+", addr) is not None, "host: an address to receive coins, %s" % addr)
        req = {}
        self.chain.fund(addr, FUND_SAT, req)
        self.log("  the miner paid %d sat to it, txid %s" % (FUND_SAT, req.get("txid")))

        def shows():
            host.ok("POST", "/wallet/refresh", {}, codes=(202,))
            time.sleep(3)
            return (host.ok("GET", "/wallet")["free_sat"] or 0) >= FUND_SAT
        self.wait(shows, "GET /wallet shows the coin (no restart)")
        self.log("  ok: host: GET /wallet shows the coin, with no restart")

    def draft(self, name):
        d = int(time.time())
        return {"name": name, "description": "", "profile": "standard", "target": 3, "minimum": 3,
                "deadline_at": d + 6 * 3600, "on_shortfall": "cancel", "ready_window_ms": 60000,
                "signing_budget_ms": 600000, "step_timeout_ms": 60000, "lifetime_blocks": LIFETIME,
                "winddown_blocks": WINDDOWN, "channel_sat": CHANNEL_SAT, "tree_feerate_sat_per_kvb": 100,
                "shape": "default",
                "joining_fee_sat": {"now": HOST_JOINING_FEE, "min": 500, "max": 1500},
                "fee_base_msat": {"now": 1000, "min": 1000, "max": 1000},
                "fee_ppm": {"now": 500, "min": 500, "max": 500}, "listed": True,
                "switches": {"names": False, "chat": False, "rule_requests": False},
                "reserved": {"spare_liquidity_sat": None, "receiving_room_fee_ppm": None, "admission": None,
                             "newcomer_seats_pct": None, "invitation_only": None, "move_window": None}}

    def open_lobby(self, host, name):
        dr = self.draft(name)
        p = host.ok("POST", "/host/preview", dr)
        self.expect(p.get("can_open") is True, "host: the preview says the terms can be opened")
        lo = self.kind_a(host, "POST", "/host/lobbies", {"request_id": self.tool.rid(), "draft": dr, "draft_digest": p["draft_digest"],
                                                "confirm_funding_sat": p["funding_at_target_sat"],
                                                "passphrase": self.pw["host"]})
        lid = lo["id"]
        self.wait(lambda: host.ok("GET", "/host/lobbies/" + lid).get("stage") == "open", "host: lobby %s open" % lid)
        self.log("  ok: host: lobby %s open (GET /host/lobbies/%s stage open)" % (lid, lid))
        return lid

    # ------------------------------------------------------------ 5: finding and joining
    def find(self, m, haddr, lobby_name):
        q = m.ok("POST", "/discovery/query", {"host": haddr})
        self.wait(lambda: m.ok("GET", "/discovery/queries/" + q["query_id"]).get("state") not in
                  ("pending", "asking", "running", None), "%s: the query by address ends" % m.name, 120)

        def row():
            for x in m.ok("GET", "/lobbies?show=all&sort=fit")["items"]:
                if (x.get("name") or {}).get("text", x.get("name")) == lobby_name or lobby_name in json.dumps(x.get("name")):
                    return x
            return None
        return self.wait(row, "%s: lobby '%s' in GET /lobbies after the query" % (m.name, lobby_name), 120)

    def join_ready(self, m, lid_member):
        lo = m.ok("GET", "/lobbies/" + lid_member)
        self.kind_a(m, "POST", "/lobbies/%s/join" % lid_member, {"request_id": self.tool.rid(),
                                                        "seen_current_digest": lo["terms"]["current"]["digest"],
                                                        "ready": True, "passphrase": self.pw[m.name]})
        self.wait(lambda: m.ok("GET", "/lobbies/" + lid_member)["you"]["seat"] == "ready", "%s: seat ready" % m.name, 60)
        self.log("  ok: %s: joined %s, seat ready" % (m.name, lid_member))

    # ------------------------------------------------------------ 6: signed, funded, live, same tree
    def until_live(self, host, lid, members, mlids):
        hl = lambda: host.ok("GET", "/host/lobbies/" + lid)  # noqa: E731
        st = self.wait(lambda: hl()["stage"] if hl()["stage"] in ("ready_check", "signing", "funding", "active") else None,
                       "the start rule is met: the host's lobby leaves open")
        self.log("  ok: host: the start rule was met (stage %s)" % st)
        seen = set()

        def signing_seen():
            for k in members:
                you = self.parties[k].ok("GET", "/lobbies/" + mlids[k])
                if you["stage"] in ("signing", "funding", "active"):
                    seen.add(k)
            return len(seen) == len(members)
        self.wait(signing_seen, "every member's lobby reaches signing or later", 900)
        self.wait(lambda: hl()["stage"] in ("funding", "active"), "the round is signed (host stage funding)", 900)
        self.log("  ok: the round is signed (host lobby at funding or active)")
        txids = re.findall(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", host.text())
        known = {t for _, t in self.facts}
        new = self.wait(lambda: [t for t in re.findall(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", host.text())
                                 if t not in known], "the host broadcasts the funding", 600)[0]
        del txids
        self.log("  ok: host: funding broadcast %s" % new)
        self.wait(lambda: hl()["stage"] == "active", "the host's lobby Active")
        for k in members:
            self.wait(lambda: self.parties[k].ok("GET", "/lobbies/" + mlids[k])["stage"] == "active", "%s: lobby Active" % k)
        self.log("  ok: the host's lobby and every member's lobby Active")
        self.facts.append((lid, new))
        return new

    def factory_of(self, p, txid):
        items = p.ok("GET", "/factories").get("items") or []
        for it in items:
            s, f = p.call("GET", "/factories/" + it["id"])
            if s == 200 and ((f.get("funding") or {}).get("txid")) == txid:
                return f
        return None

    def same_tree(self, paths, txid, label):
        """Every seated process shows the factory, and the same one. `paths`: each party's lobby
        path (the host's GET /host/lobbies/{id}, a member's GET /lobbies/{id})."""
        names = list(paths)
        # (a) The factories calls (16.1): live, and the same fingerprint, funding, tree and end date everywhere.
        # The confirmations are the funding engine's memory: after a start they are null until the chain has
        # answered its watches in this run (D-factview-2), so they are waited for, never assumed.
        def known():
            fs = {k: self.factory_of(self.parties[k], txid) for k in names}
            return fs if all(isinstance(((f or {}).get("funding") or {}).get("confirmations"), int) for f in fs.values()) else None
        facs = self.wait(known, "the %s factory: every process lists it with its confirmations" % label)
        missing = [k for k, f in facs.items() if not f]
        if missing:
            raise Failed("the %s factory: GET /factories does not list it on %s" % (label, missing))
        seen = {}
        for k, f in facs.items():
            fu, tree, hv = f.get("funding") or {}, f.get("tree") or {}, (f.get("host_view") or {}).get("tree") or {}
            ends = [d.get("due_height") for d in f.get("dates") or [] if d.get("kind") == "factory_ends"]
            self.log("  %s: GET /factories/%s: %s" % (k, f.get("id"), json.dumps({
                "state": f.get("state"), "role": f.get("role"), "members": f.get("members"), "funding": fu,
                "tree": tree or None, "host_view.tree": hv or None, "factory_ends": ends})))
            self.expect(f.get("state") == "live" and fu.get("state") == "buried",
                        "%s: the %s factory is live, its funding buried" % (k, label))
            self.expect(isinstance(fu.get("confirmations"), int) and isinstance(fu.get("needed"), int)
                        and fu["needed"] >= 1 and fu["confirmations"] >= fu["needed"]
                        and fu["confirmations"] <= (self.chain.node.confirmations(txid) or 0) + 1,
                        "%s: %s of %s confirmations, as the chain has them" % (k, fu.get("confirmations"), fu.get("needed")))
            self.expect(f.get("members") == 3, "%s: three members" % k)
            if k == "host":
                self.expect(f.get("role") == "host" and f.get("tree") is None and hv.get("members") == 3
                            and isinstance(hv.get("depth"), int) and hv.get("levels"),
                            "host: role host, the whole tree's shape in host_view, no path of its own")
                shape = [hv.get("depth"), hv.get("levels")]
            else:
                path = tree.get("path") or []
                self.expect(f.get("role") == "member" and isinstance(tree.get("depth"), int) and tree.get("levels")
                            and path and path[-1].get("members_below") == 1 and tree.get("leaf") == "one_member"
                            and all(0 <= x["index"] < x["of"] for x in path) and len(path) <= tree["depth"],
                            "%s: role member, the tree with its own path to its leaf (%s)" % (
                                k, " / ".join("%d of %d" % (x["index"] + 1, x["of"]) for x in path)))
                self.expect(f.get("host_view") is None and f.get("channel") is None,
                            "%s: no host view, no channel (Slice 1)" % k)
                shape = [tree.get("depth"), tree.get("levels")]
            seen[k] = {"fingerprint": f.get("fingerprint"), "lobby": f.get("lobby_id"),
                       "funding": [fu.get("txid"), fu.get("vout"), fu.get("amount_sat")], "shape": shape, "ends": ends}
            self.ids.setdefault((label.split(" ")[0], k), f.get("id"))
            self.expect(self.ids[(label.split(" ")[0], k)] == f.get("id"),
                        "%s: the %s factory keeps its id %s" % (k, label, f.get("id")))
            self.expect(paths[k].endswith("/" + (f.get("lobby_id") or "-")),
                        "%s: the factory names the lobby it came from (%s)" % (k, f.get("lobby_id")))
        first = json.dumps({k2: v for k2, v in seen[names[0]].items() if k2 != "lobby"}, sort_keys=True)
        self.expect(all(json.dumps({k2: v for k2, v in x.items() if k2 != "lobby"}, sort_keys=True) == first
                        for x in seen.values()),
                    "the %s factory: GET /factories/{id} on every process: the same fingerprint, funding, tree and end" % label)
        paths_seen = [json.dumps(facs[k]["tree"]["path"]) for k in names if k != "host"]
        self.log("  the members' paths: %s" % "; ".join(paths_seen))
        # (b) What the API shows today: every lobby Active, with the same fingerprint.
        fps = {}
        for k in names:
            lo = self.parties[k].ok("GET", paths[k])
            self.expect(lo.get("stage") == "active", "%s: GET %s stage active" % (k, paths[k].split("/")[1]))
            fps[k] = lo.get("fingerprint")
            for fld in ("round", "funding", "factory_id"):
                if lo.get(fld) not in (None, {}):
                    self.log("  %s: the lobby's %s is %s" % (k, fld, json.dumps(lo.get(fld))[:300]))
        self.expect(len(set(fps.values())) == 1 and fps[names[0]],
                    "the %s factory: every process's lobby has the same fingerprint %s" % (label, (fps[names[0]] or "")[:16]))
        # (c) Each process's own record of the round it signed (its output; not the API): one check id.
        checks = {}
        for k in names:
            m = re.findall(r"sign-outcome scope=%s check=([0-9a-f]+) outcome=1" % fps[k][:8], self.parties[k].text())
            checks[k] = m[-1] if m else None
        if any(p.runs > 1 for p in self.parties.values()):
            self.log("  (after a restart the round is not signed again: its check id is in the first run's log)")
        else:
            self.expect(all(checks.values()) and len(set(checks.values())) == 1,
                        "the %s factory: every process signed the same round (check %s), by its own log" % (label, checks[names[0]]))
            for k in names:
                self.expect(re.search(r"fund-report scope=%s kind=1" % fps[k][:8], self.parties[k].text()) is not None,
                            "%s: its own funding engine reports the funding buried (fund-report kind 1)" % k)
        # (d) The chain itself: the funding is confirmed.
        conf = self.chain.node.confirmations(txid) or 0
        self.expect(conf >= 3, "the %s factory's funding %s has %d confirmations on the node" % (label, txid[:16], conf))

    # ------------------------------------------------------------ the run
    def run(self):
        self.step("the host from a clean data folder: wallet, backup check")
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        listen = s.getsockname()[1]
        s.close()
        host = self.party("host", "host", ["--listen", "127.0.0.1:%d" % listen, "--max-per-address", "0"])
        self.make_wallet(host)

        self.step("the host's coin, through its wallet's address")
        self.host_coin(host)
        key = host.until(r"host key=([0-9a-f]{66})", 60).group(1)
        haddr = "%s@127.0.0.1:%d" % (key, listen)

        self.step("four members from clean data folders: wallets, backup checks, conditions")
        ms = {}
        for k in ("m1", "m2", "m3", "mr"):
            ms[k] = self.party(k, "member", ["--connect", haddr])
            self.make_wallet(ms[k])
        for k in ("m1", "m2", "m3"):
            self.set_conditions(ms[k], max_joining_fee_sat=2000)
        self.set_conditions(ms["mr"], max_joining_fee_sat=MR_MAX_JOINING_FEE)

        self.step("factory 1: the host opens a lobby")
        name1 = "Life run A"
        lid1 = self.open_lobby(host, name1)

        self.step("factory 1: mr finds it by the host's address; it does not fit, and the join is refused")
        row = self.find(ms["mr"], haddr, name1)
        fit = row.get("fit") or {}
        self.log("  mr: the lobby row's fit: %s" % json.dumps(fit))
        self.expect(fit.get("class") == "does_not_fit", "mr: GET /lobbies lists it as does_not_fit")
        self.expect(any(r.get("term") == "joining_fee_sat" and r.get("yours") == MR_MAX_JOINING_FEE for r in fit.get("rows") or []),
                    "mr: the fit row names joining_fee_sat with mr's %d and the offer" % MR_MAX_JOINING_FEE)
        lo = ms["mr"].ok("GET", "/lobbies/" + row["id"])
        body = {"request_id": self.tool.rid(), "seen_current_digest": lo["terms"]["current"]["digest"],
                "ready": True, "passphrase": self.pw["mr"]}
        for _ in range(10):   # a 429 is the passphrase counter, not the answer looked for
            st, j = ms["mr"].call("POST", "/lobbies/%s/join" % row["id"], body)
            if st != 429:
                break
            time.sleep(((j or {}).get("params") or {}).get("retry_after_s", 1) + 0.2)
        self.log("  mr: POST /lobbies/%s/join answered %d %s" % (row["id"], st, json.dumps(j)))
        self.refusal1 = j
        fails = ((j or {}).get("params") or {}).get("failures") or []
        self.expect(st == 409 and (j or {}).get("code") == "conditions_not_met",
                    "mr: the join is refused, 409 conditions_not_met")
        self.expect(any(f.get("condition") == "max_joining_fee_sat" and f.get("yours") == MR_MAX_JOINING_FEE
                        and f.get("offered") is not None for f in fails),
                    "mr: the refusal names max_joining_fee_sat with both numbers")
        self.expect(not any(x.get("state") not in (None, "empty") and x.get("member") for x in
                            host.ok("GET", "/host/lobbies/" + lid1).get("seats", []) if x.get("state") == "ready"),
                    "host: no seat ready before the three join")

        self.step("factory 1: m1, m2, m3 find it by the host's address and join ready")
        mlids = {}
        for k in ("m1", "m2", "m3"):
            row = self.find(ms[k], haddr, name1)
            self.expect((row.get("fit") or {}).get("class") == "fits", "%s: GET /lobbies lists it as fits" % k)
            mlids[k] = row["id"]
            self.join_ready(ms[k], mlids[k])

        self.step("factory 1: the start rule, everyone signs, the host funds, the funding confirms, live everywhere")
        tx1 = self.until_live(host, lid1, ("m1", "m2", "m3"), mlids)
        paths1 = dict({"host": "/host/lobbies/" + lid1}, **{k: "/lobbies/" + v for k, v in mlids.items()})
        self.same_tree(paths1, tx1, "first")
        self.expect(self.factory_of(ms["mr"], tx1) is None, "mr: the first factory is not among its factories")

        self.step("factory 2, straight after, same processes: the host's change shows, it opens a second lobby")
        last = {}

        def change_shows():   # the Hosting screen's "Check again", as a person would press it
            r = host.ok("POST", "/wallet/refresh", {}, codes=(202,))
            time.sleep(3)
            w = host.ok("GET", "/wallet")
            last.update(refresh=r, free=w["free_sat"], coins=[(c["txid"][:16], c["vout"], c["amount_sat"], c["confirmations"],
                                                               c.get("held_for")) for c in w.get("coins", [])])
            return (w["free_sat"] or 0) >= 100000
        try:
            self.wait(change_shows, "GET /wallet shows the host's change free after the first funding")
        except Failed as e:
            raise Failed("%s (last refresh %s, free %s, coins %s)" % (e, last.get("refresh"), last.get("free"), last.get("coins")))
        self.log("  ok: host: GET /wallet shows %d sat free, the change of the first funding, no restart" % last["free"])
        name2 = "Life run B"
        lid2 = self.open_lobby(host, name2)

        self.step("factory 2: mr loosens its conditions, joins ready, then tightens them: its app refuses and leaves")
        self.set_conditions(ms["mr"], max_joining_fee_sat=2000)
        row = self.find(ms["mr"], haddr, name2)
        self.expect((row.get("fit") or {}).get("class") == "fits", "mr: with its loosened conditions the lobby fits")
        mrlid = row["id"]
        self.join_ready(ms["mr"], mrlid)
        self.wait(lambda: host.ok("GET", "/host/lobbies/" + lid2)["counts"]["ready"] == 1, "host counts 1 ready")
        r = self.set_conditions(ms["mr"], min_members=4)
        self.log("  mr: PUT /conditions left_lobbies %s" % json.dumps(r.get("left_lobbies")))
        self.expect(r.get("left_lobbies") == [mrlid],
                    "mr: the PUT /conditions answer names the lobby its tightening left (left_lobbies, 13.2)")
        self.wait(lambda: any(x.get("state") == "refused" for x in host.ok("GET", "/host/lobbies/" + lid2).get("seats", [])),
                  "host: mr's seat shows refused")
        self.log("  ok: host: a seat refused in GET /host/lobbies/%s" % lid2)
        you = ms["mr"].ok("GET", "/lobbies/" + mrlid)["you"]
        self.log("  mr: you = %s" % json.dumps(you))
        self.refusal2 = you
        self.expect(you.get("outcome") == {"code": "left", "reason": "conditions_tightened"},
                    "mr: its lobby says left, reason conditions_tightened")

        self.step("factory 2: m1, m2, m3 join ready; signed, funded from the host's change, live everywhere")
        mlids2 = {}
        for k in ("m1", "m2", "m3"):
            row = self.find(ms[k], haddr, name2)
            mlids2[k] = row["id"]
            self.join_ready(ms[k], mlids2[k])
        tx2 = self.until_live(host, lid2, ("m1", "m2", "m3"), mlids2)
        paths2 = dict({"host": "/host/lobbies/" + lid2}, **{k: "/lobbies/" + v for k, v in mlids2.items()})
        self.same_tree(paths2, tx2, "second")
        self.expect(not re.search(r"sign-begin|sign-outcome|fund-report", ms["mr"].text()),
                    "mr: signed nothing and follows no funding")
        self.expect(len(re.findall(r"sign-begin scope=\S+ .*members=3", host.text())) == 2,
                    "host: two rounds, each with three members")

        self.step("every process stopped and started again: both factories still live, the same tree")
        for p in self.parties.values():
            p.stop()
        for p in self.parties.values():
            p.start()
            time.sleep(1.1)
            # Locked after the start: the factories and the backup state answer 423 wallet_locked (4.7)
            locked = ["/factories", "/backup"]
            if ("first", p.name) in self.ids:
                locked.append("/factories/" + self.ids[("first", p.name)])
            for path in locked:
                st, j = p.call("GET", path)
                self.expect(st == 423 and (j or {}).get("code") == "wallet_locked",
                            "%s: locked, GET %s answers 423 wallet_locked" % (p.name, path))
            p.sign_in(self.pw[p.name])
        for label, tx, paths in (("first", tx1, paths1), ("second", tx2, paths2)):
            self.same_tree(paths, tx, label + " (after the restart)")
        for k in ("host", "m1", "m2", "m3"):
            items = self.parties[k].ok("GET", "/factories").get("items") or []
            self.expect(len(items) == 2 and [it["id"] for it in items] == [self.ids[("second", k)], self.ids[("first", k)]],
                        "%s: after the restart GET /factories lists both factories, newest first, with their ids" % k)
        self.expect(not (ms["mr"].ok("GET", "/factories").get("items") or []), "mr: after the restart it lists no factory")
        for p in self.parties.values():
            b = p.ok("GET", "/backup")
            self.expect((b.get("words") or {}).get("checked_at") == p.checked_at,
                        "%s: after the restart GET /backup still shows the words checked at %d" % (p.name, p.checked_at))

        self.step("no error line, no passphrase in any output")
        for p in self.parties.values():
            self.expect(not re.search(r"node-error|repair|fatal", p.text(), re.I), "%s: no node-error, repair or fatal line" % p.name)
            self.expect(not any(v in p.text() for v in self.pw.values()), "%s: no passphrase in its output" % p.name)

    def stop(self):
        for p in self.parties.values():
            p.stop()
        self.chain.stop()


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    program, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    # CTest gives every program_* test GZP_TEST_PASSPHRASE_FILE (program/CMakeLists.txt, "The unlock for every
    # program test"): with it the test build makes and unlocks a wallet by itself at its start, the very step a
    # person does here. Taken out of every process this run starts, so each makes its wallet through the API.
    for k in ("GZP_TEST_PASSPHRASE_FILE", "GZP_TEST_KDF_FLOOR"):
        os.environ.pop(k, None)
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir and shutil.which("bitcoind"):
        bindir = os.path.dirname(shutil.which("bitcoind"))
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    tool = load_tool()
    life = Life(tool, program, work, bindir)
    try:
        life.run()
        missing = sorted(set(KNOWN_GAPS) - life.gaps_seen)
        if missing:
            life.log("FAILED: known gaps never reached: %s" % ", ".join(missing))
            return 1
        if life.gaps_seen:
            life.log("EXPECTED-RED LIFE: every step passed except the known gaps: %s" %
                     "; ".join("%s %s" % (g, KNOWN_GAPS[g]) for g in sorted(life.gaps_seen)))
        else:
            life.log("PASS: the life run through the local API, %d steps" % life.step_no)
        return 0
    except Exception as e:  # noqa: BLE001 - the first failing step is the finding
        life.log("FAILED at step %d (%s): %s" % (life.step_no, life.step_name, e))
        return 1
    finally:
        life.stop()


if __name__ == "__main__":
    sys.exit(main())
