#!/usr/bin/env python3
"""HH-38 through the programs (docs/design-2026-12/THREAT-MODEL-2.md 5.2; spec/terms.md 9, "The claim delay").

    python3 -I tests/hostile/hh_delay.py GAZPACHO_TEST

Four processes over the real transport, each driven through its own local API: three hosts of design-2 lobbies and
one member.
  1. One host signs a claim delay of 143 blocks, one under signet's floor; another 65,535, over a year.
     Each was warned by its own preview, with the bound and its value. The member asks each for its lobbies: the row
     is `does_not_fit`, its one failing row is this rule's, with both values. Its join is refused, 409
     claim_delay_out_of_bounds with both, before anything is sent: the hosts seat nobody.
  2. An honest host at exactly the floor (144): the same member joins, and both sides show the seat ready.
No chain. Test keys only."""
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "program"))
sys.path.insert(1, HERE)
import api_program as ap  # noqa: E402
import hh_rate as hr  # noqa: E402

TERM = "claim_delay_blocks"
CODE = "claim_delay_out_of_bounds"
# the draft's life in blocks is the program's default, over 1,008: so the ceiling is the cap
HOSTS = (("short", 143, 144), ("long", 65535, 1008), ("honest", 144, None))


def open_lobby(h, name, delay, bound):
    draft = {"name": name, "target": 4, "minimum": 3, "listed": True, "deadline_at": int(time.time()) + 3600,
             "lifetime_blocks": 4320, "claim_delay_blocks": delay}
    st, pv = h.call("POST", "/host/preview", draft)
    want = [{"field": "/claim_delay_blocks", "code": CODE, "bound_blocks": bound, "offered_blocks": delay}] if bound else []
    ap.check(st == 200 and pv and pv.get("warnings") == want and pv.get("can_open") is True,
             "the host's preview at %d blocks: %s" % (delay, "warned" if want else "no warning"), (st, pv))
    st, op = h.pcall("POST", "/host/lobbies", {"request_id": "HostDelayOpen%07d" % delay, "draft": draft,
                                             "draft_digest": (pv or {}).get("draft_digest"),
                                             "confirm_funding_sat": (pv or {}).get("funding_at_target_sat"),
                                             "passphrase": ap.PASS})
    ap.check(200 <= st < 300 and op and op.get("id"), "the host opens a lobby at %d blocks" % delay, (st, op))
    return (op or {}).get("id", "lob_none")


def main():
    exe = os.path.abspath(sys.argv[1])
    procs, addr, hosts, lids = [], {}, {}, {}
    try:
        for who, delay, bound in HOSTS:
            h = ap.Prog(exe, extra=hr.EXTRA, dump=False)
            procs.append(h)
            hosts[who] = h
            ap.check(ap.set_up(h), "%s host: set up" % who, h.lines[-5:])
            k = h.wait_line(r"host key=([0-9a-f]{66})")
            addr[who] = "%s@127.0.0.1:%d" % (k.group(1) if k else ap.NOBODY_KEY, h.listen)
            lids[who] = open_lobby(h, who, delay, bound)
        m = ap.Prog(exe, role="member", extra=hr.EXTRA, dump=False, connect=addr["short"])
        procs.append(m)
        ap.check(ap.set_up(m), "member: set up", m.lines[-5:])

        # 1. under the floor, and over the cap
        for who, delay, bound in HOSTS[:2]:
            lid, lo = hr.ask(m, addr[who])
            ap.check((lo.get("terms") or {}).get("outer", {}).get(TERM) == delay, "the terms show the claim delay", lo.get("terms"))
            fit = lo.get("fit") or {}
            rows = [r for r in fit.get("rows") or [] if r.get("result") == "fails"]
            ap.check(fit.get("class") == "does_not_fit" and len(rows) == 1 and rows[0].get("term") == TERM and
                     rows[0].get("offered") == delay and rows[0].get("yours") == bound,
                     "the row is refused by the claim delay's rule, both values shown (%d)" % delay, fit)
            st, e = hr.join(m, lid, lo, "HostDelayRefused%s" % who.ljust(6, "0"))
            ap.check(st == 409 and e and e.get("code") == CODE and
                     e.get("params") == {"bound_blocks": bound, "offered_blocks": delay},
                     "the join is refused: 409 %s, both values" % CODE, (st, e))
        time.sleep(2)
        for who, _, _ in HOSTS[:2]:
            ap.check(hr.ready_seats(hosts[who], lids[who]) == [], "the %s host seated nobody" % who)

        # 2. exactly the floor: the honest join
        lid, lo = hr.ask(m, addr["honest"])
        ap.check((lo.get("fit") or {}).get("class") == "fits", "at the floor the lobby fits", lo.get("fit"))
        st, j = hr.join(m, lid, lo, "HostDelayHonest0001")
        ap.check(200 <= st < 300, "the join is taken", (st, j))
        seat = None
        for _ in range(60):
            st, lo = m.call("GET", "/lobbies/" + lid)
            seat = ((lo or {}).get("you") or {}).get("seat")
            if seat == "ready":
                break
            time.sleep(0.25)
        ap.check(seat == "ready", "the member's seat is ready", seat)
        ap.check([s.get("state") for s in hr.ready_seats(hosts["honest"], lids["honest"])] == ["ready"],
                 "the honest host shows one ready seat")
        ap.check(not any("node-error" in l or "fatal" in l for p in procs for l in p.lines), "no node error in any process")
    finally:
        for p in procs:
            p.stop()
    print("hh38: %d failed" % len(ap.fails))
    return 1 if ap.fails else 0


if __name__ == "__main__":
    sys.exit(main())
