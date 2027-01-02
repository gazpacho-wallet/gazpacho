// SPDX-License-Identifier: MIT
/* The channel's balance, pay, receive, and the list of payments
   (spec/local-api.md 17). Calls: GET /payments, GET /payments/{id},
   POST /payments/decode, POST /payments, POST /invoices, GET /invoices/{id}.

   A program that does not serve these calls answers 501 to GET /payments:
   then no link to these screens is shown, and the screens say so. */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, W = gz.words, ui = gz.ui, api = gz.api;

  function absent() {
    return h("div", {}, h("h1", {}, "Payments"),
      h("p", { id: "payments-absent", class: "mute" }, "This build of the program does not make or take payments yet."));
  }

  /* GET /payments, or null where the program does not serve it. The links to these screens follow the answer. */
  function look(query) {
    return api.get("/payments" + (query || "")).then(function (r) { links(true); return r; }, function (e) {
      if (e.code !== "not_in_this_release") throw e;
      links(false);
      return null;
    });
  }
  function links(on) {
    var l = document.querySelectorAll("[data-nav=\"payments\"]"), i;
    for (i = 0; i < l.length; i++) l[i].hidden = !on;
  }

  function orAbsent(fn) {
    return look("?limit=1").then(function (r) { return r ? fn(r) : absent(); });
  }

  /* ---- the balance ---- */
  function balance(c) {
    var grid, notes = h("div", {});
    if (!c) {
      return ui.notice("warn", "You have no channel yet.", "You can pay and receive once you are in a factory that is live.");
    }
    grid = h("div", { class: "money", id: "channel" },
      h("div", {}, h("div", { class: "k" }, "In your channel"),
        h("div", { class: "v", id: "channel-balance" }, u.number(c.balance_sat), " ", h("small", {}, "sats")),
        h("div", { class: "x" }, "You can send up to ", h("span", { id: "channel-send" }, u.sats(c.can_send_sat)), ".")),
      h("div", {}, h("div", { class: "k" }, "You can receive"),
        h("div", { class: "v", id: "channel-receive" }, u.number(c.can_receive_sat), " ", h("small", {}, "sats")),
        h("div", { class: "x" }, "The room left in your channel now.")));
    if (c.sending_sat > 0) notes.appendChild(h("p", { id: "channel-sending" }, u.sats(c.sending_sat) + " on the way out. It is not in the balance above. If a payment fails, its amount comes back."));
    if (c.receiving_sat > 0) notes.appendChild(h("p", { id: "channel-receiving" }, u.sats(c.receiving_sat) + " on the way in. It is not in the balance above until it arrives."));
    if (!c.live) notes.appendChild(ui.notice("warn", "Your channel cannot pay or receive now.", "The amounts are the last ones it had."));
    else if (!c.host_online) notes.appendChild(ui.notice("warn", "Your host is not connected.", "You can pay and receive again when it is back."));
    return h("div", {}, grid, notes);
  }

  /* ---- the list ---- */
  function row(p) {
    var sent = p.direction === "sent";
    return h("li", { "data-id": p.id, "data-state": p.state },
      h("a", { href: "#/payment/" + p.id }, (sent ? "Sent " : "Received ") + u.sats(p.amount_sat)), " ",
      ui.pill(W.known(W.payStates, p.state), p.state === "done" ? "green" : p.state === "pending" ? "blue" : "gold"),
      h("div", { class: "t" }, (p.at ? u.dateTime(p.at) : "Time not known") + (sent && p.fee_sat ? " · fee " + u.sats(p.fee_sat) : "")));
  }

  function more(list, cursor, btnBox, query) {
    u.clear(btnBox);
    if (!cursor) return;
    var btn = ui.button("Show older payments", function () {
      ui.run(btn, btnBox, function () {
        return api.get("/payments?cursor=" + encodeURIComponent(cursor) + query).then(function (r) {
          r.items.forEach(function (p) { list.appendChild(row(p)); });
          more(list, r.next_cursor, btnBox, query);
        });
      });
    });
    btnBox.appendChild(btn);
  }

  var shown = "";        /* "", "sent" or "received": kept while the page is open */
  function filter() {
    var box = h("p", { class: "seg", role: "group", "aria-label": "Which payments" });
    [["", "All"], ["sent", "Sent"], ["received", "Received"]].forEach(function (o) {
      var b = ui.button(o[1], function () { shown = o[0]; gz.app.redraw(); }, "small");
      b.id = "show-" + (o[0] || "all");
      b.setAttribute("aria-pressed", shown === o[0] ? "true" : "false");
      box.appendChild(b);
    });
    return box;
  }

  gz.screens.payments = {
    title: "Payments", nav: "payments", topics: ["payments", "status"],
    render: function () {
      return look(shown ? "?direction=" + shown : "").then(function (r) {
        var list, older, open;
        if (!r) return absent();
        list = h("ul", { class: "log", id: "payment-list" });
        older = h("div", { id: "older" });
        r.items.forEach(function (p) { list.appendChild(row(p)); });
        more(list, r.next_cursor, older, shown ? "&direction=" + shown : "");
        open = h("ul", { class: "log", id: "open-invoices" });
        (r.open_invoices || []).forEach(function (i) {
          open.appendChild(h("li", {}, h("a", { href: "#/invoice/" + i.id }, "Invoice for " + u.sats(i.amount_sat)),
            h("div", { class: "t" }, "Not paid yet. " + W.dateText(i.expires) + ".")));
        });
        return h("div", {}, h("h1", {}, "Payments"), balance(r.channel),
          r.channel ? ui.actions(h("a", { class: "btn primary", href: "#/pay" }, "Pay"), h("a", { class: "btn", href: "#/receive" }, "Receive")) : null,
          open.firstChild ? h("section", { class: "card" }, h("h2", {}, "Waiting to be paid"), open) : null,
          h("section", { class: "card" }, h("h2", {}, "Your payments"), filter(),
            list.firstChild ? list : h("p", { class: "mute" }, "None yet."), older));
      });
    }
  };

  /* ---- one payment ---- */
  gz.screens.payment = {
    title: "Payment", nav: "payments", topics: ["payments"],
    render: function (params) {
      return orAbsent(function () {
        return api.get("/payments/" + params[0]).then(function (p) {
          var sent = p.direction === "sent", going = p.state === "pending" || p.state === "stuck";
          return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")),
            h("h1", {}, (sent ? "Sent " : "Received ") + u.sats(p.amount_sat)),
            h("p", { id: "payment-state", "data-state": p.state }, ui.pill(W.known(W.payStates, p.state), p.state === "done" ? "green" : p.state === "pending" ? "blue" : "gold"), " ",
              W.payStateText(p)),
            ui.facts([["Amount", u.sats(p.amount_sat)], sent ? ["Fee to your host", u.sats(p.fee_sat)] : null, sent ? ["In all", u.sats(p.total_sat)] : null,
              ["When", p.at ? u.dateTime(p.at) : "not known"], going && p.back_by ? [W.known(W.dateKinds, p.back_by.kind), W.when(p.back_by)] : null]));
        });
      });
    }
  };

  /* ---- pay ---- */
  function bill(d, inv) {
    var msg = h("div", { id: "pay-msg" }), body, btn;
    /* One request id for this review: pressed again after an answer that got lost, the same payment is asked about
       and never made twice (7.4). */
    body = { request_id: u.requestId(), invoice: inv, review_id: d.review_id, confirm_amount_sat: d.amount_sat, confirm_total_max_sat: d.fee.total_max_sat };
    btn = ui.button("Pay " + u.sats(d.amount_sat), function () {
      ui.run(btn, null, function () {
        u.clear(msg);
        return ui.askPassphrase({
          title: "Pay " + u.sats(d.amount_sat), button: "Pay", why: "At most " + u.sats(d.fee.total_max_sat) + " leaves your channel. A payment cannot be taken back.",
          run: function (pass) { return api.call("POST", "/payments", Object.assign({ passphrase: pass }, body)); }
        }).then(function (p) { gz.app.go("/payment/" + p.id); }, function (e) {
          if (e.code === "cancelled") return;
          u.add(msg, h("div", { class: "notice bad", role: "alert", "data-code": e.code }, W.payText(e.code, e.params)));
        });
      });
    }, "primary");
    btn.id = "pay-now";
    return h("section", { class: "card", id: "bill" }, h("h2", {}, "Look before you pay"),
      ui.facts([["Amount", u.sats(d.amount_sat)], ["Fee to your host", u.sats(d.fee.host_fee_sat)], ["At most, in all", u.sats(d.fee.total_max_sat)],
        ["You can send", u.sats(d.can_send_sat)], ["To", u.shortHex(d.payee)],
        d.expires_at ? ["Invoice good until", u.when(d.expires_at)] : null, d.back_by ? ["If it does not arrive, back by", W.when(d.back_by)] : null]),
      d.note ? h("div", { id: "pay-note" }, h("p", { class: "small mute" }, "A note from whoever made the invoice. Gazpacho has not checked it:"), h("p", {}, u.quoted(d.note))) : null,
      msg, ui.actions(btn));
  }

  gz.screens.pay = {
    title: "Pay", nav: "payments", topics: [],
    render: function () {
      return orAbsent(function (r) {
        var f = ui.field("Invoice", { rows: "4", autocomplete: "off", autocapitalize: "off", spellcheck: "false", maxlength: "4000" }, "Paste the whole invoice. Nothing is paid until you have seen what it asks and typed your password.");
        var out = h("div", { id: "pay-out" }), go = h("button", { class: "btn primary", type: "submit" }, "Look at it"), form, asked = 0;
        form = h("form", { novalidate: true }, f.wrap, ui.actions(go));
        f.input.addEventListener("input", function () { asked++; u.clear(out); });   /* a review of another text is never left on screen */
        form.addEventListener("submit", function (ev) {
          var inv = f.input.value.trim(), no = ++asked;
          ev.preventDefault();
          ui.run(go, out, function () {
            return api.call("POST", "/payments/decode", { invoice: inv }).then(function (d) {
              if (no !== asked) return;
              if (d.can_pay === true && d.review_id) { out.appendChild(bill(d, inv)); return; }
              out.appendChild(h("div", { class: "notice warn", role: "alert", id: "cannot-pay", "data-code": d.reason || "" },
                h("b", {}, "This cannot be paid."), " ", W.payText(d.reason, d.params), d.amount_sat ? " It asks for " + u.sats(d.amount_sat) + "." : ""));
            });
          });
        });
        gz.app.onLeave(function () { f.input.value = ""; });
        return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")), h("h1", {}, "Pay"), balance(r.channel), h("div", { class: "card" }, form), out);
      });
    }
  };

  /* ---- receive ---- */
  gz.screens.receive = {
    title: "Receive", nav: "payments", topics: [],
    render: function () {
      return orAbsent(function (r) {
        var f = ui.field("Amount in sats", { inputmode: "numeric", autocomplete: "off", maxlength: "12" }, "Whole sats.");
        var sel = h("select", { id: "expires" }, h("option", { value: "3600" }, "1 hour"), h("option", { value: "86400" }, "1 day"), h("option", { value: "604800" }, "7 days"));
        var out = h("div", { id: "receive-out" }), go = h("button", { class: "btn primary", type: "submit" }, "Make an invoice"), form, last = null;
        form = h("form", { novalidate: true }, f.wrap, h("div", { class: "field" }, h("label", { for: "expires" }, "Good for"), sel), ui.actions(go));
        form.addEventListener("submit", function (ev) {
          var n = /^[0-9]{1,12}$/.test(f.input.value.trim()) ? Number(f.input.value.trim()) : 0, key = n + ":" + sel.value;
          ev.preventDefault();
          u.clear(out);
          if (!n) { out.appendChild(ui.notice("warn", "Type an amount.", "Whole sats, 1 or more.")); f.input.focus(); return; }
          if (!last || last.key !== key) last = { key: key, rid: u.requestId() };     /* the same form sent again asks about the same invoice */
          ui.run(go, null, function () {
            return api.call("POST", "/invoices", { request_id: last.rid, amount_sat: n, expires_in_s: Number(sel.value) }).then(function (i) {
              last = null;
              gz.app.go("/invoice/" + i.id);
            }, function (e) {
              if (e.code !== "unreachable" && e.code !== "node_busy" && e.code !== "view_pending") last = null;
              out.appendChild(h("div", { class: "notice bad", role: "alert", "data-code": e.code }, W.payText(e.code, e.params)));
            });
          });
        });
        return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")), h("h1", {}, "Receive"), balance(r.channel),
          ui.notice(null, "Keep the app open.", "A payment arrives only while Gazpacho is open and unlocked."), h("div", { class: "card" }, form), out);
      });
    }
  };

  gz.screens.invoice = {
    title: "Invoice", nav: "payments", topics: ["payments"],
    render: function (params) {
      return orAbsent(function () {
        return api.get("/invoices/" + params[0]).then(function (i) {
          var open = i.state === "open", text = h("textarea", { readonly: true, rows: "5", id: "invoice-text", "aria-label": "Invoice", spellcheck: "false" });
          var copy = ui.button("Copy", function () {
            text.select();
            (navigator.clipboard ? navigator.clipboard.writeText(text.value) : Promise.reject()).then(function () { ui.toast("Copied."); }, function () { ui.toast("Press Ctrl+C to copy the marked text."); });
          }, "primary");
          text.value = i.invoice || "";
          return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")), h("h1", {}, "Invoice for " + u.sats(i.amount_sat)),
            h("p", { id: "invoice-state", "data-state": i.state }, ui.pill(W.known(W.invoiceStates, i.state), i.state === "done" ? "green" : open ? "blue" : "gold"), " ",
              open ? "Send this text to whoever pays you. It can be paid once." : i.state === "done" ? "The amount is in your channel." : ""),
            open ? h("div", { class: "card" }, text, ui.actions(copy), h("p", {}, W.dateText(i.expires) + ". Keep Gazpacho open until it is paid.")) : null);
        });
      });
    }
  };

  gz.payments = { look: look };
})();
