// SPDX-License-Identifier: MIT
/* Hosting: always available, never a mode. Write terms with a live preview,
   open the lobby (the passphrase in the request), follow it, start it early,
   cancel it, remove a seat. Funding is published by the program itself.
   Calls: GET /host/lobbies, GET /wallet, POST /wallet/address, POST /wallet/refresh,
   POST /host/preview, POST /host/lobbies,
   GET /host/lobbies/{id}, POST …/start, POST …/cancel, DELETE …/seats/{seat}. */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, W = gz.words, ui = gz.ui, api = gz.api;

  /* The address last shown here, kept across live redraws: a new one only when asked for. */
  var hostAddress = null;

  function coinsCard(w) {
    var msg = h("div", { id: "host-coins-msg" }), addr = h("div", { id: "host-address" });
    function show(a) {
      u.clear(addr);
      u.add(addr, [h("pre", { class: "addr" }, a), h("p", { class: "small mute" }, "A new address each time you ask. Send only Signet test coins to it.")]);
    }
    if (hostAddress) show(hostAddress);
    var get = ui.button("Show an address to receive coins", function () {
      var b = this;
      ui.run(b, msg, function () {
        return api.call("POST", "/wallet/address", {}).then(function (r) { hostAddress = r.address; show(r.address); });
      });
    });
    get.id = "host-address-get";
    var again = ui.button("Check again", function () {
      var b = this;
      ui.run(b, msg, function () {
        /* the program reads its coins again; the figures come with the next redraw */
        return api.call("POST", "/wallet/refresh", {}).then(function () {
          return new Promise(function (ok) { setTimeout(ok, 2000); });
        }).then(function () { gz.app.redraw(); });
      });
    });
    again.id = "check-again";
    return h("section", { class: "card", id: "host-coins", "data-free-sat": String(w.free_sat || 0) }, h("h2", {}, "Coins for hosting"), ui.facts([
      ["On chain and free", u.sats(w.free_sat)],
      ["Set aside for lobbies you host", u.sats(w.set_aside_sat), "Free again if the lobby is cancelled."]
    ]), w.chain_view === "in_doubt" ? ui.notice("warn", "These figures may be old.", "The chain view is in doubt.") : null,
    h("p", { class: "small mute" }, "To host you need test coins in this wallet. New coins show after a new block, or when you check again."),
    addr, msg, ui.actions(get, again));
  }

  gz.screens.host = {
    title: "Hosting", nav: "host", topics: ["host_lobby", "status", "wallet"],
    render: function () {
      return Promise.all([api.get("/host/lobbies"), api.get("/wallet")]).then(function (r) {
        var lobbies = r[0].items || [], w = r[1], ul = h("ul", { class: "log", id: "hosted" });
        lobbies.forEach(function (l) {
          ul.appendChild(h("li", {}, h("a", { href: "#/host/lobby/" + l.id }, u.quoted(l.name)), " ",
            ui.pill(W.known(W.stages, l.stage), l.stage === "active" ? "green" : "blue"),
            h("div", { class: "t" }, u.number(l.counts.ready) + " ready of " + u.number(l.terms.outer.target) + "; minimum " + u.number(l.terms.outer.minimum) + ".")));
        });
        return h("div", {},
          h("h1", {}, "Hosting"),
          h("p", { class: "lead" }, "Every wallet can host. You write the terms, members join, and you fund the factory; members bring no coins. Hosting needs the app to stay open until the factory is live."),
          coinsCard(w),
          h("section", { class: "card" }, h("h2", {}, "My lobbies"),
            lobbies.length ? ul : h("p", { class: "mute" }, "You host no lobby yet."),
            ui.actions(h("a", { class: "btn primary", href: "#/host/new", id: "write-terms" }, "Write terms for a lobby"))));
      });
    }
  };

  /* ---- write terms ---- */
  var draftState = null;     /* what is typed, kept while the screen is redrawn or revisited */
  var openRid = {};          /* request id per previewed draft (7.4) */

  function defaults() {
    return { name: "", description: "", target: 4, minimum: 3, hours: 6, channel_sat: 500000, lifetime_blocks: 4752, winddown_blocks: 432,
      fee_now: 1000, fee_min: 500, fee_max: 1500, base_msat: 1000, ppm: 500, deadline_at: Math.floor(Date.now() / 1000) + 6 * 3600 };
  }

  function draftOf(d) {
    return {
      name: d.name, description: d.description, profile: "standard",
      target: d.target, minimum: d.minimum, deadline_at: d.deadline_at, on_shortfall: "cancel",
      ready_window_ms: 60000, signing_budget_ms: 600000, step_timeout_ms: 60000,
      lifetime_blocks: d.lifetime_blocks, winddown_blocks: d.winddown_blocks,
      channel_sat: d.channel_sat, tree_feerate_sat_per_kvb: 100, shape: "default",
      joining_fee_sat: { now: d.fee_now, min: d.fee_min, max: d.fee_max },
      fee_base_msat: { now: d.base_msat, min: d.base_msat, max: d.base_msat },
      fee_ppm: { now: d.ppm, min: d.ppm, max: d.ppm },
      listed: true, switches: { names: false, chat: false, rule_requests: false },
      reserved: { spare_liquidity_sat: null, receiving_room_fee_ppm: null, admission: null, newcomer_seats_pct: null, invitation_only: null, move_window: null }
    };
  }

  gz.screens.hostNew = {
    title: "Write terms", nav: "host", topics: [],
    render: function () {
      var d = draftState || (draftState = defaults()), last = null, seq = 0, timer = null;
      var out = h("div", { id: "preview" }), msg = h("div", {});
      var open = h("button", { type: "submit", class: "btn primary", id: "open-lobby", disabled: true }, "Sign and open the lobby");
      var form = h("form", { novalidate: true, class: "mine" }, h("h2", {}, "The terms you set"));

      function num(key, label, unit, hint) {
        var f = ui.field(label, { type: "number", inputmode: "numeric", min: 0, step: 1, value: d[key], "data-key": key }, hint);
        f.input.addEventListener("input", function () {
          d[key] = /^\d+$/.test(f.input.value.trim()) ? Number(f.input.value.trim()) : 0;
          if (key === "hours") d.deadline_at = Math.floor(Date.now() / 1000) + d.hours * 3600;
          later();
        });
        if (unit) f.wrap.appendChild(h("span", { class: "unit" }, unit));
        return f.wrap;
      }
      function text(key, label, rows) {
        var f = ui.field(label, { type: "text", rows: rows || null, autocomplete: "off", value: rows ? null : d[key], "data-key": key });
        if (rows) f.input.value = d[key];
        f.input.addEventListener("input", function () { d[key] = f.input.value; later(); });
        return f.wrap;
      }
      function later() {
        open.disabled = true;
        clearTimeout(timer);
        timer = setTimeout(preview, 350);
      }
      function preview() {
        var mine = ++seq, draft = draftOf(d);
        api.call("POST", "/host/preview", draft).then(function (p) {
          var probs = h("ul", {}), cannot = h("ul", {});
          if (mine !== seq) return;
          last = { draft: draft, preview: p };
          (p.problems || []).forEach(function (pr) { probs.appendChild(h("li", { "data-problem": pr.code }, W.known(W.problems, pr.code))); });
          (p.cannot_open_because || []).forEach(function (c) { cannot.appendChild(h("li", { "data-cannot": c }, W.known(W.cannotOpen, c))); });
          u.clear(out);
          u.add(out, [
            (p.problems || []).length ? h("div", { class: "notice bad" }, h("b", {}, "The terms have problems."), probs) : null,
            h("section", { class: "card" }, h("h2", {}, "What it takes from this wallet"), ui.facts([
              ["Funding if it starts at the minimum", u.sats(p.funding_at_minimum_sat), p.covers && p.covers.minimum ? "This wallet covers it." : "This wallet does not cover it."],
              ["Funding if it starts at the target", u.sats(p.funding_at_target_sat), p.covers && p.covers.target ? "This wallet covers it. This amount is set aside when you open." : "This wallet does not cover it."],
              ["Chain fee, about", u.sats(p.chain_fee_estimate_sat)],
              ["On chain and free now", u.sats(p.wallet_free_sat)]
            ]), ui.dates((p.dates || []).concat(p.host_deadlines || []))),
            p.as_members_see_it ? ui.terms(p.as_members_see_it, "As members will see it") : null,
            p.can_open ? ui.notice("ok", "These terms can be opened.") : h("div", { class: "notice warn", id: "cannot-open" }, h("b", {}, "This lobby cannot be opened yet."), cannot)]);
          open.disabled = !p.can_open;
        }, function (e) {
          if (mine !== seq) return;
          u.clear(out);
          u.add(out, ui.error(e));
        });
      }

      u.add(form, [
        text("name", "Lobby name"), text("description", "A note for members (shown as your words)", 2),
        num("target", "Target: start at once when this many are ready", "members"),
        num("minimum", "Minimum: start at the deadline with at least this many", "members"),
        num("hours", "Closes in", "hours", "If fewer than the minimum are ready then, the lobby is cancelled and nothing is signed."),
        num("channel_sat", "Channel size for each member", "sats"),
        num("lifetime_blocks", "Factory life", "blocks"),
        num("winddown_blocks", "Wind-down after the life", "blocks", "After the life and this, your coins come back to you by your timeouts. In Slice 1 members are owed nothing. 1 to 52,560; 432 is about 3 days."),
        num("fee_min", "Joining fee, lowest you may set", "sats"), num("fee_now", "Joining fee now", "sats"), num("fee_max", "Joining fee, highest you may set", "sats"),
        num("base_msat", "Payment fee, fixed part", "msat"), num("ppm", "Payment fee, share", "per million"),
        msg, ui.actions(open)]);

      form.addEventListener("submit", function (ev) {
        var snap = last;
        ev.preventDefault();
        if (!snap || !snap.preview.can_open) return;
        u.clear(msg);
        if (!openRid[snap.preview.draft_digest]) openRid[snap.preview.draft_digest] = u.requestId();
        ui.askPassphrase({
          title: "Sign and open this lobby?",
          why: "Opening sets aside " + u.sats(snap.preview.funding_at_target_sat) + ", the funding at the target. It is your consent to spend up to that amount when the lobby starts: the program then publishes the funding by itself, once every member's signed tree is complete and checked. Type your password to open.",
          button: "Sign and open",
          run: function (pass) {
            return api.call("POST", "/host/lobbies", { request_id: openRid[snap.preview.draft_digest], draft: snap.draft, draft_digest: snap.preview.draft_digest,
              confirm_funding_sat: snap.preview.funding_at_target_sat, passphrase: pass });
          }
        }).then(function (lobby) {
          delete openRid[snap.preview.draft_digest];
          draftState = null;
          ui.toast("The lobby is open.");
          gz.app.refreshStatus(false);
          gz.app.go("/host/lobby/" + lobby.id);
        }, function (e) {
          if (e.code !== "node_busy" && e.code !== "view_pending" && e.code !== "request_in_progress" && e.code !== "unreachable" && e.code !== "node_stopped" && e.code !== "cancelled") delete openRid[snap.preview.draft_digest];
          u.add(msg, ui.error(e));
          if (e.code === "draft_changed" || e.code === "confirm_mismatch") preview();
        });
      });

      preview();
      return Promise.resolve(h("div", {},
        h("p", { class: "crumb" }, h("a", { href: "#/host" }, "Hosting")),
        h("h1", {}, "Write terms"),
        h("p", { class: "lead" }, "These become the lobby's signed terms. Once opened, they cannot change: the joining fee can move only inside the range you set, and only until the ready check."),
        h("div", { class: "cols" }, h("div", {}, form), out)));
    }
  };

  /* ---- my lobby ---- */
  /* SC-9, the host's view of a stuck funding (15.7): the waiting status with
     its deadline, date first; "Speed up" adds a child on the change (CPFP),
     never a replacement, after a preview; kind B (a fresh sign-in). */
  var speed = {};            /* per lobby: { open, rate, preview } across live redraws */
  function stuck(l) {
    var wt = l.waiting, su = l.speed_up || {}, st = speed[l.id] || (speed[l.id] = { open: false, rate: null, preview: null });
    var box = h("div", { id: "speed-msg" }), by = wt.deadline ? W.when(wt.deadline) : "in " + u.plural(wt.ends_in_blocks, "block");
    var cls = wt.level === "red" ? " bad" : wt.level === "amber" ? " warn" : "";
    if (wt.spend_back === "sent") {
      return h("div", { class: "notice warn", id: "waiting", "data-level": wt.level }, "The deadline passed. Gazpacho sent the spend-back" +
        (wt.spend_back_txid ? " (" + u.shortHex(wt.spend_back_txid) + ")" : "") + "; it is not confirmed yet. The lobby has not ended until it is. Gazpacho sends it again each block.");
    }
    if (wt.spend_back === "done") {
      return h("div", { class: "notice", id: "waiting", "data-level": wt.level }, "Funding not confirmed by the deadline. Gazpacho spent its coins back to this wallet" +
        (wt.spend_back_txid ? " (" + u.shortHex(wt.spend_back_txid) + ")" : "") + ". The lobby ended; nothing was signed again.");
    }
    function satVb(k) { return String(k / 1000); }
    /* 15.7.1: the facts first, in plain words, so the host sees why it waits */
    var parts = [h("p", { id: "funding-facts" }, "Funding is waiting: " + u.plural(wt.waited_blocks, "block") +
      (typeof wt.rate_sat_per_kvb === "number" ? ", paying " + satVb(wt.rate_sat_per_kvb) + " sat/vB" : "") +
      (typeof wt.network_rate_sat_per_kvb === "number" ? ", the network wants about " + satVb(wt.network_rate_sat_per_kvb) + " sat/vB" : "") + ". ",
      h("b", {}, "Deadline " + by + "."), " The lobby ends in " + u.plural(wt.ends_in_blocks, "block") + " if it does not confirm.")];
    if (wt.stuck) parts.push(h("p", { id: "stuck" }, wt.stuck_rule === "below_network_rate"
      ? "It is stuck: it pays less than the network asks now."
      : "It is taking longer than usual."));
    if (wt.level === "red") parts.push(h("p", {}, "If it is not confirmed by then, Gazpacho spends its coins back to this wallet by itself, so the lobby ends."));
    if (su.child) {
      parts.push(h("p", { id: "sped-up" }, "Sped up: an extra transaction (" + u.shortHex(su.child.txid) + ") pays " + u.sats(su.child.fee_sat) +
        " so both pay " + satVb(su.child.package_rate_sat_per_kvb) + " sat/vB together. The funding itself did not change."));
    }
    if (su.handle !== "change") {
      parts.push(h("p", { id: "no-handle" }, "This funding cannot be sped up: it has no change Gazpacho can spend. It confirms when fees fall; if not by the deadline, the lobby ends, the members are released and the coins come back to this wallet."));
    } else if (!su.available) {
      parts.push(h("p", { id: "no-speed-up" }, su.unavailable === "signer_purpose_pending"
        ? "Speeding up is not in this build yet. The funding confirms when fees fall; if not by the deadline, the lobby ends and the coins come back."
        : "Nothing to speed up now."));
    } else if (!st.open) {
      parts.push(ui.actions(ui.button(su.child ? "Speed up more" : "Speed up", function () {
        st.open = true;
        st.rate = typeof su.lowest_rate_sat_per_kvb === "number" ? satVb(su.lowest_rate_sat_per_kvb) : "";
        gz.app.redraw();
      })));
    } else {
      var fld = ui.field("Rate for both transactions together, sat/vB", { type: "text", inputmode: "decimal", value: st.rate || "", id: "speed-rate" },
        "At most " + satVb(su.ceiling_sat_per_kvb) + " sat/vB (ten times the funding's own rate).");
      fld.input.addEventListener("input", function () { st.rate = fld.input.value; st.preview = null; });
      var look = ui.button("Preview", function () {
        var v = Math.round(Number(String(st.rate || "").replace(",", ".")) * 1000);
        ui.run(look, box, function () {
          if (!(v > 0)) return Promise.reject({ code: "bad_value" });
          return api.call("POST", "/host/lobbies/" + l.id + "/speed-up/preview", { fee_rate_sat_per_kvb: v }).then(function (p) {
            st.preview = p;
            st.rid = u.requestId();
            gz.app.redraw();
          });
        });
      });
      parts.push(fld.wrap, ui.actions(look, ui.button("Not now", function () { speed[l.id] = null; gz.app.redraw(); })));
      if (st.preview) {
        var pv = st.preview, go = ui.button("Pay " + u.sats(pv.child_fee_sat) + " to speed up", function () {
          ui.run(go, box, function () {
            return api.act("POST", "/host/lobbies/" + l.id + "/speed-up", { request_id: st.rid, preview_id: pv.preview_id, confirm_fee_sat: pv.child_fee_sat },
              { why: "Speeding up pays a fee from this wallet, so Gazpacho asks for your password again." }).then(function (r) {
              speed[l.id] = null;
              ui.toast(r && r.sent === "refused"
                ? "The extra transaction was kept but the network refused it for now; Gazpacho sends it again each block."
                : "Sped up: an extra transaction (" + u.shortHex(r && r.child_txid || "") + ") paying " + u.sats(r && r.child_fee_sat || pv.child_fee_sat) + " was sent with the funding.");
              gz.app.redraw();
            });
          });
        }, "primary");
        parts.push(h("div", { class: "notice", id: "speed-preview" }, "Costs " + u.sats(pv.child_fee_sat) + ": an extra transaction so both transactions together pay " +
          satVb(pv.package_rate_sat_per_kvb) + " sat/vB. It spends this wallet's change" + (typeof pv.change_sat === "number" ? " of " + u.sats(pv.change_sat) : "") +
          " and returns the rest to it." + (pv.replaces_child_txid ? " It replaces the extra transaction sent before." : "") + " The funding itself does not change, so what the members signed still holds."), ui.actions(go));
      }
    }
    parts.push(box);
    return h("div", { class: "notice" + cls, id: "waiting", "data-level": wt.level }, parts);
  }

  gz.screens.hostLobby = {
    title: "My lobby", nav: "host", topics: ["host_lobby", "status", "factory"],
    render: function (params) {
      var id = params[0];
      return api.get("/host/lobbies/" + id).then(function (l) {
        var msg = h("div", { id: "host-msg" }), o = l.terms.outer, open = l.stage === "open";
        var start = h("button", { type: "button", class: "btn primary", id: "start", disabled: !l.can_start_now }, "Start now");
        var cancel = h("button", { type: "button", class: "btn danger", id: "cancel" }, "Cancel this lobby");
        var seats = h("tbody", {}), anyLeft = false;

        start.addEventListener("click", function () {
          ui.run(start, msg, function () {
            return gz.acting("start:" + id, function (rid) {
              return api.act("POST", "/host/lobbies/" + id + "/start", { request_id: rid, confirm_funding_max_sat: l.funding.set_aside_sat },
                { why: "Starting early runs the ready check now and leads to spending up to " + u.sats(l.funding.set_aside_sat) + ", so Gazpacho asks for your password." });
            }).then(function () { ui.toast("The ready check is running."); gz.app.refreshStatus(false); gz.app.redraw(); });
          });
        });
        cancel.addEventListener("click", function () {
          ui.confirm({ title: "Cancel this lobby?", body: h("p", {}, "Members are told, nothing is signed, and the coins set aside are free again."), yes: "Cancel the lobby", no: "Keep it", danger: true }).then(function (yes) {
            if (!yes) return;
            ui.run(cancel, msg, function () {
              return gz.acting("cancel:" + id, function (rid) { return api.act("POST", "/host/lobbies/" + id + "/cancel", { request_id: rid }); })
                .then(function () { ui.toast("The lobby is cancelled."); gz.app.refreshStatus(false); gz.app.redraw(); });
            });
          });
        });

        (l.seats || []).forEach(function (s) {
          var rm = null;
          if (s.state === "left") anyLeft = true;
          if (s.can_remove) {
            rm = h("button", { type: "button", class: "btn small", "data-remove": s.seat }, "Remove");
            rm.addEventListener("click", function () {
              ui.confirm({ title: "Remove this member?", body: h("p", {}, "The member is told, with your removal signed. Only possible before the ready check."), yes: "Remove", danger: true }).then(function (yes) {
                if (!yes) return;
                ui.run(rm, msg, function () {
                  return gz.acting("seat:" + s.seat, function (rid) {
                    return api.act("DELETE", "/host/lobbies/" + id + "/seats/" + s.seat, { request_id: rid, confirm_seat: s.seat },
                      { why: "Removing a member changes who the lobby signs with, so Gazpacho asks for your password." });
                  }).then(function () { ui.toast("The member was removed."); gz.app.redraw(); });
                });
              });
            });
          }
          seats.appendChild(h("tr", { "data-seat-state": s.state }, h("th", { scope: "row" }, u.quoted(s.name)), h("td", {}, W.known(W.seats, s.state)), h("td", {}, rm)));
        });

        return h("div", { id: "host-lobby", "data-stage": l.stage },
          h("p", { class: "crumb" }, h("a", { href: "#/host" }, "Hosting")),
          h("h1", {}, u.quoted(l.name)),
          h("p", {}, ui.pill(W.known(W.stages, l.stage), l.stage === "active" ? "green" : "blue"), " ", ui.pill("You host", "gold")),
          h("section", { class: "card" }, h("h2", {}, "The start"),
            h("p", { id: "host-counts" }, h("b", {}, u.number(l.counts.ready) + " ready of " + u.number(o.target) + ". "), "Minimum " + u.number(o.minimum) + "."),
            h("p", {}, "The lobby starts by itself: at once when the target is ready, or at the deadline with the minimum or more. Below the minimum at the deadline, it is cancelled. You do not need to press anything."),
            open && !l.can_start_now ? h("p", { class: "small mute", id: "start-off" }, "Start now is off: " +
              ((l.start_blocked_by || []).indexOf("below_minimum") >= 0 ? "fewer than the minimum are ready." : (l.start_blocked_by || []).join(", ") + ".")) : null,
            open && l.can_start_now ? ui.notice("ok", "Enough members are ready.", "You can start now, or let it start by itself.") : null,
            msg, open ? ui.actions(start, cancel) : null),
          l.round ? h("section", { class: "card", id: "host-round" }, h("h2", {}, "The signing"),
            h("p", {}, h("b", {}, W.known(W.hostRounds, l.round.state) + ". "), u.number(l.round.answered) + " of " + u.number(l.round.of) + " members have answered." +
              (l.round.silent ? " " + u.count(l.round.silent, "member is", "members are") + " silent: the app's own observation, not proof." : "")),
            h("p", { class: "small mute" }, "Funding comes last. The app never signs the funding before every member's signed tree is complete and checked.")) : null,
          h("section", { class: "card", id: "host-funding" }, h("h2", {}, "Funding"), ui.facts([
            ["Needed at the minimum", u.sats(l.funding.needed_at_minimum_sat)],
            ["Needed at the target", u.sats(l.funding.needed_at_target_sat)],
            ["Set aside", u.sats(l.funding.set_aside_sat)],
            ["On chain and free", u.sats(l.funding.wallet_free_sat)],
            l.funding_tx ? ["Funding transaction", W.known(W.funding, l.funding_tx.state) + ", " + u.number(l.funding_tx.confirmations) + " of " + u.number(l.funding_tx.needed) + " confirmations", "Published by the app itself. " + u.shortHex(l.funding_tx.txid)] : null
          ]), l.waiting ? stuck(l) : null,
          l.factory_id ? h("p", {}, h("a", { class: "btn", href: "#/factory/" + l.factory_id }, "Open the factory")) : null),
          h("section", { class: "card" }, h("h2", {}, "Seats"),
            (l.seats || []).length ? h("div", { class: "tablewrap" }, h("table", { id: "seats" },
              h("thead", {}, h("tr", {}, h("th", { scope: "col" }, "Member"), h("th", { scope: "col" }, "Seat"), h("th", { scope: "col" }, h("span", { class: "sr" }, "Action")))), seats))
              : h("p", { class: "mute" }, "Nobody has joined yet."),
            l.counts.ready > (l.seats || []).length ? h("p", { class: "small mute" }, "Showing " + u.number((l.seats || []).length) + " of " + u.number(l.counts.ready) + " seats.") : null,
            anyLeft ? ui.notice("", "A member left at its own check.", "Its app refused before sending any signature, as it does when the offer is outside its conditions. Nothing was signed with it; the lobby went back to Open.") : null),
          ui.terms(l.terms, "The terms you signed"));
      });
    }
  };
})();
