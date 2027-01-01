// SPDX-License-Identifier: MIT
/* Finding a lobby and joining it; the waiting view; the signing moment and
   its refusals. Calls: POST /discovery/query, GET /discovery/queries/{id},
   GET /lobbies, GET /lobbies/{id}, POST …/join, PUT …/ready, POST …/leave. */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, W = gz.words, ui = gz.ui, api = gz.api;
  var draftHost = "";          /* what is typed in "add a host", kept across live redraws */
  /* The last query's outcome, shown until the next one: a function that builds the
     message. One element shared by the redraws would be moved out of the page on
     screen by an older redraw that ends after a newer one, and be lost with it. */
  var queryNote = null;
  var rids = {};               /* request ids, kept until their call has an outcome (7.4) */

  /* The same request id is sent again after "node busy" or a lost connection,
     so a retry can never act twice; any other outcome ends the id. The key
     names the body too (the digest, ready or not), so a kept id is never sent
     with a different body, which the program refuses (7.4). */
  function acting(key, send) {
    if (!rids[key]) rids[key] = u.requestId();
    gz.app.busy++;            /* no live redraw under a call in flight: its outcome must stay on screen */
    return send(rids[key]).then(function (r) {
      gz.app.busy = Math.max(0, gz.app.busy - 1);
      delete rids[key];
      return r;
    }, function (e) {
      gz.app.busy = Math.max(0, gz.app.busy - 1);
      if (e.code !== "node_busy" && e.code !== "view_pending" && e.code !== "request_in_progress" && e.code !== "unreachable" && e.code !== "node_stopped" && e.code !== "cancelled") delete rids[key];
      throw e;
    });
  }
  gz.acting = acting;

  /* The node-wide signing setting (14.3); at_join when it cannot be read, so the
     page asks for the passphrase rather than promise signing it may not do. */
  function signingSetting() {
    return api.get("/signing").catch(function () { return { member_signing: "at_join" }; });
  }
  function atJoin(sg) { return !sg || sg.member_signing !== "auto"; }

  /* A seat is locked (14.3 rule 3) while the status holds unlock_to_take_part for it. */
  function lockedIds() {
    var s = gz.app.status || {}, ids = [];
    (s.attention || []).forEach(function (a) {
      if (a.code === "unlock_to_take_part" && a.lobby_id && ids.indexOf(a.lobby_id) < 0) ids.push(a.lobby_id);
    });
    return ids;
  }

  /* Ready with the passphrase, asked in a dialog and emptied as soon as it is sent (12.7). */
  function readyWithPassphrase(l, title) {
    return ui.askPassphrase({
      title: title, button: "Mark ready", why: W.signing.at_join,
      run: function (pass) {
        return acting("ready:" + l.id + ":true:" + l.terms.current.digest, function (rid) {
          return api.act("PUT", "/lobbies/" + l.id + "/ready", { request_id: rid, ready: true, seen_current_digest: l.terms.current.digest, passphrase: pass });
        });
      }
    });
  }

  /* "Mark ready in all" (14.4 rule 7), after review M1. The digest sent for
     each lobby is the one drawn on this screen, beside that lobby's terms. A
     lobby whose values moved since the seat readied is listed with the change
     and left out; a change after the drawing is refused by the program
     (terms_changed) and listed the same way. One request id per press, kept
     after node busy, so a retry is a replay (7.4). */
  function changeText(tc) {
    return (tc && tc.changes || []).map(function (c) {
      return W.known(W.fitTerms, c.term) + " from " + ui.value(c.from) + " to " + ui.value(c.to);
    }).join("; ");
  }

  function readyAll(locked) {
    var msg = h("div", { id: "ready-all-msg" }), list = h("ul", { class: "log", id: "locked-list" }), send = [], key;
    var btn = h("button", { type: "button", class: "btn primary", id: "ready-all" }, "Mark ready in all");
    if (!locked.length) return null;
    locked.forEach(function (l) {
      var moved = !!l.terms_change && l.terms_change.effect !== "still_fits", r = l.terms.ranges || {};
      if (!moved) send.push({ lobby_id: l.id, seen_current_digest: l.terms.current.digest });
      list.appendChild(h("li", { "data-lobby": l.id, "data-moved": moved ? "yes" : "no" },
        h("a", { href: "#/lobby/" + l.id }, u.quoted(l.name)), " ",
        moved ? h("span", { class: "moved" }, "Left out: the terms changed since you readied (" + changeText(l.terms_change) + "). Review them in the lobby.")
          : h("span", { class: "mute" }, "Joining fee " + ui.value(r.joining_fee_sat) + " sats, a channel of " + u.sats(l.terms.outer.channel_sat) + ".")));
    });
    key = "ready-all:" + send.map(function (x) { return x.lobby_id + "=" + x.seen_current_digest; }).join(",");
    btn.disabled = !send.length;
    btn.addEventListener("click", function () {
      ui.run(btn, msg, function () {
        return ui.askPassphrase({
          title: "Mark ready in all", button: "Mark ready", why: W.signing.at_join,
          run: function (pass) {
            return acting(key, function (rid) { return api.call("POST", "/lobbies/ready", { request_id: rid, passphrase: pass, lobbies: send }); });
          }
        }).then(function (r) {
          var ok = 0, bad = [];
          (r && r.results || []).forEach(function (x) {
            var code = x.error && x.error.code;
            if (x.status === 202) { ok++; return; }
            bad.push(h("li", { "data-lobby": x.lobby_id, "data-code": code || "error" },
              h("a", { href: "#/lobby/" + x.lobby_id }, String(x.lobby_id)), ": ",
              code === "terms_changed" ? "not readied: the terms changed since this page was drawn. Review them in the lobby." : W.errorText(x.error || {})));
          });
          ui.toast("Ready again in " + u.plural(ok, "lobby").replace("lobbys", "lobbies") + ".");
          gz.app.refreshStatus(false).then(function () { gz.app.redraw(); });
          if (bad.length) {
            /* a live redraw may have replaced the card meanwhile: write to the one on screen, kept over redraws */
            var box = msg.isConnected ? msg : document.getElementById("ready-all-msg") || msg;
            u.add(box, [ui.notice("warn", "Some lobbies were not readied."), h("ul", { id: "ready-all-left" }, bad)]);
            box.setAttribute("data-keep", "");
          }
        });
      });
    });
    return h("section", { class: "card", id: "locked-seats" }, h("h2", {}, "Locked seats"),
      h("p", {}, u.plural(locked.length, "seat") + " of yours " + (locked.length === 1 ? "is" : "are") + " locked. " + W.LOCKED_SEAT),
      list, msg, ui.actions(btn));
  }

  function failing(fit) {
    return (fit && fit.rows ? fit.rows : []).filter(function (r) { return r.result === "fails" || r.result === "fits_now_only"; }).map(function (r) {
      if (r.term === "host_reserve_sat") return W.reserveText(r.yours, r.offered);
      if (r.term === "min_host_rate_sat_per_kvb") return W.hostRateText(r.offered, r.yours);
      if (r.term === "claim_delay_blocks") return W.claimDelayText(r.offered, r.yours);
      return W.known(W.fitTerms, r.term) + ": the lobby offers " + ui.value(r.offered) + "; your limit is " + ui.value(r.yours) + ".";
    });
  }

  /* The join rule's row (local-api.md 13.4): the host's rate is under the network's minimum; no setting changes it. */
  function lowHostRate(fit) {
    return (fit && fit.rows ? fit.rows : []).filter(function (r) { return r.term === "min_host_rate_sat_per_kvb" && r.result === "fails"; })[0] || null;
  }

  /* The claim delay's row (13.4): D is outside the network's bounds; no setting changes it either. */
  function badClaimDelay(fit) {
    return (fit && fit.rows ? fit.rows : []).filter(function (r) { return r.term === "claim_delay_blocks" && r.result === "fails"; })[0] || null;
  }

  function fill(ready, target) {
    var tenths = target > 0 ? Math.max(0, Math.min(10, Math.round(ready * 10 / target))) : 0;
    return h("div", { class: "fillbar w" + tenths, role: "img", "aria-label": u.number(ready) + " ready of " + u.number(target) }, h("i", {}));
  }

  /* ---- the list ---- */
  function addHost() {
    var f = ui.field("Add a host by its address", { type: "text", autocomplete: "off", autocapitalize: "off", spellcheck: "false", placeholder: "host key@address:port", value: draftHost },
      "The host gives you this: its key, then @, then its address and port. Asking a host shows it this computer's network address.");
    var msg = h("div", { id: "query-note" }, queryNote ? queryNote() : null);
    var go = h("button", { type: "submit", class: "btn primary" }, "Ask this host");
    var form = h("form", { novalidate: true, class: "card" }, f.wrap, msg, ui.actions(go));
    f.input.addEventListener("input", function () { draftHost = f.input.value; });
    function settle(q, tries) {
      return api.get("/discovery/queries/" + q.query_id).then(function (r) {
        if (r.state === "asking" && tries < 35) {
          return new Promise(function (ok) { setTimeout(ok, 1000); }).then(function () { return settle(q, tries + 1); });
        }
        return r;
      });
    }
    form.addEventListener("submit", function (ev) {
      var host = f.input.value.trim();
      ev.preventDefault();
      if (!host) { u.clear(msg); u.add(msg, ui.notice("warn", "Type the host's address first.")); return; }
      queryNote = null;         /* an older answer never stands beside, or hides, this one's outcome */
      ui.run(go, msg, function () {
        u.add(msg, h("p", { role: "status" }, "Asking the host…"));
        return api.call("POST", "/discovery/query", { host: host }).then(function (q) { return settle(q, 0); }).then(function (r) {
          if (r.state === "answered") {
            queryNote = function () {
              return ui.notice("ok", "The host answered.", u.count((r.lobbies || []).length, "lobby", "lobbies") + " found. It is now on your list of known hosts.");
            };
            draftHost = "";
          } else {
            queryNote = function () {
              return ui.notice("bad", "The host did not give its lobbies.",
                r.failed_because === "key_mismatch" ? "The machine at that address has a different key from the one you typed." :
                r.failed_because === "timed_out" ? "It did not answer within 30 seconds." :
                r.failed_because === "host_unreachable" ? "Nothing answers at that address." : "The query is still running; look again in a moment.");
            };
          }
          gz.app.redraw();
        });
      });
    });
    return form;
  }

  function row(l) {
    var fits = l.fit && l.fit.class === "fits", why = failing(l.fit);
    return h("li", { class: fits ? null : "nofit", "data-lobby": l.id },
      h("div", { class: "nm" }, h("a", { href: "#/lobby/" + l.id }, u.quoted(l.name)), " ",
        ui.pill(W.known(W.stages, l.stage), "blue"), " ",
        l.you && l.you.seat !== "none" ? ui.pill(W.known(W.seats, l.you.seat), "green") : null,
        h("small", {}, "Host: ", u.quoted(l.host && l.host.alias), " · ", l.host ? String(l.host.address) : "")),
      h("div", { class: "row" },
        h("span", {}, h("b", {}, "Ready "), u.number(l.counts.ready) + " of " + u.number(l.start_rule.target) + " (starts with " + u.number(l.start_rule.minimum) + " or more)"),
        h("span", {}, h("b", {}, "Channel "), u.sats(l.channel_sat)),
        h("span", {}, h("b", {}, "Joining fee "), ui.value(l.joining_fee_sat) + " sats"),
        h("span", {}, h("b", {}, "Leaving alone "), u.plural(l.exit_blocks, "block"))),
      h("div", { class: "small" }, h("b", {}, (lowHostRate(l.fit) ? "Cannot be joined" : W.known(W.fitClass, l.fit ? l.fit.class : null)) + ". "), why.join(" ")));
  }

  gz.screens.lobbies = {
    title: "Lobbies", nav: "lobbies", topics: ["lobby", "conditions", "discovery", "status"],
    render: function () {
      /* The status first: it names the locked seats (unlock_to_take_part), and a
         live redraw may come before the strip's own read of it has returned. */
      return gz.app.refreshStatus(true).then(lobbiesRender);
    }
  };

  function lobbiesRender() {
      return Promise.all([api.get("/lobbies?show=all&sort=fit"), Promise.all(lockedIds().map(function (id) {
        return api.get("/lobbies/" + id).catch(function () { return null; });
      }))]).then(function (both) {
        var page = both[0], locked = both[1].filter(Boolean);
        var fit = h("ul", { class: "lob", id: "lobbies-fit" }), rest = h("ul", { class: "lob", id: "lobbies-rest" }), nf = 0, nr = 0;
        (page.items || []).forEach(function (l) {
          if (l.fit && l.fit.class === "fits") { nf++; fit.appendChild(row(l)); } else { nr++; rest.appendChild(row(l)); }
        });
        return h("div", {},
          h("h1", {}, "Lobbies"),
          h("p", { class: "lead" }, "A lobby is where a host gathers members before a factory starts. You can be in several lobbies at once."),
          readyAll(locked),
          addHost(),
          h("h2", {}, "Lobbies that fit your conditions"),
          nf ? fit : h("p", { class: "mute" }, nr ? "None of the lobbies the app knows fits your conditions." : "The app knows no lobby yet. Add a host by its address."),
          nr ? h("div", {}, h("h2", { class: "sep" }, "Do not fit, or fit only now"), rest) : null);
      });
  }

  /* ---- one lobby ---- */
  function outcome(l) {
    var o = l.you.outcome, r = l.round;
    if (!o) return null;
    switch (o.code) {
    case "refused_at_check":
      return ui.notice("bad", "Did not sign.", (Array.isArray(o.failures) && o.failures.length ? W.failuresText(o.failures) + " " : "") +
        (o.which && o.which !== "conditions" ? W.known(W.refusedWhich, o.which) + " " : "") +
        "The app refused at its own check, before sending anything. Nothing was signed. Nothing moved.");
    case "aborted_before_signatures": return ui.notice("warn", "Signing stopped before any signature.", "Nothing was signed. Nothing moved.");
    case "refused_by_host": return ui.notice("warn", "The host refused your seat.", "Nothing was signed. Nothing moved.");
    case "not_chosen": return ui.notice("", "Not chosen.", "The lobby started without you. Not your doing. Nothing was signed. Nothing moved.");
    case "cancelled": return ui.notice("warn", "Lobby cancelled.", (o.not_your_doing ? "Not your doing. " : "") + "Nothing was signed. Nothing moved.");
    case "left": return ui.notice("", "You left this lobby.", (o.reason === "paused" ? "Pause made the app leave. " : o.reason === "conditions_tightened" ? "Your tighter conditions made the app leave. " : "") + "Nothing was signed.");
    case "removed": return ui.notice("warn", "The host removed your seat", "before the ready check. Nothing was signed. Nothing moved.");
    case "signing_unfinished":
      return h("div", {}, ui.notice("bad", "Signing did not finish.", "Your app sent its signatures and no result came back. It treats both outcomes as possible and keeps watching until this is settled. Not live. Keep the app running." +
        (o.cancel_received ? " The host sent a cancel, which does not undo signatures already sent." : "")),
        r && r.unfinished_deadline ? ui.dates([r.unfinished_deadline]) : null);
    case "abandoned": return ui.notice("warn", "Start abandoned.", "Signatures went out, but this start will not go ahead. The factory was not funded in time, signing did not finish in time, or your seat closed. A seat closes when you leave, when the host removes you, when the lobby ends, or when it is lost at a restore. You owe nothing and are owed nothing." + (o.still_watched ? " Gazpacho still watches in case the funding appears." : ""));
    case "dead": return ui.notice("warn", "This start can never be funded.", "The tree you signed can never be used. Nothing was owed.");
    case "started": return ui.notice("ok", "Signed and complete.", l.stage === "active" ? "The factory is live." : "Waiting for the host's funding. Not live yet.");
    default: return ui.notice("warn", "Unknown state (" + String(o.code) + ").", "This page does not know this outcome. See Activity.");
    }
  }

  function signing(l) {
    var r = l.round, list;
    if (!r) return null;
    list = h("ul", { class: "cl", id: "checks" });
    (r.checks || []).forEach(function (c) {
      list.appendChild(h("li", { "data-check": c.check, "data-ok": c.ok ? "yes" : "no" },
        h("span", { class: "ck" + (c.ok ? "" : " bad"), "aria-hidden": "true" }, c.ok ? "✓" : "✗"),
        h("span", {}, W.known(W.checks, c.check) + (c.ok ? "" : ": failed") + (c.params && typeof c.params.members === "number" ? " (" + u.count(c.params.members, "member", "members") + ")" : ""))));
    });
    return h("section", { class: "card", id: "signing" }, h("h2", {}, "The signing"),
      h("p", { id: "round-state" }, h("b", {}, W.known(W.rounds, r.state) + ". "),
        r.signatures ? u.number(r.signatures.done) + " of " + u.number(r.signatures.of) + " signatures. " : "",
        r.state === "checking" || r.state === "nonces_sent" || r.state === "signed" ? "Keep the app open." : ""),
      h("p", { class: "small mute" }, "The app checks these itself before it sends anything. If one fails, it refuses."),
      list);
  }

  function fundingCard(l) {
    var f = l.funding;
    if (!f) return null;
    return h("section", { class: "card", id: "funding" }, h("h2", {}, "The host's funding"),
      ui.facts([
        ["State", W.known(W.funding, f.state)],
        ["Confirmations", u.number(f.confirmations) + " of " + u.number(f.needed), f.confirmations >= f.needed ? null : "Not live until it has them all."],
        ["Transaction", u.shortHex(f.txid)]
      ]),
      f.deadline ? ui.dates([f.deadline]) : null,
      l.waiting ? fundingWaiting(l.waiting) : null,
      l.factory_id ? h("p", {}, h("a", { class: "btn", href: "#/factory/" + l.factory_id }, "Open the factory")) : null);
  }

  /* A rate in sat/kvB as sat/vB: 100 is "0.1", 10,000 is "10". */
  function satVb(kvb) {
    return kvb % 1000 === 0 ? u.number(kvb / 1000) : String(kvb / 1000);
  }

  /* terms.md 4.2a: a seat joined before the reserve was required has none; `open`: it can still leave and join again. */
  function reserveAfterJoin(e, open) {
    return "You can receive up to " + u.sats(e.receiving_room_sat) + " in this channel. You joined here before you required a host reserve, so there is none in this channel; " +
      "the setting applies to lobbies you join after turning it on." + (open ? " If you leave this lobby before its factory is signed and join it again, the host is told that you require one, and you can receive up to " +
      u.sats(e.receiving_room_with_reserve_sat) + "." : "");
  }

  /* exit.md 5.10 (UX plan SC-13) and owner decision OD-16 (b), 2026-12-13: what
     getting out could cost this person in fees, before it joins (and, in the
     wallet, in its live factory), at its own planning rate and at 1, 10 and 50
     sat/vB, with the current rate when the program has one. Every figure is
     the program's (exit_cost); none is computed here. `live` (a factory) adds
     the current rate's column and says "you" rather than "you would". */
  function exitCost(e, live) {
    var r, cols, rows, head, body, ownLeaf;
    if (!e) return null;
    r = satVb(e.planning_feerate);
    if (!e.by_rate) return exitCostOld(e);      /* a program from before OD-16's display */
    cols = [{ label: "At " + r + " sat/vB (your planning rate)", x: { end_date_own_leaf_sat: e.end_date_own_leaf_sat, end_date_shared_sat: e.end_date_shared_sat, leave_now_sat: e.leave_now_sat } }];
    if (live && e.now) cols.unshift({ label: "Now, at " + satVb(e.now.feerate) + " sat/vB", x: e.now, now: true });
    e.by_rate.forEach(function (x) { cols.push({ label: satVb(x.feerate) + " sat/vB", x: x }); });
    rows = [
      ["cost-row-end", "The host leaves you alone until the end date; you collect your payout yourself", "end_date_own_leaf_sat", "Taken from your payout; no coin of yours needed."],
      ["cost-row-shared", "As above, and you alone push the shared levels above you", "end_date_shared_sat", "Only if no other member does it first."],
      ["cost-row-leave", "You leave alone before the end date", "leave_now_sat", "Above about 1.1 sat/vB this needs coins of yours on chain; below that only the final sweep is paid, from the swept amount itself."]
    ];
    head = h("tr", {}, h("th", { scope: "col" }, "If"), cols.map(function (c) { return h("th", { scope: "col", "data-feerate": String(c.x.feerate || e.planning_feerate) }, c.label); }));
    body = rows.map(function (rw) {
      return h("tr", { id: rw[0] }, h("th", { scope: "row" }, rw[1], h("div", { class: "small mute" }, rw[3])),
        cols.map(function (c) { return h("td", { "data-sat": String(c.x[rw[2]]) }, c.x[rw[2]] === 0 ? "nothing" : u.sats(c.x[rw[2]])); }));
    });
    ownLeaf = u.sats(e.end_date_own_leaf_sat);
    return h("div", { id: "exit-cost", "data-planning-feerate": String(e.planning_feerate) },
      h("h3", {}, live ? "What getting out could cost you in fees" : "What getting out could cost you in fees, before you join"),
      h("p", { id: "cost-who-pays" }, h("b", {}, "These fees come from your own funds, not the host's, and they change with the fee market. "),
        e.host_reserve_required && !e.host_reserve_sat ? "You require a host reserve, but at the rate you planned for it is nothing: the host keeps nothing extra. " :
        e.host_reserve_required ? "The host keeps " + u.sats(e.host_reserve_sat) + " in reserve in your channel, because you require it. " :
          e.host_reserve_required === false ? "The host keeps no reserve for them. " : "",
        "The figures below are estimates at the fee rates shown; when it matters the rate may be different."),
      h("div", { class: "tablewrap" }, h("table", { id: "cost-table" }, h("caption", {}, "Fees you may pay, by fee rate"), h("thead", {}, head), h("tbody", {}, body))),
      h("p", { id: "cost-end", "data-sat": String(e.end_date_own_leaf_sat) }, "At your planning rate, collecting your money at the end date costs about " + ownLeaf +
        ", or up to " + u.sats(e.end_date_own_leaf_pinned_sat) + " if someone deliberately delays it."),
      h("p", { id: "cost-leave", "data-sat": String(e.leave_now_sat) }, "Leaving alone at your planning rate costs about " + u.sats(e.leave_now_sat) +
        ", or up to " + u.sats(e.leave_now_pinned_sat) + " if someone deliberately delays it."),
      e.host_reserve_required && !e.host_reserve_sat ?
        h("p", { id: "cost-room", "data-reserve-sat": "0" }, "You can receive up to " + u.sats(e.receiving_room_sat) + " in this channel. The host reserve you require is nothing at the rate you planned for, " +
          "so it lowers nothing. It is fixed when you join, and the host is told that you require it.") :
      e.host_reserve_required ?
        h("p", { id: "cost-room", "data-reserve-sat": String(e.host_reserve_sat) }, "You can receive up to " + u.sats(e.receiving_room_with_reserve_sat) + " in this channel, instead of " +
          u.sats(e.receiving_room_sat) + ", because of the host reserve you require. It is fixed when you join, and the host is told that you require it.") :
      e.host_reserve_after_join ?
        h("p", { id: "cost-room" }, reserveAfterJoin(e, !live)) :
        h("p", { id: "cost-room" }, "You can receive up to " + u.sats(e.receiving_room_sat) + " in this channel. A host reserve, which would make the host carry about " + ownLeaf +
          " of these fees, would lower that to " + u.sats(e.receiving_room_with_reserve_sat) + ". You can require one in Conditions; it applies to lobbies you join after that, and the host is told."),
      live && !e.now ? h("p", { id: "cost-now-missing", class: "small" }, "The app has no current fee estimate yet, so only the fixed rates are shown.") : null,
      h("p", { id: "cost-budget" }, "If fees are higher when it matters, Gazpacho may spend more to keep your money safe: up to a quarter of what it recovers, or most of it if a deadline is close."),
      h("p", { id: "cost-duty" }, "If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing."));
  }

  /* The figures as a program from before OD-16's display gives them. */
  function exitCostOld(e) {
    var r = satVb(e.planning_feerate);
    return h("div", { id: "exit-cost", "data-planning-feerate": String(e.planning_feerate) },
      h("h3", {}, "What getting out could cost in fees, at " + r + " sat/vB (your planning rate)"),
      h("p", { id: "cost-end", "data-sat": String(e.at_end_date_sat) }, "If the host disappears before the end: about " + u.sats(e.at_end_date_sat) +
        " to collect your money at the end, or up to " + u.sats(e.at_end_date_pinned_sat) + " if someone deliberately delays it. " +
        "Part of it is paid when you collect the payout, from the payout; the rest is for a transaction before it, which needs a coin of yours on chain or waits until fees are low."),
      h("p", { id: "cost-leave", "data-sat": String(e.leave_alone_sat) }, "If you leave alone before the end: about " + u.sats(e.leave_alone_sat) +
        ", from coins you hold on chain; up to " + u.sats(e.leave_alone_pinned_sat) + " if someone deliberately delays it." +
        (e.commitment_included ? "" : " Not yet included: your channel's own closing transaction (its size is still being fixed).")),
      h("p", { id: "cost-budget" }, "If fees are higher when it matters, Gazpacho may spend more to keep your money safe: up to a quarter of what it recovers, or most of it if a deadline is close."),
      h("p", { id: "cost-duty" }, "If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing."));
  }
  gz.exitCost = exitCost;

  /* The two design-2 refusals in the person's words, with both numbers (UX plan SC-13). */
  function exitRefusals(l) {
    var out = [], e = l.exit_cost;
    (l.fit && l.fit.rows ? l.fit.rows : []).forEach(function (row) {
      if (row.result !== "fails") return;
      if (row.term === "max_exit_cost_sat" && e) {
        /* The limit is checked against max(C_E, C_leave) without the channel's own closing (exit.md 5.10,
           terms.md 9): row.offered. The card's leaving figure adds that closing and its sweep (channel.md 6.4),
           which the check does not count yet; both are said, so the two numbers on this screen agree. */
        out.push(h("p", { id: "refused-exit-cost" }, "At " + satVb(e.planning_feerate) + " sat/vB, leaving could cost " + u.sats(row.offered) +
          " before your channel's own closing, above your limit of " + u.number(row.yours) + ". Gazpacho will not join." +
          (e.leave_now_sat && e.leave_now_sat !== row.offered ? " With the closing and its sweep it is " + u.sats(e.leave_now_sat) + ", as shown above; your limit is not yet checked against that figure." : "")));
      } else if (row.term === "host_reserve_sat") {
        out.push(h("p", { id: "refused-host-reserve" }, W.reserveText(row.yours, row.offered) + " Gazpacho will not join."));
      } else if (row.term === "tree_feerate_sat_per_kvb" && row.yours > row.offered) {
        out.push(h("p", { id: "refused-floor" }, "This host pre-pays " + satVb(row.offered) + " sat/vB; you asked for at least " + satVb(row.yours) + "."));
      }
    });
    return out;
  }

  /* SC-9, a member's view of a stuck funding (15.7): no button; the member
     put in nothing and needs do nothing. */
  function fundingWaiting(wt) {
    var by = wt.deadline ? W.when(wt.deadline) : "in " + u.plural(wt.ends_in_blocks, "block");
    if (wt.spend_back === "sent") {
      return h("div", { class: "notice warn", id: "funding-waiting", "data-level": wt.level },
        "The host's funding did not confirm in time and is being replaced by the host's spend-back. Until one of them confirms, the lobby has not ended. You put in nothing.");
    }
    if (wt.spend_back === "done") {
      return h("div", { class: "notice", id: "funding-waiting", "data-level": wt.level },
        "The funding never confirmed in time. You were released. Gazpacho keeps watching in case it still appears.");
    }
    return h("div", { class: "notice" + (wt.level === "red" ? " bad" : wt.level === "amber" ? " warn" : ""), id: "funding-waiting", "data-level": wt.level },
      "The host's funding is waiting to confirm. If it does not by " + by + ", the lobby ends and you are released. You put in nothing and need do nothing.");
  }

  function joinBox(l, sg) {
    var msg = h("div", { id: "join-msg" }), cls = l.fit.class, r = l.terms.ranges || {}, ask = atJoin(sg);
    var btn = h("button", { type: "button", class: "btn primary", id: "join" }, "Join and be ready");
    var why = failing(l.fit), lowRate = lowHostRate(l.fit), badDelay = badClaimDelay(l.fit);
    btn.disabled = cls !== "fits" || l.stage !== "open";
    btn.addEventListener("click", function () {
      var key = "join:" + l.id + ":" + l.terms.current.digest;
      function send(pass) {
        return acting(key, function (rid) {
          var body = { request_id: rid, seen_current_digest: l.terms.current.digest, ready: true };
          if (pass) body.passphrase = pass;
          return api.act("POST", "/lobbies/" + l.id + "/join", body);
        });
      }
      ui.run(btn, msg, function () {
        /* Under at_join the passphrase is asked in a dialog, which sits outside
           the view that live events redraw, and is emptied as it is sent
           (review M2; 12.7). A kept request id (after node busy) is sent
           again without it: a replay may omit it (7.4). */
        var p = ask && !rids[key] ? ui.askPassphrase({ title: "Join and be ready", button: "Join", why: W.signing.at_join, run: send }) : send(null);
        return p.then(function () { ui.toast("Joined. You are ready."); gz.app.refreshStatus(false); gz.app.redraw(); });
      });
    });
    return h("section", { class: "mine", id: "review" }, h("h2", {}, "Review and join"),
      ui.facts([
        ["It costs you at most", ui.value({ min: r.joining_fee_sat ? r.joining_fee_sat.max : 0, max: r.joining_fee_sat ? r.joining_fee_sat.max : 0 }) + " sats to join", "Taken later, from the first payment you receive. Members bring no coins."],
        ["You get", "a channel of " + u.sats(l.terms.outer.channel_sat)],
        l.exit_cost ? ["Fees pre-paid by the host", satVb(l.exit_cost.exit_fee_rate) + " sat/vB on every pre-signed transaction",
          " At the end date you are paid at least " + u.sats(l.exit_cost.capacity_sat) + "."] : null,
        ["It starts", "at " + u.number(l.start_rule.target) + " ready, or at the deadline with " + u.number(l.start_rule.minimum) + " or more; otherwise it is cancelled"]
      ]),
      exitCost(l.exit_cost, false),
      ask ? ui.notice("", "Joining is your consent.", "When the lobby starts, the app signs for the terms you readied for, without asking again. If anything then differs from what you see here, it refuses before sending anything.")
        : ui.notice("", "Joining is your consent.", "When the lobby starts, the app signs by itself, without asking again. If anything then differs from what you see here, it refuses before sending anything."),
      ask ? h("p", { class: "small", id: "join-gate-words" }, "Joining ready asks for your password. " + W.signing.at_join) : null,
      lowRate ? h("div", { id: "refused-host-rate" }, ui.notice("bad", "Join is off: the host pre-pays too little for exits.", W.hostRateText(lowRate.offered, lowRate.yours))) : null,
      badDelay ? h("div", { id: "refused-claim-delay" }, ui.notice("bad", "Join is off: the time to claim a payment is not one Gazpacho accepts.", W.claimDelayText(badDelay.offered, badDelay.yours))) : null,
      cls === "does_not_fit" && !lowRate && !badDelay ? ui.notice("bad", "Join is off: this lobby does not fit your conditions.", why.join(" ")) : null,
      cls === "does_not_fit" ? exitRefusals(l) : null,
      cls === "fits_only_now" ? ui.notice("warn", "Join is off: this lobby fits only now.", "The host may move a value outside your limits before the start. " + why.join(" ")) : null,
      l.stage !== "open" ? ui.notice("warn", "This lobby is not open for joining any more.") : null,
      msg, ui.actions(btn, cls !== "fits" && !lowRate && !badDelay ? h("a", { class: "btn", href: "#/conditions" }, "See my conditions") : null));
  }

  function waiting(l, sg) {
    var msg = h("div", { id: "seat-msg" }), ready = l.you.seat === "ready", early = l.stage === "open";
    var locked = !ready && lockedIds().indexOf(l.id) >= 0;
    var toggle = h("button", { type: "button", class: "btn" + (locked ? " primary" : ""), id: "ready-toggle" }, ready ? "I am not ready" : locked ? "Mark ready" : "I am ready");
    var leaveBtn = h("button", { type: "button", class: "btn danger", id: "leave" }, "Leave this lobby");
    toggle.addEventListener("click", function () {
      ui.run(toggle, msg, function () {
        if (!ready && atJoin(sg)) {
          return readyWithPassphrase(l, locked ? "Mark ready again" : "Mark ready").then(function () { gz.app.refreshStatus(false); gz.app.redraw(); });
        }
        return acting("ready:" + l.id + ":" + !ready + ":" + l.terms.current.digest, function (rid) {
          return api.act("PUT", "/lobbies/" + l.id + "/ready", { request_id: rid, ready: !ready, seen_current_digest: l.terms.current.digest });
        }).then(function () { gz.app.refreshStatus(false); gz.app.redraw(); });
      });
    });
    leaveBtn.addEventListener("click", function () {
      ui.confirm({ title: "Leave this lobby?", body: h("p", {}, "You give up your seat. Nothing has been signed, so nothing is owed."), yes: "Leave", danger: true }).then(function (yes) {
        if (!yes) return;
        ui.run(leaveBtn, msg, function () {
          return acting("leave:" + l.id, function (rid) { return api.act("POST", "/lobbies/" + l.id + "/leave", { request_id: rid }); })
            .then(function () { ui.toast("You left the lobby."); gz.app.refreshStatus(false); gz.app.redraw(); });
        });
      });
    });
    return h("section", { class: "card", id: "waiting" }, h("h2", {}, "Your seat"),
      h("p", { id: "seat-line" }, h("b", {}, W.known(W.seats, l.you.seat) + ". "),
        l.you.seat === "joining" ? "Waiting for the host's answer." :
        l.you.seat === "chosen" ? "You are one of the members this start signs with." :
        locked ? W.LOCKED_SEAT :
        ready ? (l.you.counted ? "You are counted." : "You are not counted yet: fewer than " + u.number(l.fit.counted_from) + " are ready.") :
        "You are not counted until you say you are ready."),
      h("p", { id: "counts" }, u.number(l.counts.ready) + " ready of " + u.number(l.start_rule.target) + ". It starts at " + u.number(l.start_rule.target) + ", or at its deadline with " + u.number(l.start_rule.minimum) + " or more; otherwise it is cancelled and nothing is signed."),
      fill(l.counts.ready, l.start_rule.target),
      early && l.start_rule.deadline ? ui.dates([l.start_rule.deadline]) : null,
      l.you.conditions_copied_at ? h("p", { class: "small mute" }, "Your conditions were copied into this lobby when you joined (" + u.dateTime(l.you.conditions_copied_at) + "). The app checks the start against that copy.") : null,
      l.you.appear_as ? h("p", { class: "small mute" }, "You appear here as ", u.quoted(l.you.appear_as), ".") : null,
      !ready && atJoin(sg) && early ? h("p", { class: "small mute", id: "gate-words" }, W.signing.at_join) : null,
      msg, early ? ui.actions(toggle, leaveBtn) : null);
  }

  /* 14.6: what this member can know of the host's choices. In Slice 1 nothing
     is signed: no count, total or "nobody" line, and a removal is what the host said. */
  function accountability(a) {
    var body = [], c = a && a.counts;
    if (!a) return null;
    if (a.signed === true && c) {
      [["removed_by_host", "removed"], ["left", "saw leave"], ["refused_at_check", "saw refuse at their own check"]].forEach(function (k) {
        if (typeof c[k[0]] === "number") body.push(h("p", { "data-count": k[0] }, "The host signed that it " + k[1] + " " + u.count(c[k[0]], "seat", "seats") + "."));
      });
    } else {
      body.push(h("p", { id: "own-view" }, "Your app sees only what happened to your own seat. The host signs nothing about the others in this release, so no count is shown."));
    }
    (a.removal_reasons || []).forEach(function (r) {
      body.push(h("p", { class: "removal" }, (a.signed === true ? "The host signed: " : "The host said: "), u.quoted(r.reason)));
    });
    (a.contradictions || []).forEach(function (x) {
      body.push(ui.notice("bad", "Your app saw something the host's signed counts deny.", x.code === "own_removal_not_counted" ? "Your own removal is not in the host's count." : String(x.code)));
    });
    return h("section", { class: "card", id: "accountability" }, h("h2", {}, "What the host did"), body);
  }

  gz.screens.lobby = {
    title: "Lobby", nav: "lobbies", topics: ["lobby", "status", "conditions"],
    render: function (params) {
      var id = params[0];
      return Promise.all([api.get("/lobbies/" + id).catch(function (e) {
        if (e.code !== "not_found") throw e;
        /* a lobby this program hosts is under Hosting */
        return api.get("/host/lobbies/" + id).then(function () { gz.app.go("/host/lobby/" + id); return null; }, function () { throw e; });
      }), signingSetting()]).then(function (both) {
        var seat, inIt, l = both[0], sg = both[1];
        if (!l) return h("p", {}, "Opening…");
        seat = l.you ? l.you.seat : "none";
        inIt = seat === "joining" || seat === "joined_not_ready" || seat === "ready" || seat === "chosen";
        return h("div", { "data-stage": l.stage, "data-seat": seat, id: "lobby" },
          h("p", { class: "crumb" }, h("a", { href: "#/lobbies" }, "Lobbies")),
          h("h1", {}, u.quoted(l.name)),
          h("p", {}, ui.pill(W.known(W.stages, l.stage), l.stage === "active" ? "green" : "blue"), " ", ui.pill(W.known(W.seats, seat), inIt ? "green" : "grey"),
            " Host: ", u.quoted(l.host && l.host.alias), " · ", l.host ? String(l.host.address) : ""),
          outcome(l),
          inIt ? waiting(l, sg) : null,
          inIt && l.exit_cost && l.exit_cost.host_reserve_after_join ?      /* the figures below are shown before joining only */
            h("div", { id: "reserve-after-join" }, ui.notice("warn", "No host reserve in this lobby.", reserveAfterJoin(l.exit_cost, l.stage === "open"))) : null,
          signing(l),
          fundingCard(l),
          accountability(l.accountability),
          l.terms_change ? ui.notice("warn", "The host moved a value.", "From version " + u.number(l.terms_change.from_version) + " to " + u.number(l.terms_change.to_version) + ". Read the terms below again.") : null,
          h("div", { class: "cols" },
            h("div", {}, ui.terms(l.terms, "Terms of this lobby")),
            h("div", {}, h("h2", {}, "Fit check"), ui.fitTable(l.fit), !inIt && l.stage !== "active" && l.stage !== "funding" ? joinBox(l, sg) : null)));
      });
    }
  };
})();
