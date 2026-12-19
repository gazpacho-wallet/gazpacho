// SPDX-License-Identifier: MIT
/* Slice 1.5's ways out of a factory (docs/ux/SLICE-1.5-2-UX.md SC-3 to SC-8):
   the host takes back a factory's coins (spec/local-api.md 15.6, INTERIM),
   and a member leaves alone (16.3). Each is a preview, then a kind-A confirm
   with the password and the echo of what the preview showed (4.8), then the
   progress on the factory screen. A preview that expired is shown again,
   new; the old one is never sent again.
   Calls: POST /host/factories/{id}/recover/preview, POST and GET
   /host/factories/{id}/recover, POST /factories/{id}/leave-alone/preview,
   POST and GET /factories/{id}/leave-alone, GET /factories/{id}. */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, W = gz.words, ui = gz.ui, api = gz.api;

  /* A date object or a height, as the screens say it: date first. */
  function whenOf(d, height) {
    if (d && typeof d === "object") return W.when(d);
    return typeof height === "number" ? "block " + u.number(height) : "?";
  }

  function steps(list, id) {
    var ol = h("ol", { class: "steps", id: id });
    (list || []).forEach(function (s) {
      ol.appendChild(h("li", { "data-state": s.state, "data-kind": s.kind },
        W.known(W.exitKinds, s.kind), " · ", W.known(W.exitSteps, s.state),
        s.wait && (s.state === "waiting" || s.state === "pending") ? " · next: " + W.when(s.wait) : "",
        s.txid ? h("span", { class: "mute" }, " · " + u.shortHex(s.txid)) : null));
    });
    return ol;
  }

  /* ---- the host's recovery (SC-3, SC-5) ---- */
  function recoveryCard(f) {
    var rc = f.host_view ? f.host_view.recovery : undefined, p, back;
    if (rc === undefined) return null;
    if (rc === null) {
      /* no plan: a factory live before S1.5, or one that pays its members at the end (design 2); never "comes back" */
      return h("section", { class: "card", id: "recovery", "data-state": "none" }, h("h2", {}, "Taking back the coins"),
        h("p", {}, "Gazpacho has no automatic recovery plan for this factory."),
        ui.actions(h("a", { class: "btn", href: "#/factory/" + f.id + "/recover", id: "recover-now" }, "Recover now")));
    }
    if (rc.state === "planned") {
      back = typeof rc.back_sat_estimate === "number" ? " About " + u.sats(rc.back_sat_estimate) + "." : "";
      return h("section", { class: "card", id: "recovery", "data-state": "planned" }, h("h2", {}, "Taking back the coins"),
        h("p", {}, "Coins come back by themselves from ", h("b", { class: "when" }, whenOf(rc.auto_from, rc.auto_from_height)),
          ", while the program is unlocked." + back),
        h("p", { class: "small mute" }, "Recovery runs only while the program is unlocked; the members are not affected by a lock."),
        ui.actions(h("a", { class: "btn primary", href: "#/factory/" + f.id + "/recover", id: "recover-now" }, "Recover now")));
    }
    p = rc.progress || {};
    return h("section", { class: "card", id: "recovery", "data-state": rc.state }, h("h2", {}, "Taking back the coins"),
      p.done ? ui.notice("ok", "Done.", u.sats(p.back_sat_so_far) + " back in this wallet. Fees " + u.sats(p.fees_sat_so_far) + ".")
        : h("p", {}, p.started_by === "automatic" ? "It started by itself at the factory's timeout." : "You started this."),
      p.done ? null : h("p", { id: "recover-back" }, "Back so far: " + u.number(p.back_sat_so_far) + " sats" +
        (typeof rc.back_sat_estimate === "number" ? " of about " + u.sats(rc.back_sat_estimate) : "") + "."),
      steps(p.steps, "recover-steps"),
      p.done ? null : h("p", { class: "mute", id: "recover-next" }, nextStep(p.steps)));
  }

  function nextStep(list) {
    var w = null;
    (list || []).forEach(function (s) { if (!w && s.wait && (s.state === "waiting" || s.state === "pending")) w = s.wait; });
    if (w) return "Nothing to do. The next step is due " + W.when(w) + "; keep the program unlocked then.";
    return "Nothing to do. Each step goes out by itself while the program is unlocked.";
  }

  function previewRows(pv) {
    var ol = h("ol", { id: "recover-transactions" });
    (pv.transactions || []).forEach(function (t) {
      if (t.kind === "tree") {
        ol.appendChild(h("li", {}, "Opens the tree · valid now · fee " + u.sats(t.fee_sat) + (t.fee_paid === "prepaid_in_tree" ? ", paid in the tree" : "") +
          (t.anchor_sat ? " · leaves " + u.sats(t.anchor_sat) + " in an anchor" : "")));
      } else {
        ol.appendChild(h("li", {}, "Takes back " + u.sats(t.amount_in_sat) + " · from " + whenOf(t.valid_from, t.valid_from_tip) + " · fee " + u.sats(t.fee_sat)));
      }
    });
    return ol;
  }

  /* SC-4: the preview, then the confirm with the password and the echo. */
  var expired = {};          /* a factory whose last preview expired at its confirm: the next one says so */
  function recoverScreen(params) {
    var id = params[0], box = h("div", { id: "recover-msg" }), note = expired[id] ? "The plan changed (a new block or a new address). Here is the new one." : null;
    delete expired[id];
    function draw(f, pv) {
      var d = pv.destination || {}, rid = u.requestId(), held = pv.held || [];
      var go = ui.button("Recover", function () {
        ui.run(go, box, function () {
          return ui.askPassphrase({
            title: "Take back " + u.sats(pv.back_sat) + " now?",
            why: "This ends the factory for every member. It cannot be undone. Type your password to start.",
            button: "Recover",
            run: function (pass) {
              return api.call("POST", "/host/factories/" + id + "/recover", { request_id: rid, preview_id: pv.preview_id, confirm: "recover",
                confirm_back_sat: pv.back_sat, passphrase: pass });
            }
          }).then(function () {
            ui.toast("Started. The coins come back step by step.");
            gz.app.go("/factory/" + id);
          }, function (e) {
            if (e && e.code === "preview_expired") {
              /* never sent again: a new preview, said so */
              expired[id] = true;
              gz.app.redraw();
              return null;
            }
            throw e;
          });
        });
      }, "danger");
      return h("div", { id: "recover", "data-preview": pv.preview_id },
        h("p", { class: "crumb" }, h("a", { href: "#/factory/" + id }, u.quoted(f.name))),
        h("h1", {}, "Take back this factory's coins now"),
        note ? ui.notice("warn", note, null) : null,
        h("section", { class: "card" }, h("h2", {}, "What it sends"), previewRows(pv),
          held.length ? h("p", { id: "recover-held" }, "Not taken back: " + u.count(held.length, "output", "outputs") + ", because a member below it is owed.") : null),
        h("section", { class: "card", id: "recover-totals" }, h("h2", {}, "Totals"), ui.facts([
          ["Back to this wallet", u.sats(pv.back_sat)],
          ["Fees", u.sats(pv.fees_sat)],
          ["Left on chain", u.sats(pv.left_on_chain_sat)],
          ["To", h("code", { class: "addr" }, String(d.address)), "a new address of this wallet (index " + u.number(d.wallet_index) + ")"]
        ])),
        ui.notice("bad", "This ends the factory for every member. It cannot be undone.", null),
        h("p", { class: "small" }, "This plan assumes no member leaves first and the program is unlocked at each date. If something changes, it takes back what is then due."),
        box, ui.actions(go, h("a", { class: "btn", href: "#/factory/" + id }, "Not now")));
    }
    return api.get("/factories/" + id).then(function (f) {
      return api.call("POST", "/host/factories/" + id + "/recover/preview", {}).then(function (pv) { return draw(f, pv); }, function (e) {
        var rc = f.host_view && f.host_view.recovery, text = W.errorText(e);
        if (e.code === "not_yet" && rc && rc.auto_from) text = "Nothing to take back yet. The next output is due from " + W.when(rc.auto_from) + ".";
        if (e.code === "chain_in_doubt") text = "Gazpacho cannot check the chain now. Try again when the chain servers agree.";
        return h("div", { id: "recover", "data-code": e.code },
          h("p", { class: "crumb" }, h("a", { href: "#/factory/" + id }, u.quoted(f.name))),
          h("h1", {}, "Take back this factory's coins now"),
          h("div", { class: "notice warn", role: "alert", "data-code": e.code }, text),
          ui.actions(h("a", { class: "btn", href: "#/factory/" + id }, "Back to the factory")));
      });
    });
  }

  /* ---- leaving alone (SC-7, SC-8) ---- */
  /* SC-8, from exit_progress as the program reports it (16.3): how it ended
     (ended_how), and at_risk while a transaction Gazpacho did not make has spent
     part of the branch. Only what the chain shows (Q10). */
  function leaveCard(id, p) {
    var risk = p.at_risk === true, end = p.done ? W.lookup(W.leaveEnded, p.ended_how) || W.leaveEnded.unknown : null;
    return h("section", { class: "card", id: "leaving", "data-done": p.done ? "true" : "false",
      "data-ended": p.done ? String(p.ended_how || "unknown") : null, "data-at-risk": risk ? "true" : "false" }, h("h2", {}, "Leaving alone"),
      end ? ui.notice(end[0], end[1], end[2]) : null,
      !p.done && risk ? h("div", { class: "notice bad", role: "alert", id: "leave-at-risk" }, h("b", {}, "At risk:"),
        " a transaction Gazpacho did not make spent part of your branch. Keep the app running and ask for help.") : null,
      !p.done && p.started_by ? h("p", {}, p.started_by === "you" ? "You started this." : "It started by itself.") : null,
      steps(p.steps, "leave-steps"),
      !p.done && typeof p.blocks_left === "number" && p.blocks_left > 0
        ? h("p", { id: "leave-left" }, u.count(p.blocks_left, "step", "steps") + " not confirmed yet; at least " + u.plural(p.blocks_left, "block") + " to go.") : null,
      p.done || risk ? null : h("p", { class: "mute" }, "Nothing to do. Keep the app running; the next step goes out by itself."));
  }

  function leaveScreen(params) {
    var id = params[0], box = h("div", { id: "leave-msg" }), note = expired["leave " + id] ? "The plan changed. Here is the new one." : null;
    delete expired["leave " + id];
    function draw(f, pv) {
      var rid = u.requestId(), nothing = pv.nothing_inside === true || pv.amount_sat_estimate === 0;
      var fee = typeof pv.fee_sat_estimate === "number" ? pv.fee_sat_estimate : null;
      var n = typeof pv.transactions === "number" ? pv.transactions : pv.blocks;
      var go = ui.button("Leave this factory alone", function () {
        ui.run(go, box, function () {
          return ui.askPassphrase({
            title: "Leave this factory alone?",
            why: "This cannot be undone once the first transaction is sent." + (nothing ? " Nothing of yours is inside, so nothing comes back." : ""),
            button: "Leave alone",
            run: function (pass) {
              return api.call("POST", "/factories/" + id + "/leave-alone", { request_id: rid, preview_id: pv.preview_id, confirm: "leave_alone",
                confirm_amount_sat_estimate: pv.amount_sat_estimate, passphrase: pass });
            }
          }).then(function () {
            ui.toast("Leaving started. Each step goes out by itself.");
            gz.app.go("/factory/" + id);
          }, function (e) {
            if (e && e.code === "preview_expired") {
              /* never sent again: a new preview, said so */
              expired["leave " + id] = true;
              gz.app.redraw();
              return null;
            }
            throw e;
          });
        });
      }, "danger");
      return h("div", { id: "leave", "data-preview": pv.preview_id },
        h("p", { class: "crumb" }, h("a", { href: "#/factory/" + id }, u.quoted(f.name))),
        h("h1", {}, "Leave this factory alone"),
        note ? ui.notice("warn", note, null) : null,
        h("p", { class: "lead" }, nothing ? h("b", {}, "Leaving gets you nothing back: nothing of yours is inside.")
          : "You get, on chain: about " + u.sats(pv.amount_sat_estimate) + ".", fee > 0 ? " It costs about " + u.sats(pv.fee_sat_estimate) + " in fees." : null),
        nothing || (pv.cheaper_ways || []).length ? ui.notice("ok", "Cheaper: wait.", "At the end your host takes back its coins and you need do nothing.") : null,
        h("p", { id: "leave-what" }, "You can leave without the host and without the other members. It puts your part of the factory on chain: " +
          (typeof n === "number" ? u.count(n, "transaction", "transactions") + ", one per block" : "one transaction per block") +
          (pv.done_by ? ", done by " + W.when(pv.done_by) : typeof pv.blocks === "number" ? ", done in about " + u.plural(pv.blocks, "block") : "") + ". " +
          (fee === 0 ? (pv.fee_paid_from === "anchors" ? "The fees come from small outputs the tree keeps for them; you pay nothing." : "Its fee estimate is 0 sats.") : "") +
          (typeof pv.affects_members === "number" && pv.affects_members > 0
            ? " Other members under your branch (" + u.number(pv.affects_members) + ") can then no longer move with the group." : "")),
        pv.fee_cover === "short" || pv.fee_cover === "none"
          ? ui.notice("warn", "Coins for fees.", "You have " + u.sats(pv.fee_coins_sat) + " on chain for fees; leaving may need more at today's rates. Steps wait until fees fall or you add coins.") : null,
        box, ui.actions(go, h("a", { class: "btn", href: "#/factory/" + id }, "Not now")),
        h("p", { class: "small mute" }, "This cannot be undone once the first transaction is sent."));
    }
    return api.get("/factories/" + id).then(function (f) {
      return api.call("POST", "/factories/" + id + "/leave-alone/preview", {}).then(function (pv) { return draw(f, pv); }, function (e) {
        var text = e.code === "wallet_restoring" ? "Wait until the restore has finished." : W.errorText(e);
        return h("div", { id: "leave", "data-code": e.code },
          h("p", { class: "crumb" }, h("a", { href: "#/factory/" + id }, u.quoted(f.name))),
          h("h1", {}, "Leave this factory alone"),
          h("div", { class: "notice warn", role: "alert", "data-code": e.code }, text),
          ui.actions(h("a", { class: "btn", href: "#/factory/" + id }, e.code === "already_exiting" ? "See the steps" : "Back to the factory")));
      });
    });
  }

  gz.exits = { recoveryCard: recoveryCard, leaveCard: leaveCard };
  gz.screens.recover = { title: "Recover now", nav: "factories", topics: [], render: recoverScreen };
  gz.screens.leave = { title: "Leave alone", nav: "factories", topics: [], render: leaveScreen };
})();
