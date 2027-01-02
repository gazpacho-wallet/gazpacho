#!/usr/bin/env python3
"""program_pay_api: the payment calls of the local API (spec/local-api.md 17) through the real HTTP of running programs:
a host and two members (tests/program/payments_harness.py), each member with its local interface on. Test builds only;
that a release program answers 501 to every one of these calls is release_payments.py's.

  1. Without a session, from a page of another origin, or under another host name, every call is refused, and nothing
     is made or moved.
  2. The channel's own amounts, as both members' journals have them.
  3. An invoice: made, kept and listed before it is answered; the same request id gives the same invoice, another
     body under that id is refused; the amounts, times and notes that are refused.
  4. The review (decode), and every way to ask for a payment without it: no review, one used up, one too old, another
     invoice's, another amount, another total, no passphrase, a wrong one. Nothing moves and nothing is saved.
  5. A payment: made once however often its request is sent (one after another, at the same time, without the
     passphrase, after a restart); the event that says it changed; the list and the one payment on both sides.
  6. A second request id for a paid invoice: already_paid, at the review and at the payment itself.
  7. While a payment is on its way (the host stands still): its amount is not in what can be sent and is told apart, once; the payer killed
     and started again in the middle, and its request sent again: one payment.
  8. A crash just before the payment (or the invoice) is saved: no answer says it was made, and it was not. A crash
     just after it is saved, before any answer: the same request then tells of it, and it is made once.
  9. Malformed, huge and hostile invoices, notes and ids: an answer with a code, a sentence, and none of the text in
     any log or answer, except a note, cleaned and marked as the sender's.
 10. A channel that pays no more: the payment engine held at a start, its close asked, its output spent. Each time it is
     given with its state and what it holds, its payments stay listed and answer one by one, no amount to send is given,
     and a review says the same as the list. A payment on its way when the engine was held is "unknown", never failed.

With "hostile" (HH-51, docs/design-2026-12/THREAT-MODEL-2.md 5.2; ctest hostile_pay_api): 1 and 9, and between them 3 to
6 without the restart, so that what an outsider sent stands beside real payments. Without it: 2 to 8, and 10.

Usage: pay_api.py <gazpacho-test> <workdir> [hostile]"""
import hashlib
import http.client
import json
import os
import re
import signal
import socket
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(1, os.path.join(HERE, "..", "..", "tools"))
import channel_ref as R  # noqa: E402
import payments_harness as H  # noqa: E402
from gzp_harness import TEST_PASSPHRASE, Checks, cmd  # noqa: E402

check = Checks()
INVOICE_REC, PAYMENT_REC = "0x00060002", "0x00060004"   # gazpacho/payment.h
CALLS = (("POST", "/payments/decode"), ("POST", "/payments"), ("GET", "/payments"), ("GET", "/payments/pay_0123456789abcdef"),
         ("POST", "/invoices"), ("GET", "/invoices/inv_0123456789abcdef"))
CLOSE_REQUEST = 0x0604          # GZ_CMD_CHAN_CLOSE_REQUEST (gazpacho/view.h)
MARK = "qzhostilemark"          # in every hostile string: never in a log


class Web:
    """The local interface of one member, as its page calls it."""

    def __init__(self, fac, name, port):
        self.fac, self.name, self.port, self.session, self.last = fac, name, port, None, 0.0
        self.answers = []
        self.sent = 0

    def rid(self):
        self.sent += 1
        return "%s-request-%06d" % (self.name, self.sent)

    def call(self, method, path, body=None, session=True, raw=None, **head):
        """(status, the answer); (None, None) when the program ended without one."""
        h = {"Host": "127.0.0.1:%d" % self.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"}
        if method != "GET":
            h["Origin"] = "http://127.0.0.1:%d" % self.port
        if session and self.session:
            h["X-Gazpacho-Session"] = self.session
        data = raw
        if body is not None:
            data = json.dumps(body)
        if data is not None:
            h["Content-Type"] = "application/json"
        h.update({k.replace("_", "-"): v for k, v in head.items()})
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=40)
        try:
            c.request(method, "/api/v1" + path, data, h)
            r = c.getresponse()
            out = r.read()
        except (OSError, http.client.HTTPException):
            return None, None
        finally:
            c.close()
        self.answers.append(out)
        try:
            return r.status, json.loads(out) if out else None
        except ValueError:
            return r.status, None

    def pcall(self, method, path, body):
        """With a passphrase in it: one check a second, so a 429 is waited out."""
        for _ in range(6):
            st, j = self.call(method, path, body)
            wait = ((j or {}).get("params") or {}).get("retry_after_s")
            if st != 429 or (j or {}).get("code") != "rate_limited" or wait is None:
                break
            time.sleep(wait + 0.05)
        return st, j

    def sign_in(self):
        self.session = None
        for _ in range(60):
            st, j = self.pcall("POST", "/session", {"passphrase": TEST_PASSPHRASE})
            if st == 200 and j and j.get("session"):
                self.session = j["session"]
                return True
            time.sleep(0.25)
        check(False, "%s signs in (%s %s)" % (self.name, st, j))
        return False

    def channel(self):
        return ((self.call("GET", "/payments")[1] or {}).get("channel")) or {}

    def online(self, timeout=30):
        """Until its channel is live with the host: a payment can be made."""
        end = time.time() + timeout
        while time.time() < end:
            c = self.channel()
            if c.get("live") and c.get("host_online"):
                return True
            time.sleep(0.2)
        return check(False, "%s's channel is live again (%s)" % (self.name, self.channel()))

    def invoice(self, sat, expires=3600):
        st, j = self.call("POST", "/invoices", {"request_id": self.rid(), "amount_sat": sat, "expires_in_s": expires})
        check(st == 201 and j and str(j.get("invoice")).startswith("lntbs"), "%s makes an invoice of %d sat (%s %s)" % (self.name, sat, st, j))
        return j or {}

    def decode(self, inv):
        return self.call("POST", "/payments/decode", {"invoice": inv})[1] or {}

    def payment(self, inv, d, **over):
        b = {"request_id": self.rid(), "invoice": inv, "review_id": d.get("review_id") or "rv_" + "0" * 32,
             "confirm_amount_sat": d.get("amount_sat") or 0, "confirm_total_max_sat": (d.get("fee") or {}).get("total_max_sat") or 0,
             "passphrase": TEST_PASSPHRASE}
        b.update(over)
        return {k: v for k, v in b.items() if v is not None}

    def wait_state(self, pid, want, timeout=30):
        end, j = time.time() + timeout, None
        while time.time() < end:
            _, j = self.call("GET", "/payments/%s" % pid)
            if (j or {}).get("state") == want:
                break
            time.sleep(0.1)
        return j or {}


class Stream:
    """The event stream of one member, read on its own thread."""

    def __init__(self, web):
        self.buf = b""
        self.s = socket.create_connection(("127.0.0.1", web.port), timeout=60)
        self.s.sendall(("GET /api/v1/events HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nSec-Fetch-Site: same-origin\r\nSec-Fetch-Mode: cors\r\n"
                        "Sec-Fetch-Dest: empty\r\nX-Gazpacho-Session: %s\r\n\r\n" % (web.port, web.session)).encode())
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        try:
            while True:
                b = self.s.recv(4096)
                if not b:
                    return
                self.buf += b
        except OSError:
            pass

    def topics(self, start=0):
        return re.findall(rb'"topic":"(\w+)"', self.buf[start:])

    def saw(self, topic, start=0, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            if topic in self.topics(start):
                return True
            time.sleep(0.05)
        return False


def is_error(st, j, status, code, what, field=None):
    """An error: its status, its code, a sentence in plain words (not the code), and where."""
    m = str((j or {}).get("message"))
    ok = st == status and j and j.get("code") == code and len(m) > 8 and " " in m and "_" not in m and m.endswith(".")
    if field is not None:
        ok = ok and j.get("field") == field
    return check(bool(ok), "%s: %s %s (%s %s)" % (what, status, code, st, j))


def moved(webs, ledger, what):
    """Both members' own amounts are the ledger's."""
    got = {n: w.channel().get("balance_sat") for n, w in webs.items()}
    return check(got == ledger, "%s: nothing moved (%s, %s)" % (what, got, ledger))


# ---- an invoice of the test's own, signed with a key of the test's own --------------------------

B32 = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"


def groups(b):
    v, bits = int.from_bytes(b, "big"), 8 * len(b)
    pad = -bits % 5
    v, bits = v << pad, bits + pad
    return [(v >> s) & 31 for s in range(bits - 5, -1, -5)]


def field(t, g):
    return [t, len(g) >> 5, len(g) & 31] + g


def number(n):
    g = []
    while n:
        g.insert(0, n & 31)
        n >>= 5
    return g


def bolt11(sat, note, hrp="lntbs", at=None):
    """BOLT 11, its description the bytes `note`."""
    hrp = hrp + "%dn" % (10 * sat)
    at = int(time.time()) if at is None else at
    g = [(at >> (5 * i)) & 31 for i in range(6, -1, -1)]
    g += field(1, groups(hashlib.sha256(note).digest())) + field(16, groups(b"\x07" * 32)) + field(13, groups(note))
    g += field(6, number(3600)) + field(24, number(94)) + field(5, number((1 << 8) | (1 << 14)))
    v, n = int("".join("{:05b}".format(x) for x in g), 2), 5 * len(g)
    pad = -n % 8
    z = int.from_bytes(hashlib.sha256(hrp.encode() + (v << pad).to_bytes((n + pad) // 8, "big")).digest(), "big")
    N, sk, k = R.N, 0x1234567, 0x89abcdef
    p = R.pub(k)
    r, rec = p[0] % N, p[1] & 1
    s = pow(k, -1, N) * (z + r * sk) % N
    if s > N // 2:
        s, rec = N - s, rec ^ 1
    g += groups(r.to_bytes(32, "big") + s.to_bytes(32, "big") + bytes([rec]))
    chk = 1
    for x in [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp] + g + [0] * 6:
        top = chk >> 25
        chk = (chk & 0x1ffffff) << 5 ^ x
        for i, c in enumerate((0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3)):
            chk ^= c if (top >> i) & 1 else 0
    chk ^= 1
    return hrp + "1" + "".join(B32[x] for x in g + [(chk >> (5 * (5 - i))) & 31 for i in range(6)])


# ---- the steps ---------------------------------------------------------------------------------


def outsiders(webs, ledger):
    w = webs["a"]
    bodies = {"/payments/decode": {"invoice": "lntbs1"}, "/invoices": {"request_id": "outside-1", "amount_sat": 5, "expires_in_s": 3600},
              "/payments": {"request_id": "outside-2", "invoice": "lntbs1", "review_id": "rv_" + "0" * 32, "confirm_amount_sat": 1,
                            "confirm_total_max_sat": 1, "passphrase": TEST_PASSPHRASE}}
    for m, p in CALLS:
        b = bodies.get(p) if m == "POST" else None
        st, j = w.call(m, p, b, session=False)
        check(st == 401 and (j or {}).get("code") in ("no_session", "session_ended", "not_signed_in"), "%s %s without a session: 401 (%s %s)" % (m, p, st, j))
        st, j = w.call(m, p, b, Origin="http://evil.example", Sec_Fetch_Site="cross-site")
        check(st == 403, "%s %s from a page of another origin: 403 (%s %s)" % (m, p, st, j))
        st, j = w.call(m, p, b, Host="evil.example:%d" % w.port)
        check(st in (400, 403, 421), "%s %s under another host name: refused (%s %s)" % (m, p, st, j))
        if m == "POST":
            st, j = w.call(m, p, b, Origin="null")
            check(st == 403, "%s %s with no origin: 403 (%s %s)" % (m, p, st, j))
    st, l = w.call("GET", "/payments")
    check(st == 200 and l["items"] == [] and l["open_invoices"] == [], "and made nothing (%s %s)" % (st, l))
    moved(webs, ledger, "the calls of outsiders")


def invoices(webs):
    b = webs["b"]
    rid = b.rid()
    body = {"request_id": rid, "amount_sat": 250, "expires_in_s": 3600}
    st, i1 = b.call("POST", "/invoices", body)
    check(st == 201 and i1 and i1["state"] == "open" and i1["amount_sat"] == 250 and i1["needs"] == ["app_running"] and
          i1["id"].startswith("inv_") and i1["expires"]["kind"] == "invoice_expires" and abs(i1["at"] - time.time()) < 60,
          "an invoice: its string, amount, end and what it needs (%s %s)" % (st, i1))
    st, i2 = b.call("POST", "/invoices", body)
    check(st in (200, 201) and i2 and i2["id"] == i1["id"] and i2["invoice"] == i1["invoice"] and i2.get("replayed") is True,
          "the same request again: the same invoice (%s %s)" % (st, i2))
    st, e = b.call("POST", "/invoices", dict(body, amount_sat=251))
    is_error(st, e, 409, "request_id_reused", "another amount under that request id")
    st, l = b.call("GET", "/payments")   # Kills payapi-unpaid-listed
    check(st == 200 and [x["id"] for x in l["open_invoices"]] == [i1["id"]] and l["items"] == [],
          "one open invoice, and no payment of it (%s)" % l)
    st, one = b.call("GET", "/invoices/" + i1["id"])
    check(st == 200 and one["invoice"] == i1["invoice"] and "replayed" not in one, "the invoice by its id (%s %s)" % (st, one))
    st, e = b.call("GET", "/payments/" + i1["id"])
    is_error(st, e, 404, "not_found", "an invoice nobody paid is no payment")   # Kills payapi-unpaid-read
    for v, code, where in ((0, "bad_amount", "/amount_sat"), (-5, "bad_amount", "/amount_sat")):
        st, e = b.call("POST", "/invoices", dict(body, request_id=b.rid(), amount_sat=v))
        is_error(st, e, 400, code, "an invoice of %d" % v, where)
    st, e = b.call("POST", "/invoices", dict(body, request_id=b.rid(), expires_in_s=3601))
    is_error(st, e, 400, "bad_value", "a time that is not offered", "/expires_in_s")
    st, e = b.call("POST", "/invoices", dict(body, request_id=b.rid(), note="for the \u202e" + MARK))
    is_error(st, e, 501, "not_in_this_release", "a note on an invoice", "/note")   # Kills payapi-note-dropped
    st, e = b.call("POST", "/invoices", dict(body, request_id=b.rid(), note={"text": MARK}))
    is_error(st, e, 400, "bad_value", "a note that is no text", "/note")
    st, e = b.call("POST", "/invoices", dict(body, request_id=b.rid(), amount_sat=200001))
    is_error(st, e, 400, "bad_amount", "an invoice above the largest payment")
    st, l = b.call("GET", "/payments")
    check(len(l["open_invoices"]) == 1, "no refused invoice was made (%s)" % l["open_invoices"])
    return i1


def short(d, needed, can, what):
    """A review that says: not enough, with both numbers, and nothing to pay it with. Kills payapi-reason-kept (the code
    is the engine's reason) and payapi-reason-review (no review)."""
    check(d.get("can_pay") is False and d.get("review_id") is None and d.get("fee") is None and d.get("reason") == "not_enough_balance" and
          d.get("params") == {"needed_sat": needed, "can_send_sat": can} and " " in str(d.get("message")), "%s: not_enough_balance, both numbers (%s)" % (what, d))


def reviews(fac, webs, ledger, inv):
    a = webs["a"]
    d = a.decode(inv["invoice"])
    check(d.get("valid") is True and d.get("can_pay") is True and d.get("reason") is None and d.get("amount_sat") == 250 and
          re.fullmatch(r"rv_[0-9a-f]{32}", str(d.get("review_id"))) is not None and d["fee"]["total_max_sat"] == 250 + d["fee"]["host_fee_sat"] and
          re.fullmatch(r"0[23][0-9a-f]{64}", d["payee"]) is not None and d["can_send_sat"] == ledger["a"] and d["note"] is None,
          "the review: amount, fee, the most it takes, the payee, and its id (%s)" % d)
    # Kills payapi-tidy-blanks
    up = a.decode("  LIGHTNING:%s\n" % inv["invoice"].upper())
    check(up.get("amount_sat") == 250 and "valid" in up, "blanks, a lightning: link and capitals are read (%s)" % up)
    cut = a.decode(inv["invoice"] + "\0" + MARK)   # read to its end, not to the first byte no invoice has. Kills payapi-tidy-anything
    check(cut.get("can_pay") is False and cut.get("reason") == "not_an_invoice", "an invoice with more behind a zero byte is none (%s)" % cut)
    other = webs["b"].invoice(100)
    # Kills payapi-review-any-invoice, payapi-amount-unasked, payapi-total-unasked, payapi-passphrase-unasked and, by the
    # code each answers, payapi-ask-unknown
    for what, over, status, code, where in (
            ("a made-up review", {"review_id": "rv_" + "1" * 32}, 409, "review_expired", "/review_id"),
            ("the review of another invoice", {"invoice": other["invoice"]}, 409, "review_expired", "/review_id"),
            ("another amount", {"confirm_amount_sat": 249}, 409, "confirm_mismatch", "/confirm_amount_sat"),
            ("another total", {"confirm_total_max_sat": d["fee"]["total_max_sat"] + 1}, 409, "confirm_mismatch", "/confirm_total_max_sat"),
            ("no passphrase", {"passphrase": None}, 400, "missing_field", "/passphrase")):
        st, e = a.pcall("POST", "/payments", a.payment(inv["invoice"], d, **over))
        is_error(st, e, status, code, "a payment with " + what, where)
    for f in ("review_id", "confirm_amount_sat", "confirm_total_max_sat", "invoice", "request_id"):
        st, e = a.pcall("POST", "/payments", a.payment(inv["invoice"], d, **{f: None}))
        is_error(st, e, 400, "missing_field", "a payment without " + f, "/" + f)
    st, e = a.pcall("POST", "/payments", a.payment(inv["invoice"], d, passphrase="not the passphrase of this wallet"))
    is_error(st, e, 401, "wrong_passphrase", "a payment with a wrong passphrase")
    time.sleep(1.2)
    st, l = a.call("GET", "/payments")
    check(l["items"] == [] and l["channel"]["sending_sat"] == 0, "no payment was made of any of them (%s)" % l)
    _, pays = fac.journal_money(fac.members["a"])
    check(pays == {}, "and none is in the journal (%s)" % pays)
    moved(webs, ledger, "payments without their review")
    # the numbers of a refusal
    short(a.decode(webs["b"].invoice(ledger["a"] + 1)["invoice"]), ledger["a"] + 1, ledger["a"], "one satoshi above what it can send")
    return d


def once(webs, ledger, inv, d):
    a, b = webs["a"], webs["b"]
    sa, sb = Stream(a), Stream(b)
    d_second = a.decode(inv["invoice"])       # a second review of the same invoice, before it is paid
    time.sleep(0.5)
    ma, mb = len(sa.buf), len(sb.buf)
    body = a.payment(inv["invoice"], d)
    st, p = a.pcall("POST", "/payments", body)
    check(st == 202 and p and p["direction"] == "sent" and p["amount_sat"] == 250 and p["state"] in ("pending", "done") and
          p["total_sat"] == 250 + p["fee_sat"] and p["id"].startswith("pay_"), "the payment: 202 (%s %s)" % (st, p))
    pid = (p or {}).get("id")
    got = []
    ts = [threading.Thread(target=lambda: got.append(a.call("POST", "/payments", {k: v for k, v in body.items() if k != "passphrase"})))
          for _ in range(4)]
    [t.start() for t in ts]
    [t.join() for t in ts]
    check(len(got) == 4 and all(s in (200, 202) and j and j["id"] == pid and j.get("replayed") is True for s, j in got),
          "the same request four times at once, without the passphrase: the same payment (%s)" % got)   # Kills payapi-ask-known
    st, e = a.pcall("POST", "/payments", dict(body, confirm_amount_sat=1))
    is_error(st, e, 409, "request_id_reused", "another body under that request id")
    end = a.wait_state(pid, "done")
    check(end.get("state") == "done" and end.get("back_by") is None and end.get("reason") is None and abs((end.get("at") or 0) - time.time()) < 120,
          "the payment is done (%s)" % end)   # its time: kills payapi-made-none
    rec = b.wait_state(inv["id"], "done")
    check(rec.get("direction") == "received" and rec.get("amount_sat") == 250 and rec.get("state") == "done",
          "and received, under its invoice's id (%s)" % rec)
    ledger["a"] -= end.get("total_sat", 0)
    ledger["b"] += 250
    check(sa.saw(b"payments", ma) and sb.saw(b"payments", mb), "both event streams say that payments changed (%s, %s)" %
          (sa.topics(ma), sb.topics(mb)))
    moved_to(webs, ledger, "after the payment")
    st, l = b.call("GET", "/payments")
    check(l["open_invoices"] == [x for x in l["open_invoices"] if x["id"] != inv["id"]] and [x["id"] for x in l["items"]] == [inv["id"]],
          "a paid invoice is a payment, and no longer open (%s)" % l)   # Kills payapi-open-listed
    # a second request id for the same invoice (#463)
    d2 = a.decode(inv["invoice"])
    check(d2.get("can_pay") is False and d2.get("reason") == "already_paid" and d2.get("review_id") is None, "its review again: already_paid (%s)" % d2)
    st, e = a.pcall("POST", "/payments", a.payment(inv["invoice"], d_second))
    is_error(st, e, 409, "already_paid", "a second request id, with a review from before")
    st, e = a.pcall("POST", "/payments", a.payment(inv["invoice"], d_second))
    is_error(st, e, 409, "review_expired", "a review is for one payment", "/review_id")   # Kills payapi-review-kept
    moved_to(webs, ledger, "after the second request ids")
    return body, pid


def moved_to(webs, ledger, what, timeout=20):
    end, got = time.time() + timeout, None
    while time.time() < end:
        got = {n: w.channel().get("balance_sat") for n, w in webs.items()}
        if got == ledger:
            break
        time.sleep(0.2)
    return check(got == ledger, "%s: each member's own amount (%s, %s)" % (what, got, ledger))


def restarted(fac, webs, name, kill=True, extra=()):
    fac.web[name] = webs[name].port = free_port()   # the old port is held a while by the connections of the program before
    fac.restart_member(name, kill=kill, extra=extra)
    return webs[name].sign_in() and webs[name].online()


def racing(webs, ledger):
    """Two requests with their own ids for one invoice, and one request sent twice, each at the same time."""
    a, b = webs["a"], webs["b"]
    inv = b.invoice(170)
    d1, d2 = a.decode(inv["invoice"]), a.decode(inv["invoice"])
    bodies = [a.payment(inv["invoice"], d1), a.payment(inv["invoice"], d2)]
    bodies.append(bodies[0])
    got = [None] * 3
    def one(i):
        got[i] = a.pcall("POST", "/payments", bodies[i])
    ts = [threading.Thread(target=one, args=(i,)) for i in range(3)]
    [t.start() for t in ts]
    [t.join() for t in ts]
    made = {j["id"] for s, j in got if s in (200, 202) and j}
    # Every other one is refused as already paid; the repeat of a request refused so has no review left.
    no = [j.get("code") for s, j in got if s not in (200, 202)]
    check(len(made) == 1 and "already_paid" in no and set(no) <= {"already_paid", "review_expired"},
          "two request ids and a repeat at the same time: one payment (%s)" % got)
    a.wait_state(next(iter(made), ""), "done")
    ledger["a"] -= 170
    ledger["b"] += 170
    moved_to(webs, ledger, "after the race")


def on_the_way(fac, webs, ledger):
    """The host stands still: the payer's payment stays on its way. (A payee that stands still is given up by the host
    within seconds, and the payment comes back.)"""
    a, b = webs["a"], webs["b"]
    inv, whole = b.invoice(300), b.invoice(ledger["a"])
    d = a.decode(inv["invoice"])
    proc = fac.host.proc.p
    proc.send_signal(signal.SIGSTOP)
    try:
        body = a.payment(inv["invoice"], d)
        st, p = a.pcall("POST", "/payments", body)
        check(st == 202 and p["state"] == "pending" and p["total_sat"] == 300 + p["fee_sat"], "a payment while the host stands still: pending (%s %s)" % (st, p))
        pid = p["id"]
        c = a.channel()
        check(c["balance_sat"] == c["can_send_sat"] == ledger["a"] - p["total_sat"] and c["sending_sat"] == p["total_sat"],
              "while it is on its way its amount is not in what can be sent, and is told apart (%s, %s)" % (c, ledger))   # Kills payapi-sending-none
        st, f = a.call("GET", "/status")
        check(f["money"]["can_send_sat"] == c["can_send_sat"], "the status says the same (%s)" % f.get("money"))   # Kills payapi-facts-none
        st, l = a.call("GET", "/payments?state=pending")
        check([x["id"] for x in l["items"]] == [pid], "the list of pending payments (%s)" % l)   # Kills payapi-state-any-row
        short(a.decode(whole["invoice"]), ledger["a"], c["can_send_sat"], "what is on its way cannot be sent again")
        fac.kill(fac.members["a"])
    finally:
        proc.send_signal(signal.SIGCONT)
    fac.web["a"] = a.port = free_port()
    fac.start(fac.members["a"])
    a.sign_in()
    st, l = a.call("GET", "/payments")
    c, x = l["channel"], [x for x in l["items"] if x["id"] == pid]
    check(len(x) == 1 and c and c["sending_sat"] == (x[0]["total_sat"] if x[0]["state"] in ("pending", "stuck") else 0) and
          c["can_send_sat"] + c["sending_sat"] == ledger["a"] - (x[0]["total_sat"] if x[0]["state"] == "done" else 0),
          "after the payer is killed and started: its amount is told once (%s)" % l)
    st, r = a.call("POST", "/payments", {k: v for k, v in body.items() if k != "passphrase"})
    check(st in (200, 202) and r and r["id"] == pid and r.get("replayed") is True, "and its request again: the same payment (%s %s)" % (st, r))
    end = a.wait_state(pid, "done")
    check(end.get("state") == "done", "the host goes on: done (%s)" % end)
    ledger["a"] -= end.get("total_sat", 0)
    ledger["b"] += 300
    b.online()
    moved_to(webs, ledger, "after it")
    check(a.channel()["sending_sat"] == 0 and b.channel()["receiving_sat"] == 0, "and nothing is on its way")   # Kills payapi-sending-done


def crashes(fac, webs, ledger):
    a, b = webs["a"], webs["b"]
    # the payment's save never happens
    inv = b.invoice(120)
    restarted(fac, webs, "a", extra=["--test-crash-before-record", PAYMENT_REC])
    d = a.decode(inv["invoice"])
    body = a.payment(inv["invoice"], d)
    st, p = a.pcall("POST", "/payments", body)
    check(st is None, "a crash just before the payment is saved: no answer (%s %s)" % (st, p))
    fac.members["a"].proc.exit_code()
    restarted(fac, webs, "a")
    check(all(x["amount_sat"] != 120 for x in a.call("GET", "/payments")[1]["items"]), "and no such payment")
    st, e = a.pcall("POST", "/payments", body)
    is_error(st, e, 409, "review_expired", "its request again: the review is gone with the program", "/review_id")
    moved_to(webs, ledger, "after that crash")
    # saved, and never answered
    restarted(fac, webs, "a", extra=["--test-crash-after-record", PAYMENT_REC])
    d = a.decode(inv["invoice"])
    body = a.payment(inv["invoice"], d)
    st, p = a.pcall("POST", "/payments", body)
    check(st is None, "a crash just after it is saved: no answer (%s %s)" % (st, p))
    fac.members["a"].proc.exit_code()
    restarted(fac, webs, "a")
    st, r = a.pcall("POST", "/payments", body)
    check(st in (200, 202) and r and r["amount_sat"] == 120 and r.get("replayed") is True, "its request again tells of it (%s %s)" % (st, r))
    end = a.wait_state((r or {}).get("id"), "done")
    check(end.get("state") == "done", "and it completes, once (%s)" % end)
    ledger["a"] -= 120
    ledger["b"] += 120
    moved_to(webs, ledger, "after it")
    # the invoice's save never happens
    restarted(fac, webs, "b", extra=["--test-crash-before-record", INVOICE_REC])
    n = len(b.call("GET", "/payments")[1]["open_invoices"])
    req = {"request_id": b.rid(), "amount_sat": 133, "expires_in_s": 86400}
    st, i = b.call("POST", "/invoices", req)
    check(st is None, "a crash just before an invoice is saved: no answer (%s %s)" % (st, i))
    fac.members["b"].proc.exit_code()
    restarted(fac, webs, "b")
    check(len(b.call("GET", "/payments")[1]["open_invoices"]) == n, "and no such invoice")
    st, i = b.call("POST", "/invoices", req)
    check(st == 201 and "replayed" not in i, "its request again makes it (%s %s)" % (st, i))
    restarted(fac, webs, "b")
    st, j = b.call("POST", "/invoices", req)
    check(st in (200, 201) and j and j["id"] == i["id"] and j["invoice"] == i["invoice"], "after a restart: the same invoice, the same string (%s %s)" % (st, j))


def old_review(fac, webs, ledger):
    a, b = webs["a"], webs["b"]
    inv = b.invoice(140)
    restarted(fac, webs, "a", extra=["--test-review-ms", "1500"])
    d = a.decode(inv["invoice"])
    time.sleep(1.6)
    st, e = a.pcall("POST", "/payments", a.payment(inv["invoice"], d))
    is_error(st, e, 409, "review_expired", "a review past its time", "/review_id")   # Kills payapi-review-forever
    d = a.decode(inv["invoice"])
    st, e = a.call("POST", "/payments", a.payment(inv["invoice"], d, passphrase=None))
    is_error(st, e, 400, "missing_field", "a fresh one is taken as far as the passphrase", "/passphrase")
    moved(webs, ledger, "an old review")
    restarted(fac, webs, "a")


def lists(fac, webs, ledger):
    a, b = webs["a"], webs["b"]
    inv = a.invoice(160)                                  # the other way: b pays a
    st, p = b.pcall("POST", "/payments", b.payment(inv["invoice"], b.decode(inv["invoice"])))
    check(st == 202, "b pays a (%s %s)" % (st, p))
    b.wait_state((p or {}).get("id"), "done")
    a.wait_state(inv["id"], "done")
    ledger["a"] += 160
    ledger["b"] -= 160
    moved_to(webs, ledger, "after b's payment")
    st, l = a.call("GET", "/payments")
    its = l["items"]
    check(its and its[0]["direction"] == "received" and its[0]["amount_sat"] == 160 and {x["direction"] for x in its} == {"sent", "received"},
          "the newest first, both directions (%s)" % its)
    check([x["at"] for x in its] == sorted((x["at"] for x in its), reverse=True), "in the order of their times")
    sent = a.call("GET", "/payments?direction=sent")[1]["items"]
    recv = a.call("GET", "/payments?direction=received")[1]["items"]
    check(len(sent) + len(recv) == len(its) and all(x["direction"] == "sent" for x in sent) and [x["amount_sat"] for x in recv] == [160],
          "each direction by itself (%s, %s)" % (sent, recv))   # Kills payapi-direction-any-row
    got, cur = [], ""
    for _ in range(len(its) + 2):
        st, pg = a.call("GET", "/payments?limit=2" + cur)
        got += pg["items"]
        if not pg["next_cursor"]:
            break
        cur = "&cursor=" + pg["next_cursor"]
    check([x["id"] for x in got] == [x["id"] for x in its], "page by page, each once (%d, %d)" % (len(got), len(its)))   # Kills payapi-cursor-again
    for q, where in (("?state=open", "?state"), ("?direction=both", "?direction"), ("?limit=0", "?limit"), ("?cursor=pay_nothere", "?cursor")):
        st, e = a.call("GET", "/payments" + q)
        check(st == 400 and (e or {}).get("field") == where, "GET /payments%s: 400 (%s %s)" % (q, st, e))
    for x in its:
        one = a.call("GET", "/payments/" + x["id"])[1]
        check(one == x, "one payment reads as in the list (%s)" % x["id"])


def hostile(webs, ledger):
    a = webs["a"]
    good = bolt11(50, b"plain words")
    bad = [("", "empty"), ("   \n", "empty"), ("lightning:", "empty"), (MARK, "not_an_invoice"), ("lntbs1" + MARK, "not_an_invoice"),
           ("lntbs" + MARK + "\x00\r\n\x1b[2J", "not_an_invoice"), ("<img src=x onerror=" + MARK + ">", "not_an_invoice"),
           (MARK * 300, "not_an_invoice"), (good[:-1] + ("q" if good[-1] != "q" else "p"), "not_an_invoice"), (good[:60], "not_an_invoice"),
           ("\u202e" + good, "not_an_invoice"), (good[:10].upper() + good[10:], "not_an_invoice"),
           (bolt11(50, b"another network", hrp="lnbc"), None), (bolt11(50, b"another network", hrp="lntb"), None),
           (bolt11(50, b"old", at=int(time.time()) - 90000), None)]
    for s, why in bad:
        d = a.decode(s)
        check(d.get("can_pay") is False and d.get("review_id") is None and d.get("reason") is not None and (why is None or d["reason"] == why) and
              " " in str(d.get("message")) and MARK not in json.dumps(d), "%r...: %s (%s)" % (s[:30], why, d))
    for net in ("lnbc", "lntb"):
        d = a.decode(bolt11(50, b"x", hrp=net))
        check(d.get("reason") == "wrong_network" and d.get("amount_sat") is None, "an invoice of another network (%s)" % d)
    check(a.decode(bolt11(50, b"old", at=int(time.time()) - 90000)).get("reason") == "expired", "an invoice past its end: expired")
    notes = [(b"<script>" + MARK.encode() + b"</script>", "<script>%s</script>" % MARK),
             (MARK.encode() + b"\x1b[31m\r\x07\xe2\x80\xaexyz\xff\xfe", MARK + "[31mxyz"),
             (b'"},{"x":"' + MARK.encode() + b"\\", '"},{"x":"%s\\' % MARK)]
    for n, want in notes:
        d = a.decode(bolt11(50, n))
        check(d.get("valid") is True and d.get("note") == {"text": want, "by": "sender", "checked": False}, "a hostile note is text, cleaned, the sender's (%r, %s)" % (n, d))
    d = a.decode(bolt11(50, MARK.encode() + b"y" * 626))
    check(d.get("valid") is False or len(d["note"]["text"]) <= 640, "the longest note (%s)" % d.get("valid"))
    for m, p, raw in (("POST", "/payments/decode", '{"invoice":"%s' % MARK), ("POST", "/payments/decode", '{"invoice":["%s"]}' % MARK),
                      ("POST", "/payments/decode", '{"invoice":"x","%s":1}' % MARK), ("POST", "/payments", '{"request_id":"%s"}' % MARK),
                      ("POST", "/invoices", '{"request_id":"r-1","amount_sat":1e3,"expires_in_s":3600}'),
                      ("POST", "/invoices", '{"request_id":"r-2","amount_sat":99999999999999999999,"expires_in_s":3600}'),
                      ("POST", "/payments/decode", '{"invoice":"%s"}' % (MARK * 20000))):
        st, e = a.call(m, p, raw=raw)
        check(st in (400, 413) and (e is None or " " in str(e.get("message"))), "%s %s %s...: refused (%s %s)" % (m, p, raw[:40], st, e))
    for p in ("/payments/%3Cscript%3E" + MARK, "/invoices/..%2f" + MARK, "/payments/" + "a" * 3000):
        st, e = a.call("GET", p)
        check(st in (400, 404, 414, 431) and "script" not in json.dumps(e), "GET %s...: refused (%s %s)" % (p[:40], st, e))
    st, e = a.call("POST", "/invoices", {"request_id": a.rid(), "amount_sat": 2 ** 53 - 1, "expires_in_s": 3600})
    check(st in (400, 409) and e.get("code") in ("above_receivable", "bad_amount", "bad_value"), "the largest amount (%s %s)" % (st, e))
    moved(webs, ledger, "the hostile calls")


def shut(w, state, what, reason="not_live"):
    """Its channel is there, in `state`, with no amount to send or receive, and the two calls that would use it say so."""
    end, c = time.time() + 20, {}
    while time.time() < end:
        c = w.channel()
        if c.get("state") == state:
            break
        time.sleep(0.2)
    check(c.get("state") == state and c.get("live") is False and c.get("can_send_sat") is None and c.get("can_receive_sat") is None and
          re.fullmatch(r"ch_[0-9a-f]{16}", str(c.get("id"))) is not None, "%s: the channel is there, %s, with nothing to send (%s)" % (what, state, c))
    d = w.decode(bolt11(50, b"plain words"))
    check(d.get("can_pay") is False and d.get("reason") == reason and d.get("params") == {"channel_state": state} and d.get("can_send_sat") is None,
          "%s: a review says the same (%s)" % (what, d))
    st, e = w.call("POST", "/invoices", {"request_id": w.rid(), "amount_sat": 20, "expires_in_s": 3600})
    is_error(st, e, 409, reason, "%s: an invoice" % what)
    check((e or {}).get("params") == {"channel_state": state}, "%s: and why (%s)" % (what, e))
    st, f = w.call("GET", "/status")
    check(st == 200 and f["money"]["can_send_sat"] == 0 and f["money"]["can_receive_sat"] == 0, "%s: the status promises nothing (%s)" % (what, f.get("money")))
    return c


def still_listed(w, before, what, but=()):
    """Every payment of the list `before` is in the list now and answers by its id, as it was (`but`: these ids changed)."""
    now = {x["id"]: x for x in w.call("GET", "/payments?limit=200")[1]["items"]}
    for x in before:
        st, one = w.call("GET", "/payments/" + x["id"])
        check(st == 200 and now.get(x["id"]) == one and (x["id"] in but or one["state"] == x["state"]) and one["amount_sat"] == x["amount_sat"],
              "%s: payment %s is listed and answers (%s %s)" % (what, x["id"], st, one))
    check(len(now) == len(before), "%s: %d payments (%d)" % (what, len(before), len(now)))


def shut_channels(fac, webs, ledger):
    """What a person sees of a channel that pays no more. Kills payapi-shut-hidden, payapi-shut-can-send and, by
    the payments that stay listed, payapi-held-unlisted."""
    a, b = webs["a"], webs["b"]
    # held: a's engine does not start, with one of its payments on its way
    inv = b.invoice(210)
    d = a.decode(inv["invoice"])
    proc = fac.host.proc.p
    proc.send_signal(signal.SIGSTOP)
    try:
        st, p = a.pcall("POST", "/payments", a.payment(inv["invoice"], d))
        check(st == 202 and p["state"] == "pending", "a payment while the host stands still (%s %s)" % (st, p))
        before = a.call("GET", "/payments?limit=200")[1]["items"]
        fac.kill(fac.members["a"])
    finally:
        proc.send_signal(signal.SIGCONT)
    fac.web["a"] = a.port = free_port()
    fac.start(fac.members["a"], ["--test-pay-refuse"])
    a.sign_in()
    shut(a, "held", "the payment engine held")
    still_listed(a, before, "the payment engine held", but=(p["id"],))
    st, one = a.call("GET", "/payments/" + p["id"])
    check(st == 200 and one["state"] == "unknown" and one["reason"] is None and one["channel_state"] == "held",   # Kills payapi-saved-pending
          "the payment nothing follows: unknown, and no failure (%s %s)" % (st, one))
    st, l = a.call("GET", "/payments?state=unknown")
    check(st == 200 and [x["id"] for x in l["items"]] == [p["id"]], "and it is found by that state (%s %s)" % (st, l))
    st, again = a.pcall("POST", "/payments", a.payment(inv["invoice"], a.decode(inv["invoice"])))
    check(st == 409, "it is not paid again meanwhile (%s %s)" % (st, again))
    restarted(fac, webs, "a")
    end = a.wait_state(p["id"], "done")
    check(end.get("state") == "done", "started with its engine: it was paid after all (%s)" % end)
    ledger["a"] -= end.get("total_sat") or 0
    ledger["b"] += 210
    b.online()
    moved_to(webs, ledger, "after it")
    # frozen: its factory fails the gate at a start, with a balance in the channel. The balance is shown, never 0
    before = a.call("GET", "/payments?limit=200")[1]["items"]
    fac.web["a"] = a.port = free_port()
    fac.kill(fac.members["a"])
    fac.start(fac.members["a"], ["--test-gate-failed"])
    a.sign_in()
    c = shut(a, "frozen", "its factory fails the gate")
    check(ledger["a"] > 0 and c.get("balance_sat") == ledger["a"], "what it holds is shown, not what it can send (%s, %s)" % (c, ledger))
    still_listed(a, before, "its factory fails the gate")
    # closing: b asks the host to close its channel
    before = b.call("GET", "/payments?limit=200")[1]["items"]
    full = full_id(fac, "b")
    check(full is not None, "b's channel id in full")
    for q in fac.parties():
        q.proc.send("tip 200000")
    fac.members["b"].proc.send(cmd(CLOSE_REQUEST, (12, bytes.fromhex(full))))
    c = shut(b, "closing", "its close asked")
    check(c.get("balance_sat") in (None, ledger["b"]), "what it holds is never another number (%s)" % c)
    still_listed(b, before, "its close asked")
    # on the chain: its output is spent
    fac.members["b"].proc.send("chain-spend %s 0 %s 1" % (full, "7b" * 32))
    c = shut(b, "on_chain", "its output spent")
    check(c.get("balance_sat") is None, "no amount is given for it, least of all 0 (%s)" % c)
    still_listed(b, before, "its output spent")
    st, l = b.call("GET", "/payments")
    check(all(i.get("channel_state") == "on_chain" and i["state"] == "open" for i in l["open_invoices"]), "its open invoices say so (%s)" % l["open_invoices"])


def full_id(fac, name):
    """The channel's id in full: its funding's txid in the internal order, from the member's log of the opening."""
    m = fac.members[name]
    for f in sorted(os.listdir(fac.logs)):
        if f.startswith(name + "-"):
            text = open(os.path.join(fac.logs, f), encoding="utf-8", errors="replace").read()
            x = re.search(r"node-log chan-opened channel=%s .*?funding=([0-9a-f]{64})" % m.chan, text)
            if x:
                i = bytes.fromhex(x.group(1))[::-1].hex()
                return i if i.startswith(m.chan) else x.group(1) if x.group(1).startswith(m.chan) else None
    return None


def nearly_full(exe, work):
    """A member whose channel has little room left: the edge of what it can receive, with both numbers. Its balance is
    far above the cap of the other tests (pay_live.py's too): set for this alone, and nothing is paid."""
    fac = H.Factory(exe, work, check, [("c", 0)])
    fac.members["c"].opening = 850000
    fac.web = {"c": free_port()}
    w = Web(fac, "c", fac.web["c"])
    try:
        fac.start(fac.host)
        fac.start(fac.members["c"])
        if not (fac.open_channels() and w.sign_in() and w.online()):
            return
        room = w.channel()["can_receive_sat"]
        check(0 < room < 200000, "the room that is left (%d)" % room)
        body = {"request_id": w.rid(), "amount_sat": room + 1, "expires_in_s": 3600}
        st, e = w.call("POST", "/invoices", body)
        is_error(st, e, 409, "above_receivable", "one satoshi above what it can receive")
        check((e or {}).get("params") == {"amount_sat": room + 1, "can_receive_sat": room}, "with both numbers (%s)" % e)
        st, i = w.call("POST", "/invoices", dict(body, request_id=w.rid(), amount_sat=room))
        check(st == 201 and i and i["amount_sat"] == room, "and all of it can be asked for (%s %s)" % (st, i))
    finally:
        fac.stop_all()


def secrets(fac, webs):
    """Nothing hostile, no passphrase and no invoice a page sent is in a log."""
    text = ""
    for f in os.listdir(fac.logs):
        text += open(os.path.join(fac.logs, f), encoding="utf-8", errors="replace").read()
    for p in fac.members:
        for root, _, files in os.walk(fac.folder(fac.members[p])):
            for f in files:
                if f.endswith((".log", ".html", ".txt")):
                    text += open(os.path.join(root, f), encoding="utf-8", errors="replace").read()
    check(len(text) > 1000, "the logs are read (%d)" % len(text))
    check(MARK not in text, "no hostile text in any log")
    check(TEST_PASSPHRASE not in text, "no passphrase in any log")
    check(not [1 for w in webs.values() for x in w.answers if TEST_PASSPHRASE.encode() in x], "nor in any answer")
    check(not [1 for w in webs.values() for x in w.answers if re.search(rb"[\x00-\x08\x0b-\x1f\x7f]", x)], "no raw control byte in any answer")


def main():
    exe, work, part = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3] if len(sys.argv) > 3 else ""
    fac = H.Factory(exe, work, check, [("a", 5000), ("b", 2000)])
    fac.web = {"a": free_port(), "b": free_port()}
    webs = {n: Web(fac, n, p) for n, p in fac.web.items()}
    ledger = dict(fac.ledger)
    try:
        fac.start(fac.host)
        for m in fac.members.values():
            fac.start(m)
        if fac.open_channels() and all(w.sign_in() and w.online() for w in webs.values()):
            moved(webs, ledger, "the amounts at the start")
            if part == "hostile":
                outsiders(webs, ledger)
            inv = invoices(webs)
            d = reviews(fac, webs, ledger, inv)
            body, pid = once(webs, ledger, inv, d)
            racing(webs, ledger)
            if part == "hostile":
                hostile(webs, ledger)
            else:
                restarted(fac, webs, "a")
                st, r = webs["a"].pcall("POST", "/payments", body)
                check(st in (200, 202) and r and r["id"] == pid and r.get("replayed") is True and r["state"] == "done",
                      "after a restart the same request: the same payment (%s %s)" % (st, r))
                on_the_way(fac, webs, ledger)
                crashes(fac, webs, ledger)
                old_review(fac, webs, ledger)
                lists(fac, webs, ledger)
            fac.ledger.update(ledger)
            fac.check_money("at the end")
            fac.no_errors("at the end")
            secrets(fac, webs)
            if part != "hostile":
                shut_channels(fac, webs, ledger)
        else:
            check(False, "the channels are open and both members signed in")
    finally:
        fac.stop_all()
    if part != "hostile":
        nearly_full(exe, work + "-full")
    return check.result("hostile_pay_api" if part == "hostile" else "pay_api", fac.logs)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


if __name__ == "__main__":
    sys.exit(main())
