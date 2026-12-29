#!/usr/bin/env python3
"""HH-32 through the programs (docs/design-2026-12/THREAT-MODEL-2.md 5.2; spec/terms.md 9, "The join rule").

    python3 -I tests/hostile/hh_rate.py GAZPACHO_TEST

Three processes over the real transport, each driven through its own local API: two hosts and one member.
  1. A hostile host signs terms that pre-pay 99 sat/kvB, one under signet's minimum. The member asks it for its
     lobbies: the row is `does_not_fit`, its one failing row is the join rule's with both rates. The member first
     sets its own floor aside (min_tree_feerate 0): the refusal stands. Its join is refused, 409
     host_rate_too_low with both rates, before anything is sent: the host seats nobody. The host's own preview
     had warned it, with both rates.
  2. An honest host at exactly the minimum (100): the same member joins, and both sides show the seat ready.
No chain. Test keys only."""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "program"))
import api_program as ap  # noqa: E402

TERM = "min_host_rate_sat_per_kvb"
EXTRA = ["--test-engines", "0", "--test-kdf-floor"]


def open_lobby(h, name, rate):
    draft = {"name": name, "target": 4, "minimum": 3, "listed": True, "deadline_at": int(time.time()) + 3600,
             "tree_feerate_sat_per_kvb": rate}
    st, pv = h.call("POST", "/host/preview", draft)
    # the host is told before it opens: under the minimum a warning with both rates, else none; it may open either way
    want = [{"field": "/tree_feerate_sat_per_kvb", "code": "host_rate_too_low", "minimum_sat_per_kvb": 100,
             "offered_sat_per_kvb": rate}] if rate < 100 else []
    ap.check(st == 200 and pv and pv.get("warnings") == want and pv.get("can_open") is True,
             "the host's preview at %d sat/kvB: %s" % (rate, "warned" if want else "no warning"), (st, pv))
    st, op = h.pcall("POST", "/host/lobbies", {"request_id": "HostRateOpen%07d" % rate, "draft": draft,
                                             "draft_digest": (pv or {}).get("draft_digest"),
                                             "confirm_funding_sat": (pv or {}).get("funding_at_target_sat"),
                                             "passphrase": ap.PASS})
    ap.check(200 <= st < 300 and op and op.get("id"), "the host opens a lobby at %d sat/kvB" % rate, (st, op))
    return (op or {}).get("id", "lob_none")


def ask(m, addr):
    st, q = m.call("POST", "/discovery/query", {"host": addr})
    g = None
    for _ in range(60):
        st, g = m.call("GET", "/discovery/queries/" + str((q or {}).get("query_id")))
        if g and g.get("state") != "asking":
            break
        time.sleep(0.5)
    ap.check(g and g.get("state") == "answered" and len(g.get("lobbies") or []) == 1, "the host answers with one lobby", g)
    lid = ((g or {}).get("lobbies") or ["lob_none"])[0]
    st, lo = m.call("GET", "/lobbies/" + lid)
    return lid, lo or {}


def join(m, lid, lo, rid):
    digest = ((lo.get("terms") or {}).get("current") or {}).get("digest")
    return m.pcall("POST", "/lobbies/%s/join" % lid, {"request_id": rid, "seen_current_digest": digest, "ready": True,
                                                     "passphrase": ap.PASS})


def ready_seats(h, lid):
    st, lo = h.call("GET", "/host/lobbies/" + lid)
    ap.check(st == 200 and lo is not None, "the host shows its lobby", (st, lo))
    return [s for s in (lo or {}).get("seats") or [] if s.get("state") not in (None, "empty")]


def main():
    exe = os.path.abspath(sys.argv[1])
    procs, addr = [], {}
    try:
        for who in ("hostile", "honest"):
            h = ap.Prog(exe, extra=EXTRA, dump=False)
            procs.append(h)
            ap.check(ap.set_up(h), "%s host: set up" % who, h.lines[-5:])
            k = h.wait_line(r"host key=([0-9a-f]{66})")
            addr[who] = "%s@127.0.0.1:%d" % (k.group(1) if k else ap.NOBODY_KEY, h.listen)
        bad, good = procs
        blid, glid = open_lobby(bad, "low", 99), open_lobby(good, "fair", 100)
        m = ap.Prog(exe, role="member", extra=EXTRA, dump=False, connect=addr["hostile"])
        procs.append(m)
        ap.check(ap.set_up(m), "member: set up", m.lines[-5:])

        # 1. below the minimum, also with the person's own floor set aside
        for loosened in (0, 1):
            if loosened:
                st, c = m.call("GET", "/conditions")
                cond = dict((c or {}).get("conditions") or {}, min_tree_feerate=0)
                st, pv = m.call("POST", "/conditions/preview", {"conditions": cond})
                loosens = (pv or {}).get("loosens") or []
                if loosens:
                    m.pcall("POST", "/session/fresh", {"passphrase": ap.PASS})
                st, r = m.call("PUT", "/conditions", {"conditions": cond, "based_on_version": (c or {}).get("version"),
                                                     "preset": "custom", "confirm_loosens": loosens})
                ap.check(st == 200, "member: its own floor set aside", (st, r))
            lid, lo = ask(m, addr["hostile"])
            fit = lo.get("fit") or {}
            rows = [r for r in fit.get("rows") or [] if r.get("result") == "fails"]
            ap.check(fit.get("class") == "does_not_fit" and len(rows) == 1 and rows[0].get("term") == TERM and
                     rows[0].get("offered") == 99 and rows[0].get("yours") == 100,
                     "the row is refused by the join rule, both rates shown (own floor %s)" % ("off" if loosened else "as made"), fit)
            st, e = join(m, lid, lo, "HostRateRefused%04d" % loosened)
            ap.check(st == 409 and e and e.get("code") == "host_rate_too_low" and
                     e.get("params") == {"minimum_sat_per_kvb": 100, "offered_sat_per_kvb": 99},
                     "the join is refused: 409 host_rate_too_low, both rates", (st, e))
        time.sleep(2)
        ap.check(ready_seats(bad, blid) == [], "the hostile host seated nobody")

        # 2. exactly the minimum: the honest join
        lid, lo = ask(m, addr["honest"])
        ap.check((lo.get("fit") or {}).get("class") == "fits", "at the minimum the lobby fits", lo.get("fit"))
        st, j = join(m, lid, lo, "HostRateHonest0001")
        ap.check(200 <= st < 300, "the join is taken", (st, j))
        seat = None
        for _ in range(60):
            st, lo = m.call("GET", "/lobbies/" + lid)
            seat = ((lo or {}).get("you") or {}).get("seat")
            if seat == "ready":
                break
            time.sleep(0.25)
        ap.check(seat == "ready", "the member's seat is ready", seat)
        ap.check([s.get("state") for s in ready_seats(good, glid)] == ["ready"], "the honest host shows one ready seat")
        ap.check(not any("node-error" in l or "fatal" in l for p in procs for l in p.lines), "no node error in any process")
    finally:
        for p in procs:
            p.stop()
    print("hh32: %d failed" % len(ap.fails))
    return 1 if ap.fails else 0


if __name__ == "__main__":
    sys.exit(main())
