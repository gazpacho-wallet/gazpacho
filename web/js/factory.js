// SPDX-License-Identifier: MIT
/* The factories: the list, and one factory, waiting for funding, then live,
   then leaving or ended. "Live" is said only when the program says so:
   published funding is not live (spec/local-api.md 22). Slice 1.5 adds the
   host's recovery (15.6) and the member's leaving alone (16.3) as cards here;
   their previews are gz.screens.recover and gz.screens.leave (exits.js).
   Calls: GET /factories (and ?show=watched, every page), GET /factories/{id}, GET /factories/{id}/dates.
   A member's live factory shows its exit cost (OD-16 (b); exit_cost).
   The screen redraws on every factory and chain event (10.2), so the
   confirmations count up without "Check again"; the lobby it came from is
   linked (lobby_id). */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, W = gz.words, ui = gz.ui, api = gz.api;

  function tree(f) {
    var t = f.tree || {}, hv = f.host_view && f.host_view.tree ? f.host_view.tree : null, list = h("ul", {});
    (t.levels || []).forEach(function (lv, i) {
      list.appendChild(h("li", {}, "Level " + (i + 1) + ": each branch splits in " + u.number(lv.width) + (lv.kind === "fixed" ? "" : " (" + String(lv.kind) + ")") + "."));
    });
    (t.path || []).forEach(function (p) {
      list.appendChild(h("li", {}, "Your place at level " + u.number(p.level) + ": branch " + u.number(p.index + 1) + " of " + u.number(p.of) + ", with " + u.count(p.members_below, "member", "members") + " below it."));
    });
    if (hv) list.appendChild(h("li", {}, "The whole tree has " + u.count(hv.leaves, "leaf", "leaves") + " for " + u.count(hv.members, "member", "members") + "."));
    var depth = typeof t.depth === "number" ? t.depth : hv ? hv.depth : null;
    if (!(t.levels || []).length && hv) {
      (hv.levels || []).forEach(function (lv, i) {
        list.appendChild(h("li", {}, "Level " + (i + 1) + ": each branch splits in " + u.number(lv.width) + "."));
      });
    }
    if (f.role !== "host" && f.tree && !(t.path || []).length) list.appendChild(h("li", { class: "mute" }, "Your place in it is not known yet."));
    if (!f.tree && !hv) return h("section", { class: "card", id: "factory-tree" }, h("h2", {}, "The tree"),
      h("p", { class: "mute" }, "The tree's shape shows once the factory's records are complete."));
    return h("section", { class: "card", id: "factory-tree", "data-depth": depth, "data-path": (t.path || []).length }, h("h2", {}, "The tree"),
      h("p", {}, "The factory's coins are shared through a tree of transactions that every member signed. Depth " + u.number(depth) + "; " + ((t.leaf || (hv && hv.leaf)) === "one_member" ? "one member at each leaf." : String(t.leaf) + ".")),
      list);
  }

  /* SC-2, SC-11: how a factory ended, or why it never started (16.1). */
  function ended(f) {
    var on = typeof f.ended_at === "number" ? " " + u.day(f.ended_at, true) : "", how = f.ended_how;
    var text = W.lookup(W.exitEnded, how) ? W.exitEnded[how] : null;
    var cls = ["host_timeout_recovered", "tree_path_done", "left_alone", "all_signed_close", "moved"].indexOf(how) >= 0 ? "ok"
      : how === "unexplained_spend" || how === "void_funding" ? "bad"
      : ["funding_spent_elsewhere", "penalty_taken"].indexOf(how) >= 0 ? "warn" : "";
    if (text) return ui.notice(cls, "Ended" + on + ":", text);
    return ui.notice("", "Ended" + on + ".", how ? "unknown state (" + String(how) + ")" : "");
  }

  function notLive(f) {
    if (f.state === "abandoned") {
      if (f.still_watched === true) return ui.notice("warn", "The host did not fund this lobby in time.", "Nothing of yours is in it, and nothing was lost. Gazpacho keeps watching in case the funding still appears.");
      return ui.notice("", "Gazpacho stopped watching this lobby to make room for newer ones.", "Nothing of yours was in it; if the host funds it after all, nothing in it is yours.");
    }
    if (f.state === "dead") return ui.notice("", "This lobby can never be funded now:", "one of the host's coins was spent elsewhere. Nothing of yours is in it.");
    if (f.state === "ended") return ended(f);
    if (f.state === "exiting") return ui.notice("warn", "Leaving alone.", "Your branch of the tree is going on chain, step by step.");
    return ui.notice("warn", W.known(W.factoryStates, f.state) + ".", f.still_watched ? "Gazpacho still watches it." : "");
  }

  /* SC-10: the chain servers do not agree (11.2) */
  function inDoubt() {
    var s = gz.app.status, st = s && s.connection && s.connection.chain ? s.connection.chain.state : "agree";
    return st !== "agree" && st !== "lagging";
  }

  function headline(f) {
    var fu = f.funding || {};
    if (f.state === "live") return ui.notice("ok", "Live.", "The funding is buried and this app holds the whole signed tree.");
    if (f.state === "awaiting_funding" && inDoubt())
      return ui.notice("warn", "Not live yet:", "the chain servers do not agree that the funding is confirmed. Gazpacho goes Live only when two operators agree.");
    if (f.state === "awaiting_funding")
      return ui.notice("warn", "Not live yet.", "Everyone signed. The factory is live only once the host's funding has " + u.number(fu.needed) + " confirmations. Keep the app open.");
    return notLive(f);
  }

  /* Where the program serves payments: the member's channel of this factory, by the factory_id of GET /payments. One
     that names no factory may be this one's, so "nothing" is never said then. */
  function channelHere(f, member, list) {
    var mine = list.filter(function (c) { return c.factory_id === f.id; })[0], link = h("a", { href: "#/payments" }, "Payments");
    if (!member) return h("p", {}, "You funded it. Your members pay and receive through it.");
    if (mine) {
      return h("p", { id: "factory-channel", "data-state": mine.state }, "Your channel is in this factory. ",
        mine.balance_sat === null ? "Its amount cannot be shown now. " : "It holds " + u.sats(mine.balance_sat) + ". ",
        mine.state === "live" ? "" : W.channelText(mine.state).join(" ") + " ", link);
    }
    if (list.some(function (c) { return !c.factory_id; })) return h("p", {}, "You have a channel, and Gazpacho cannot tell here whether it is in this factory. ", link);
    return h("p", {}, "You have no channel in this factory, so nothing of yours is inside.");
  }

  /* What is yours, and for a member of a live factory, the way out (SC-2, SC-7). */
  function yours(f, pay) {
    var member = f.role !== "host", canLeave = member && f.state === "live" && !f.exit_progress;
    return h("section", { class: "card", id: "factory-yours" }, h("h2", {}, "What is yours here"),
      f.channel ? h("p", {}, "Channel of " + u.sats(f.channel.capacity_sat) + ".")
        : pay ? channelHere(f, member, gz.payments.channels(pay))
        : h("p", {}, !member ? "You funded it. This build has no channels yet, so no payments run through it."
          : "Nothing of yours is inside: this build has no channels yet. You cannot pay or receive, and there is nothing to take out." +
            (f.state === "live" ? " At the end your host takes back its coins. You owe nothing and are owed nothing." : "")),
      canLeave ? ui.actions(h("a", { class: "btn", href: "#/factory/" + f.id + "/leave", id: "leave-alone" }, "Leave alone")) : null);
  }

  /* OD-16 (b), 2026-12-13: the member's own exit cost in its live factory,
     the same card as the join screen's, with the current rate when the program
     has one (16.1 exit_cost; gz.exitCost, lobbies.js). */
  function exitCostCard(f) {
    if (f.role === "host" || !f.exit_cost) return null;
    return h("section", { class: "card", id: "factory-exit-cost" }, gz.exitCost(f.exit_cost, true));
  }

  function trouble(f) {
    var out = [];
    (f.trouble || []).forEach(function (t) {
      if (t.code === "branch_partly_on_chain") {
        out.push(h("div", { class: "notice warn", "data-code": t.code }, h("b", {}, "Part of your branch is on chain"),
          " because another member left alone. Nothing of yours is at risk. Moving to the next factory with the whole group is no longer possible for this branch."));
      }
    });
    return out;
  }

  /* The lobby that became this factory (16.1 lobby_id). */
  function lobbyLine(f) {
    if (!f.lobby_id) return null;
    return h("p", { id: "factory-lobby" }, "From the lobby ", h("a", { href: (f.role === "host" ? "#/host/lobby/" : "#/lobby/") + f.lobby_id }, u.quoted(f.name)),
      f.role === "host" ? ", which you hosted." : ", which you joined.");
  }

  gz.screens.factory = {
    title: "Factory", nav: "factories", topics: ["factory", "status", "activity", "chain", "payments"],
    render: function (params) {
      var id = params[0];
      return Promise.all([api.get("/factories/" + id), api.get("/factories/" + id + "/dates"), gz.payments.look("?limit=1")]).then(function (r) {
        var f = r[0], dates = r[1].dates || [], fu = f.funding || {}, live = f.state === "live";
        var doubt = f.state === "awaiting_funding" && inDoubt();
        return h("div", { id: "factory", "data-state": f.state },
          h("p", { class: "crumb" }, h("a", { href: "#/" }, "Home"), " › ", h("a", { href: "#/factories" }, "Factories")),
          h("h1", {}, u.quoted(f.name)),
          h("p", {}, ui.pill(W.known(W.factoryStates, f.state), live ? "green" : "gold"), " ", f.role === "host" ? ui.pill("You host", "gold") : ui.pill("Member", "grey"),
            typeof f.members === "number" ? " " + u.count(f.members, "member", "members") : ""),
          lobbyLine(f),
          headline(f), trouble(f),
          f.role === "host" ? gz.exits.recoveryCard(f) : null,
          f.exit_progress ? gz.exits.leaveCard(f.id, f.exit_progress) : null,
          yours(f, r[2]),
          exitCostCard(f),
          h("section", { class: "card", id: "factory-dates" }, h("h2", {}, "Dates"), dates.length ? ui.dates(dates) : h("p", { class: "mute" }, "No dates."),
            doubt ? h("p", { class: "small" }, "Dates are worked out from the clock while the servers disagree, so they may come early, never late.") : null),
          h("section", { class: "card", id: "factory-funding", "data-confirmations": typeof fu.confirmations === "number" ? fu.confirmations : "", "data-needed": typeof fu.needed === "number" ? fu.needed : "" },
            h("h2", {}, "Funding"), ui.facts([
            ["Amount", u.sats(fu.amount_sat), f.role === "host" ? "Your coins: you funded this factory." : "The host's coins. Members bring none."],
            ["State", W.known(W.funding, fu.state)],
            ["Confirmations", typeof fu.confirmations === "number" ? u.number(fu.confirmations) + " of " + u.number(fu.needed) + (fu.confirmations >= fu.needed ? " needed" : "")
              : "not seen yet since the app started; the chain servers are asked again"],
            ["Transaction", u.shortHex(fu.txid)]
          ])),
          tree(f),
          h("section", { class: "card" }, h("h2", {}, "Host"), ui.facts([
            ["Host", u.quoted(f.host && f.host.alias)],
            ["Link", f.host && f.host.link === "connected" ? "Connected" : f.host && f.host.link ? String(f.host.link) : "not followed here yet"]
          ])),
          ui.terms(f.terms, "Terms of this factory"),
          f.saved_copy_activity_id ? h("p", {}, h("a", { href: "#/activity/" + f.saved_copy_activity_id }, "The terms as they were when you joined (a saved copy that never changes)")) : null);
      });
    }
  };

  /* The factories, live first (audit G3; UX plan SC-2): each with its next date first. */
  var ACTIVE = ["awaiting_funding", "live", "exiting", "funding_reorganised"];
  function row(f) {
    var d = f.next_date;
    return h("li", { "data-id": f.id, "data-state": f.state },
      h("a", { href: "#/factory/" + f.id }, u.quoted(f.name)), " ",
      ui.pill(W.known(W.factoryStates, f.state), f.state === "live" ? "green" : ACTIVE.indexOf(f.state) >= 0 ? "gold" : "grey"), " ",
      f.role === "host" ? ui.pill("You host", "gold") : null,
      h("div", { class: "t" }, d ? W.when(d) + " · " + W.known(W.dateKinds, d.kind) + ". " : "",
        f.state === "ended" && typeof f.ended_at === "number" ? "Ended " + u.day(f.ended_at, true) + ". " : "",
        f.state === "abandoned" ? (f.still_watched ? "Never funded; still watched. " : "Never funded; no longer watched. ") : "",
        typeof f.members === "number" ? u.count(f.members, "member", "members") + ". " : "",
        f.funding && typeof f.funding.confirmations === "number" ? u.count(f.funding.confirmations, "confirmation", "confirmations") + "." : ""));
  }

  gz.screens.factories = {
    title: "Factories", nav: "factories", topics: ["factory", "status", "chain"],
    render: function () {
      return api.factories().then(function (page) {
        var now = h("ul", { class: "log", id: "factories-now" }), past = h("ul", { class: "log", id: "factories-past" });
        (page.items || []).forEach(function (f) { (ACTIVE.indexOf(f.state) >= 0 ? now : past).appendChild(row(f)); });
        return h("div", {}, h("h1", {}, "Factories"),
          h("p", { class: "lead" }, "Every factory you are in or host, with its next date first."),
          page.incomplete ? ui.factoriesIncomplete(page) : null,
          h("section", { class: "card" }, h("h2", {}, "Live and starting"), now.firstChild ? now
            : h("p", { class: "mute" }, page.incomplete ? "None listed." : "You are in no factory and host none now.")),
          h("section", { class: "card" }, h("h2", {}, "Ended or never funded"), past.firstChild ? past : h("p", { class: "mute" }, "None."),
            page.more ? h("p", { class: "mute", id: "factories-older" }, "Only the newest are shown here. Older ones are kept in Gazpacho's records.") : null));
      });
    }
  };
})();
