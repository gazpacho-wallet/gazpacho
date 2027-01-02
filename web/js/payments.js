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

  /* Every channel of GET /payments, the one that pays first. */
  function channels(r) { return r.channel ? [r.channel].concat(r.other_channels || []) : []; }

  /* A channel's amount, or that it cannot be shown: never 0 in its place. */
  function held(c) {
    return c.balance_sat === null ? "Not shown" : [u.number(c.balance_sat), " ", h("small", {}, "sats")];
  }

  /* What a channel is when it does not simply pay, and what follows. */
  function stateNotice(c) {
    var w = W.channelText(c.state);
    return c.state === "live" ? null : h("div", { class: "channel-state", "data-state": c.state }, ui.notice("warn", w[0], w[1]));
  }

  /* ---- the balance ---- */
  function balance(r) {
    var list = channels(r), c = list[0], grid, notes = h("div", {}), pays;
    if (!c) {
      return h("div", { id: "no-channel" }, ui.notice("warn", "You have no channel yet.", "You can pay and receive once you are in a factory that is live."));
    }
    pays = W.channelPays(c.state);
    grid = h("div", { class: "money", id: "channel", "data-state": c.state },
      h("div", {}, h("div", { class: "k" }, "In your channel"),
        h("div", { class: "v", id: "channel-balance" }, held(c)),
        h("div", { class: "x" }, c.balance_sat === null ? "You have a channel. Its amount cannot be shown now."
          : pays && c.can_send_sat !== null ? ["You can send up to ", h("span", { id: "channel-send" }, u.sats(c.can_send_sat)), "."] : "It cannot be sent now.")),
      pays && c.can_receive_sat !== null ? h("div", {}, h("div", { class: "k" }, "You can receive"),
        h("div", { class: "v", id: "channel-receive" }, u.number(c.can_receive_sat), " ", h("small", {}, "sats")),
        h("div", { class: "x" }, "The room left in your channel now.")) : null);
    if (c.sending_sat > 0) notes.appendChild(h("p", { id: "channel-sending" }, u.sats(c.sending_sat) + " on the way out. It is not in the balance above. If a payment fails, its amount comes back."));
    if (c.receiving_sat > 0) notes.appendChild(h("p", { id: "channel-receiving" }, u.sats(c.receiving_sat) + " on the way in. It is not in the balance above until it arrives."));
    u.add(notes, stateNotice(c));
    list.slice(1).forEach(function (o) {
      notes.appendChild(h("div", { class: "card other-channel", "data-state": o.state }, h("h3", {}, "Another channel"),
        h("p", {}, held(o), o.sending_sat > 0 ? " · " + u.sats(o.sending_sat) + " on the way out" : "", o.receiving_sat > 0 ? " · " + u.sats(o.receiving_sat) + " on the way in" : ""),
        stateNotice(o)));
    });
    return h("div", {}, grid, notes);
  }

  /* ---- the payments asked for whose box was closed (H-2: they go on) ----
     Kept in memory until the person has seen how each ended, also over a session that ended meanwhile. */
  var asked = [];         /* each { amount, state: "going", "made", "refused" or "not_known", id, error } */
  function seen(a) { asked = asked.filter(function (x) { return x !== a; }); }
  function askedOne(a) {
    var all = h("a", { href: "#/payments" }, "Your payments");
    return h("div", { class: "asked", "data-state": a.state },
      a.state === "going" ? ui.notice("warn", "Your payment of " + u.sats(a.amount) + " goes on.", ["Closing the box did not stop it. Do not pay this another way. It shows under ", all, " once it is made."])
        : a.state === "made" ? ui.notice("ok", "Your payment of " + u.sats(a.amount) + " was made.", h("a", { href: "#/payment/" + a.id, class: "asked-payment" }, "See how it goes"))
        : a.state === "refused" ? ui.notice("warn", "Your payment of " + u.sats(a.amount) + " was not made.", W.payText(a.error.code, a.error.params))
        : ui.notice("warn", "Gazpacho does not know yet whether your payment of " + u.sats(a.amount) + " was made.", ["Look for it under ", all, ". Do not pay this another way until you have looked."]),
      a.state === "going" ? null : ui.actions(ui.button("OK", function () { seen(a); showAsked(); }, "small")));
  }
  function askedNode() { return h("div", { id: "pay-asked", role: "status" }, asked.map(askedOne)); }
  function showAsked() {
    var old = document.getElementById("pay-asked");
    if (old && old.parentNode) old.parentNode.replaceChild(askedNode(), old);
  }

  /* ---- the list ---- */
  function colour(state) { return state === "done" ? "green" : state === "pending" ? "blue" : "gold"; }
  function row(p) {
    return h("li", { "data-id": p.id, "data-state": p.state },
      h("a", { href: "#/payment/" + p.id }, W.payTitle(p)), " ",
      ui.pill(W.known(W.payStates, p.state), colour(p.state)),
      h("div", { class: "t" }, (p.at ? u.dateTime(p.at) : "Time not known") + (p.direction === "sent" && p.fee_sat ? " · fee " + u.sats(p.fee_sat) : "")));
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
            h("div", { class: "t" }, (!W.channelPays(i.channel_state) ? "Nobody can pay it now. " : i.last_try_failed ? "The last try did not arrive. It can still be paid. " : "Not paid yet. ") + W.dateText(i.expires) + ".")));
        });
        return h("div", {}, h("h1", {}, "Payments"), askedNode(), balance(r),
          r.channel && W.channelPays(r.channel.state) ? ui.actions(h("a", { class: "btn primary", href: "#/pay" }, "Pay"), h("a", { class: "btn", href: "#/receive" }, "Receive")) : null,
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
          var sent = p.direction === "sent", going = p.state !== "done" && p.state !== "failed";
          asked = asked.filter(function (a) { return a.id !== p.id; });      /* seen */
          return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")),
            h("h1", {}, W.payTitle(p)),
            h("p", { id: "payment-state", "data-state": p.state }, ui.pill(W.known(W.payStates, p.state), colour(p.state)), " ",
              h("span", { id: "payment-text" }, W.payStateText(p))),
            p.state === "unknown" && p.channel_state && p.channel_state !== "live" ? stateNotice({ state: p.channel_state }) : null,
            sent ? null : h("p", {}, h("a", { href: "#/invoice/" + p.id, id: "payment-invoice" }, "The invoice it is for")),
            ui.facts([["Amount", u.sats(p.amount_sat)], sent && p.fee_sat !== null ? ["Fee to your host", u.sats(p.fee_sat)] : null,
              sent && p.total_sat !== null ? ["In all", u.sats(p.total_sat)] : null,
              ["When", p.at ? u.dateTime(p.at) : "not known"], going && p.back_by ? [W.known(W.dateKinds, p.back_by.kind), W.when(p.back_by)] : null]));
        });
      });
    }
  };

  /* ---- pay ---- */
  function bill(d, inv, again) {
    var msg = h("div", { id: "pay-msg" }), body, btn, acts;
    /* One request id for this review: pressed again after an answer that got lost, the same payment is asked about
       and never made twice (7.4). */
    body = { request_id: u.requestId(), invoice: inv, review_id: d.review_id, confirm_amount_sat: d.amount_sat, confirm_total_max_sat: d.fee.total_max_sat };
    /* An answer of this bill was lost: it may have been paid. From then on no error says that it was not, whatever a
       later press is refused for; only the payment itself does. */
    var lost = false;
    function refused(e) {
      if (!W.notPaid(e.code)) lost = true;
      return !lost;
    }
    function failed(e) {
      var no = refused(e);
      u.clear(msg);
      u.add(msg, h("div", { class: "notice bad", role: "alert", "data-code": no ? e.code : "unreachable" }, no ? W.payText(e.code, e.params)
        : [W.payText("unreachable"), " ", h("a", { href: "#/payments" }, "Your payments")]));
      /* refused: this review is used, so the button asks for a new look */
      if (no) { u.clear(acts); acts.appendChild(ui.button("Look at it again", again, "primary")); }
    }
    /* The box was closed with the payment under way: the page says that it goes on, and leads to it. */
    function goesOn(answer) {
      var mine = { amount: d.amount_sat, state: "going" };
      asked.push(mine);
      btn.disabled = true;
      showAsked();
      answer.then(function (p) { mine.state = "made"; mine.id = p.id; }, function (e) {
        mine.state = refused(e) ? "refused" : "not_known";
        mine.error = e;
        btn.disabled = false;
        if (btn.isConnected) { seen(mine); failed(e); }
      }).then(function () {
        if (mine.state === "made" && btn.isConnected) gz.app.go("/payment/" + mine.id);
        else showAsked();
      });
    }
    btn = ui.button("Pay " + u.sats(d.amount_sat), function () {
      ui.run(btn, null, function () {
        if (!lost) u.clear(msg);       /* that it may have been paid stays on the page until it is known */
        return ui.askPassphrase({
          title: "Pay " + u.sats(d.amount_sat), button: "Pay", why: "At most " + u.sats(d.fee.total_max_sat) + " leaves your channel. A payment cannot be taken back.",
          going: "Paying. This takes a moment. Closing this box does not stop it.",
          run: function (pass) { return api.call("POST", "/payments", Object.assign({ passphrase: pass }, body)); }
        }).then(function (p) { gz.app.go("/payment/" + p.id); }, function (e) {
          if (e.code === "cancelled") return;
          if (e.code === "still_going") setTimeout(function () { goesOn(e.answer); }, 0);     /* after ui.run has given the button back */
          else failed(e);
        });
      });
    }, "primary");
    btn.id = "pay-now";
    acts = ui.actions(btn);
    return h("section", { class: "card", id: "bill" }, h("h2", {}, "Look before you pay"),
      ui.facts([["Amount", u.sats(d.amount_sat)], ["Fee to your host", u.sats(d.fee.host_fee_sat)], ["At most, in all", u.sats(d.fee.total_max_sat)],
        typeof d.can_send_sat === "number" ? ["You can send", u.sats(d.can_send_sat)] : null, ["To", u.shortHex(d.payee)],
        d.expires_at ? ["Invoice good until", u.when(d.expires_at)] : null, d.back_by ? ["If it does not arrive, back by", W.when(d.back_by)] : null]),
      d.note ? h("div", { id: "pay-note" }, h("p", { class: "small mute" }, "A note from whoever made the invoice. Gazpacho has not checked it:"), h("p", {}, u.quoted(d.note))) : null,
      msg, acts);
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
              if (d.can_pay === true && d.review_id) { out.appendChild(bill(d, inv, function () { go.click(); })); return; }
              out.appendChild(h("div", { class: "notice warn", role: "alert", id: "cannot-pay", "data-code": d.reason || "" },
                h("b", {}, "This cannot be paid."), " ", W.payText(d.reason, d.params), d.amount_sat ? " It asks for " + u.sats(d.amount_sat) + "." : ""));
            });
          });
        });
        gz.app.onLeave(function () { f.input.value = ""; });
        return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")), h("h1", {}, "Pay"), askedNode(), balance(r), h("div", { class: "card" }, form), out);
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
        return h("div", {}, h("p", {}, h("a", { href: "#/payments" }, "All payments")), h("h1", {}, "Receive"), balance(r),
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
              h("span", { id: "invoice-text-state" }, W.invoiceStateText(i))),
            open && !W.channelPays(i.channel_state) && i.channel_state ? stateNotice({ state: i.channel_state }) : null,
            open ? h("div", { class: "card" }, text, ui.actions(copy), h("p", {}, W.dateText(i.expires) + ". Keep Gazpacho open until it is paid.")) : null);
        });
      });
    }
  };

  gz.payments = { look: look, channels: channels, held: held, asked: askedNode };
})();
