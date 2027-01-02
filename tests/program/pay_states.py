#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""program_pay_states: every state a channel, a payment or an invoice can have has words (spec/local-api.md 17.2).

Three lists are held together, so that a state added to one and not to the others fails here:

  the code's   the enums of gazpacho/view.h (GZ_CST_*) and gazpacho/payment.h (GZ_PAY_ST_*, GZ_PAY_WHY_*, and the record
               states GZ_PAY_OUT_*, GZ_PAY_INV_*, GZ_PAY_IN_*), and what the payment calls answer for each
               (test_pay_states.c, which prints one answer a line);
  the page's   web/js/words.js;
  the docs'    the tables of docs/ux/PAYMENT-STATES.md, each between "<!-- table NAME -->" and the next heading.

That the page shows those words is tests/web/payment-states.spec.mjs's, which walks the same tables in a browser.

Usage: pay_states.py <test_pay_states>"""
import json
import os
import re
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
PAYS = ("live", "host_offline")
FAILURE = re.compile(r"fail|not paid|nothing was|came back|did not arrive|not received:", re.I)


def read(*p):
    with open(os.path.join(ROOT, *p), encoding="utf-8") as f:
        return f.read()


def enum(text, prefix, skip=()):
    """{number: name} of the enumerators with this prefix, in order (C's own counting)."""
    for body in re.findall(r"enum\s*\w*\s*\{(.*?)\}", re.sub(r"/\*.*?\*/", "", text, flags=re.S), flags=re.S):
        names, at, out = [x.strip() for x in body.split(",") if x.strip()], 0, {}
        if not any(n.startswith(prefix) for n in names):
            continue
        for n in names:
            n, _, v = (x.strip() for x in n.partition("="))
            at = int(v, 0) if v else at
            if n not in skip:
                out[at] = n
            at += 1
        return out
    return {}


def tables(text):
    """{name: [row, ...]}, a row the cells of its line, back ticks taken off."""
    out = {}
    for part in re.split(r"<!-- table ", text)[1:]:
        name, _, rest = part.partition(" -->")
        lines = [x for x in re.split(r"\n#", rest)[0].splitlines() if x.startswith("|")][2:]
        out[name] = [[c.strip().replace("`", "") for c in x.strip().strip("|").split("|")] for x in lines]
    return out


def problems(docs, words, view_h, payment_h, chanpart_c, lines):
    bad = []

    def want(ok, text):
        if not ok:
            bad.append(text)

    t = tables(docs)
    for name in ("channels", "sent", "received", "invoices", "why", "records"):
        want(t.get(name), "the docs have no table %s" % name)
    if bad:
        return bad
    literal = lambda s: json.dumps(s, ensure_ascii=False) in words  # noqa: E731

    answers = {}
    for x in lines:
        what, a, b, st, body = x.split(" ", 4)
        answers[what, int(a), int(b)] = (int(st), json.loads(body))

    # the channel
    cst = enum(view_h, "GZ_CST_", ("GZ_CST_END",))
    want(len(cst) >= 14, "the channel's states are read from view.h (%d)" % len(cst))
    row = {r[0]: r for r in t["channels"]}
    want(set(row) == set(cst.values()) | {"(none)"}, "channels: the docs and view.h name different states: %s" % sorted(set(row) ^ (set(cst.values()) | {"(none)"})))
    for n, name in [(0, "(none)")] + sorted(cst.items()):
        r = row.get(name)
        for amounts in (0, 1):
            st, l = answers["channel", n, amounts]
            c = l.get("channel")
            if name == "GZ_CST_OVER":
                want(st == 200 and c is None, "%s is shown" % name)
                continue
            want(st == 200 and c and c["state"] == (r or ["", ""])[1], "%s: the API says %s, the docs %s" % (name, c and c["state"], r))
            if not c:
                continue
            want(c["live"] == (c["state"] in PAYS), "%s: live is %s" % (name, c["live"]))
            # what it holds, never what it can send in its place. Kills paystate-balance-can-send
            want(c["balance_sat"] == (4075 if amounts else None), "%s: its amount is %s" % (name, c["balance_sat"]))
            can = (4000, 6000) if amounts and c["state"] in PAYS else (None, None)
            want((c["can_send_sat"], c["can_receive_sat"]) == can, "%s: it gives amounts to send and receive %s" % (name, (c["can_send_sat"], c["can_receive_sat"])))
        if r and name != "GZ_CST_OVER":
            m = re.search(r"^    %s: \[(.*)\],?$" % re.escape(r[1]), words, re.M)
            want(m is not None, "words.js has no channel state %s (%s)" % (r[1], name))
            want(m is None or m.group(1) == "%s, %s" % (json.dumps(r[2], ensure_ascii=False), json.dumps(r[3], ensure_ascii=False)),
                 "%s: the docs and words.js say different things" % r[1])

    # the payments, both ways
    pst = enum(payment_h, "GZ_PAY_ST_")
    want(len(pst) >= 4, "a payment's states are read from payment.h (%d)" % len(pst))
    for way in ("sent", "received"):
        row = {r[0]: r for r in t[way]}
        want(set(row) == {"pending", "done", "failed", "stuck", "unknown"}, "%s: the docs' states are %s" % (way, sorted(row)))
        for n in range(1, max(pst) + 2):
            for saved in (0, 1):
                st, p = answers[way, n, saved]
                name = pst.get(n, "GZ_PAY_ST_?")[len("GZ_PAY_ST_"):].lower()
                expect = "unknown" if n not in pst or (saved and name not in ("done", "failed")) else name
                # Kills paystate-unknown-pending
                want(st == 200 and p.get("state") == expect, "%s, state %d, as saved %d: %s, not %s" % (way, n, saved, p.get("state"), expect))
                want(p.get("state") in row, "%s: the docs have no state %s" % (way, p.get("state")))
                want((p.get("reason") is not None) == (p.get("state") == "failed"), "%s %s: reason %s" % (way, p.get("state"), p.get("reason")))
                if p.get("state") == "failed":   # Kills paystate-failed-total, paystate-received-back
                    want(p["fee_sat"] is None and p["total_sat"] is None, "%s failed: a fee or a total of what was not paid" % way)
                    want(way == "sent" or "channel" not in str(p["message"]), "received failed: it speaks of an amount that came back")
        for r in t[way]:
            for cell in r[1:]:
                want(literal(cell.replace(" N sats", "")), "%s %s: words.js does not say %r" % (way, r[0], cell))
        want(not FAILURE.search(" ".join(row["unknown"][1:])), "%s: what is not known is called a failure" % way)

    # the invoices
    row = {r[0]: r for r in t["invoices"]}
    for n in range(0, max(pst) + 2):
        for late in (0, 1):
            st, i = answers["invoice", n, late]
            name = pst.get(n, "")[len("GZ_PAY_ST_"):].lower()
            idle = n == 0 or name == "failed"
            expect = ("expired" if late else "open") if idle else name or "unknown"
            want(st == 200 and i.get("state") == expect and i.get("last_try_failed") == (name == "failed"), "invoice, state %d, late %d: %s" % (n, late, i))
            want(i.get("state") in row, "invoices: the docs have no state %s" % i.get("state"))
            listed = [x["id"] for x in answers["invoices", n, late][1]["open_invoices"]]
            # Kills paystate-failed-try-closed
            want(bool(listed) == (idle and not late), "an invoice that can be paid is in sight, and no other (state %d, late %d: %s)" % (n, late, listed))
    for r in t["invoices"]:
        for cell in r[1:]:
            want(literal(cell), "invoice %s: words.js does not say %r" % (r[0], cell))

    # why a payment is refused or failed
    why = enum(payment_h, "GZ_PAY_WHY_")
    row = {r[0]: r for r in t["why"]}
    want(set(row) == set(why.values()), "why: the docs and payment.h differ: %s" % sorted(set(row) ^ set(why.values())))
    body = re.search(r"static const char \*why_name\(.*?\n\}", chanpart_c, re.S)
    codes = dict(re.findall(r"case (GZ_PAY_WHY_\w+): return [^;]*\"(\w+)\";", body.group(0))) if body else {}
    want(len(codes) >= 15, "the refusals' names are read from chanpart.c (%d)" % len(codes))
    for n, name in sorted(why.items()):
        r = row.get(name)
        if not r:
            continue
        if name in codes:
            want(r[1] == codes[name], "%s: the docs say %s, the node %s" % (name, r[1], codes[name]))
        st, p = answers["why", n, 0]
        want(st == 200 and p["reason"] == r[2], "%s: a failed payment's reason is %s, the docs say %s" % (name, p.get("reason"), r[2]))
        for code in {r[1], r[2]} - {"-"}:
            want(re.search(r"^    %s: \"" % code, words, re.M), "words.js has no words for the reason %s" % code)
        want(r[1] == "-" or re.search(r"^    %s: %s,?$" % (r[1], re.escape(json.dumps(r[3], ensure_ascii=False))), words, re.M),
             "%s: words.js does not say %r" % (r[1], r[3]))

    # the saved records' own states
    have = {}
    for prefix in ("GZ_PAY_OUT_", "GZ_PAY_INV_", "GZ_PAY_IN_"):
        have.update({v: 1 for v in enum(payment_h, prefix).values()})
    want(len(have) >= 11 and {r[0] for r in t["records"]} == set(have), "records: the docs and payment.h differ: %s" % sorted({r[0] for r in t["records"]} ^ set(have)))

    st, l = answers["two", 0, 0]   # Kills paystate-other-dropped
    want(st == 200 and l["channel"]["state"] == "live" and [c["state"] for c in l["other_channels"]] == ["on_chain"], "two channels: %s" % l)
    st, l = answers["none", 0, 0]
    want(st == 200 and l["channel"] is None and l["other_channels"] == [], "no channel: %s" % l)
    return bad


def main():
    r = subprocess.run([sys.argv[1]], capture_output=True, text=True, timeout=120)
    sys.stderr.write(r.stderr)
    if r.returncode:
        print("test_pay_states failed (%d)" % r.returncode)
        return 1
    a = dict(docs=read("docs/ux/PAYMENT-STATES.md"), words=read("web", "js", "words.js"),
             view_h=read("core", "gazpacho", "include", "gazpacho", "view.h"), payment_h=read("core", "payment", "include", "gazpacho", "payment.h"),
             chanpart_c=read("core", "node", "chanpart.c"), lines=r.stdout.splitlines())
    bad = problems(**a)
    for b in bad:
        print("BAD  " + b)
    # the test of this test: a state added or a word taken away is seen
    for what, key, old, new in (
            ("a channel state with no words", "view_h", "    GZ_CST_END\n", "    GZ_CST_NEW,\n    GZ_CST_END\n"),
            ("a payment state with no words", "payment_h", "GZ_PAY_ST_STUCK }", "GZ_PAY_ST_STUCK, GZ_PAY_ST_NEW }"),
            ("a record state not in the docs", "payment_h", "GZ_PAY_OUT_FAILED }", "GZ_PAY_OUT_FAILED, GZ_PAY_OUT_NEW }"),
            ("a reason not in the docs", "payment_h", "    GZ_PAY_WHY_FAILED,", "    GZ_PAY_WHY_FAILED, GZ_PAY_WHY_NEW,"),
            ("a state the page has no words for", "words", "    closing: [", "    closing_: ["),
            ("a failure said of what is not known", "docs", "Not known if paid:", "Not paid:")):
        if a[key].count(old) < 1:
            bad.append("self-test: %s: its text is gone" % what)
            continue
        try:
            seen = problems(**dict(a, **{key: a[key].replace(old, new)}))
        except KeyError:
            seen = True
        if not seen:
            bad.append("self-test: %s is not seen" % what)
            print("BAD  " + bad[-1])
    print("pay_states: %d answers, %d problems" % (len(r.stdout.splitlines()), len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
