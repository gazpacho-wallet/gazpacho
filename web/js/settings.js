// SPDX-License-Identifier: MIT
/* Settings (the words, on-chain coins, watching, connections, lock and
   sign-out), Activity with its saved copies, and About.
   Calls: GET /backup, GET /wallet, POST /wallet/address, POST /wallet/refresh, GET /settings/connections,
   POST /wallet/phrase/reveal, …/check-start, …/check, DELETE /session,
   POST /wallet/lock, POST /session/revoke-all, GET /activity, GET /activity/{id},
   GET /settings/watching/towers (1.0.0; nothing is shown while it answers 501). */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, W = gz.words, ui = gz.ui, api = gz.api;

  /* The last address shown, kept across live redraws: a new one is made only when asked for. */
  var lastAddress = null;
  function showAddress(box, a) {
    u.clear(box);
    u.add(box, [h("pre", { class: "addr" }, a), h("p", { class: "small mute" }, "A new address each time you ask. Send only Signet test coins to it.")]);
  }

  /* The towers (20.2.1): each with its last-heard light, which the program works out
     (green within one status interval, amber within a day, red beyond, grey never). */
  var TOWER_STATE = { live: "live", behind: "behind the chain", not_answering: "not answering",
    lost_data: "has lost data", unchecked: "not checked yet" };
  var LIGHT = { green: "", amber: "warn", red: "bad", grey: "grey" };
  var LIGHT_WORDS = { green: "heard from lately", amber: "not heard from for a while", red: "not heard from for over a day",
    grey: "never heard from" };
  function towersBox(t) {
    if (!t || !Array.isArray(t.towers)) return null;
    var ul = h("ul", { class: "log", id: "towers" });
    t.towers.forEach(function (w) {
      var light = Object.prototype.hasOwnProperty.call(LIGHT, w.last_heard_light) ? w.last_heard_light : "grey";
      ul.appendChild(h("li", { class: "tower" },
        h("span", { class: "dot " + LIGHT[light], title: LIGHT_WORDS[light], "aria-label": LIGHT_WORDS[light] }), " ",
        h("b", {}, u.shortHex(String(w.key))), " ", h("span", { class: "mute" }, String(w.address)), ": ",
        (TOWER_STATE[w.state] || "unknown") + ", " + LIGHT_WORDS[light] + (typeof w.last_heard_at === "number" ? " (" + u.dateTime(w.last_heard_at) + ")" : "") + ". ",
        w.hosts ? "The host's tower: kept, never counted." : w.counts ? "Counts as a copy." : "Does not count now."));
    });
    if (!t.towers.length) ul.appendChild(h("li", {}, "No tower holds your copies."));
    return h("div", {}, h("h3", {}, "Towers"), ul);
  }

  function lockBox(status) {
    var msg = h("div", { id: "lock-msg" }), watch = status && status.watching && status.watching.state !== "nothing_to_watch";
    var out = ui.button("Sign out", function () { api.signOut(); });
    var lock = h("button", { type: "button", class: "btn danger", id: "lock" }, "Lock the wallet");
    var all = ui.button("Sign out everywhere", function () {
      var btn = this;
      ui.run(btn, msg, function () {
        return api.act("POST", "/session/revoke-all", { confirm: "revoke_all" }, { why: "This signs out every window and cancels every code, so Gazpacho asks for your password." })
          .then(function () { api.dropSession("you"); });
      });
    });
    out.id = "sign-out";
    lock.addEventListener("click", function () {
      ui.confirm({
        title: "Lock the wallet?", yes: "Lock", danger: true,
        body: h("div", {},
          h("p", {}, "While locked, Gazpacho joins nothing, signs nothing and answers no host until you type your password."),
          watch ? h("p", { id: "lock-warning" }, h("b", {}, "While locked, nobody watches your factories and nothing leaves in time. "), "Nothing of yours is inside them to take out; Gazpacho checks what happened when you unlock.") : null)
      }).then(function (yes) {
        var body = { confirm: "lock_wallet" };
        if (!yes) return;
        if (watch) body.confirm_locked = "nobody_watching";
        ui.run(lock, msg, function () {
          return api.act("POST", "/wallet/lock", body, { why: "Locking while something needs watching is like going offline, so Gazpacho asks for your password." }).then(function (r) {
            if (r && r.wallet === "locked") { api.dropSession("locked"); return; }
            ui.toast("Your signatures are out, so the lock waits until signing ends.");
            gz.app.refreshStatus(false);
          });
        });
      });
    });
    return h("section", { class: "card", id: "session-box" }, h("h2", {}, "Sign out and lock"),
      h("p", {}, "Signing out closes this browser's session; the wallet stays unlocked and keeps working. Locking drops the wallet's key from memory: it then does nothing for you until you unlock it."),
      msg, ui.actions(out, all, lock));
  }

  /* GET/PUT /signing. A change takes effect at the next start (confirmation C1);
     to auto only behind a fresh sign-in, with the echo (review H1). */
  function signingBox(sg) {
    var box = h("section", { class: "card", id: "signing-box" }), msg = h("div", { id: "signing-msg" });
    function draw(g, saved) {
      var list = h("div", { class: "choices", role: "radiogroup", "aria-label": "How Gazpacho signs in lobbies" }), want = g.pending || g.member_signing;
      var save = h("button", { type: "button", class: "btn", id: "signing-save" }, "Save");
      u.clear(box);
      (g.available || ["at_join", "auto"]).forEach(function (v) {
        var id = "signing-" + v, r = h("input", { type: "radio", name: "member_signing", id: id, value: v });
        r.checked = v === want;
        list.appendChild(h("div", { class: "choice" }, r, " ", h("label", { for: id }, W.known(W.signingNames, v)),
          h("p", { class: "small mute" }, W.signing[v] || "")));
      });
      save.addEventListener("click", function () {
        var pick = list.querySelector("input:checked"), v = pick ? pick.value : null, body;
        if (!v || v === want) return;
        body = { based_on_version: g.version, member_signing: v };
        if (v === "auto") body.confirm_member_signing = "auto";
        ui.run(save, msg, function () {
          return api.act("PUT", "/signing", body, { why: "Letting Gazpacho sign by itself changes what it does for you, so it asks for your password again." })
            .then(function (r) { draw(r, true); });
        });
      });
      u.add(box, [h("h2", {}, "Signing in lobbies"),
        h("p", { id: "signing-now" }, h("b", {}, "In force now: "), W.known(W.signingNames, g.member_signing) + "."),
        g.pending ? h("p", { id: "signing-pending" }, h("b", {}, "From the next start: "), W.known(W.signingNames, g.pending) + ".") : null,
        h("p", { class: "small" }, W.signing[g.member_signing] || ""),
        list, msg, ui.actions(save)]);
      if (saved) {
        u.add(msg, ui.notice("ok", W.SIGNING_SAVED));
        msg.setAttribute("data-keep", "");
      }
    }
    if (!sg) return null;
    draw(sg, false);
    return box;
  }

  function chainBox(c) {
    var rows = h("tbody", {}), hosts = h("ul", { class: "log" });
    ((c.chain && c.chain.servers) || []).forEach(function (s) {
      rows.appendChild(h("tr", {}, h("th", { scope: "row" }, String(s.name)), h("td", {}, String(s.operator)),
        h("td", {}, s.state === "ok" ? "Answering" : W.known({ catching_up: "Still loading", lagging: "Behind", disagrees: "Disagrees", unreachable: "Not answering" }, s.state)),
        h("td", {}, typeof s.height === "number" ? u.number(s.height) : "")));
    });
    (c.hosts || []).forEach(function (x) {
      hosts.appendChild(h("li", {}, String(x.address), h("div", { class: "t" }, "Key " + u.shortHex(x.key) + " · " + (x.source === "added" ? "added by you" : x.source === "built_in" ? "built in" : String(x.source)))));
    });
    return h("section", { class: "card", id: "connections" }, h("h2", {}, "Connections"),
      h("p", { class: "small mute" }, "Gazpacho trusts its view of the chain only while two servers from two different operators agree."),
      h("div", { class: "tablewrap" }, h("table", {}, h("caption", {}, "Chain servers"),
        h("thead", {}, h("tr", {}, h("th", { scope: "col" }, "Server"), h("th", { scope: "col" }, "Operator"), h("th", { scope: "col" }, "State"), h("th", { scope: "col" }, "Block"))), rows)),
      ui.actions(h("a", { class: "btn", href: "#/settings/chain", id: "chain-sources-link" }, "Choose chain sources")),
      h("h3", {}, "Hosts the app knows"), (c.hosts || []).length ? hosts : h("p", { class: "mute" }, "None yet. Add one on Lobbies."));
  }

  function chainCoins(w) {
    var msg = h("div", { id: "address-msg" }), addr = h("div", { id: "address" });
    if (lastAddress) showAddress(addr, lastAddress);
    var btn = ui.button("Show a new address", function () {
      var b = this;
      ui.run(b, msg, function () {
        return api.call("POST", "/wallet/address", {}).then(function (r) {
          lastAddress = r.address;
          showAddress(addr, r.address);
        });
      });
    });
    var again = ui.button("Check again", function () {
      var b = this;
      ui.run(b, msg, function () {
        return api.call("POST", "/wallet/refresh", {}).then(function () {
          return new Promise(function (ok) { setTimeout(ok, 2000); });
        }).then(function () { gz.app.redraw(); });
      });
    });
    /* no figure yet (18, state): said in words, never shown as 0 */
    var unknown = w.free_sat === null ? ui.notice("warn", "Not known yet.", w.state === "not_open"
      ? "This wallet's coins are not being read, so Gazpacho cannot say what it owns. This does not mean it owns nothing."
      : "Gazpacho is still reading this wallet's coins.") : null;
    return h("section", { class: "card", id: "onchain", "data-wallet-state": w.state || "" }, h("h2", {}, "On chain"), unknown || ui.facts([
      ["Free", u.sats(w.free_sat)], ["Not confirmed yet", u.sats(w.unconfirmed_sat)], ["Set aside for hosting", u.sats(w.set_aside_sat)],
      ["Coins", u.count((w.coins || []).length, "coin", "coins")]
    ]), !unknown && w.chain_view === "in_doubt" ? ui.notice("warn", "These figures may be old.", "The chain view is in doubt, as of block " + u.number(w.as_of_height) + ".") : null,
    addr, msg, ui.actions(btn, again));
  }

  /* 15.7: the host's speed-up output for fundings. Moves no coin, so no fresh sign-in. */
  var SPEED_UP = {
    auto: "When the funding's rate is low (up to 1 sat/vB): keep change that can speed it up (recommended)",
    always: "Always keep change that can speed it up", never: "Never: the funding cannot be sped up if it gets stuck"
  };
  function hostingBox(setup) {
    var msg = h("div", { id: "setup-msg" }), sel;
    if (setup === null) {
      return h("section", { class: "card", id: "hosting-setup" }, h("h2", {}, "Hosting: speeding up a stuck funding"),
        h("p", { class: "mute" }, "This build sets it with the program's option --speed-up-output, not on this page."));
    }
    sel = h("select", { id: "speed-up-output" });
    Object.keys(SPEED_UP).forEach(function (k) { sel.appendChild(h("option", { value: k, selected: setup.speed_up_output === k ? "" : null }, SPEED_UP[k])); });
    var save = ui.button("Save", function () {
      ui.run(save, msg, function () {
        return api.call("PUT", "/host/setup", { based_on_version: setup.version, speed_up_output: sel.value }).then(function () {
          ui.toast("Saved. It applies to the next funding.");
          gz.app.redraw();
        });
      });
    });
    return h("section", { class: "card", id: "hosting-setup" }, h("h2", {}, "Hosting: speeding up a stuck funding"),
      h("p", {}, "A funding that gets stuck can be sped up only through change it pays back to this wallet. Without it, a stuck funding waits for its deadline, and then the lobby ends and the members are released. The coins stay yours."),
      h("div", { class: "field" }, h("label", { for: "speed-up-output" }, "Keep change to speed up a funding"), sel), msg, ui.actions(save));
  }

  /* Owner decision Q11 (row 236): notifications. The program's own desktop
     notifications are its part; this page's fallback works only while it is
     open in a tab. The text is always the same and names nothing (UX-S7). */
  function notifyBox() {
    var N = window.Notification, msg = h("div", { id: "notify-msg" }), state = N ? N.permission : "unavailable";
    var ask = ui.button("Tell me when Gazpacho needs me", function () {
      if (!N) return;
      Promise.resolve(N.requestPermission()).then(function () { gz.app.redraw(); });
    });
    return h("section", { class: "card", id: "notify" }, h("h2", {}, "Notifications"),
      h("p", {}, "When something needs you, this page can show a notification while it is open in a tab, even in the background. It says only \"" + gz.app.NOTE_TEXT + "\": no amount, address, factory or host, because it can show on a locked screen."),
      h("p", { id: "notify-state" }, state === "granted" ? "On for this browser." : state === "denied" ? "Blocked in this browser's settings." : state === "unavailable" ? "This browser cannot show notifications." : "Off."),
      state === "default" ? ui.actions(ask) : null, msg);
  }

  gz.screens.settings = {
    title: "Settings", nav: "settings", topics: ["status", "chain", "settings", "wallet"],
    render: function () {
      return Promise.all([api.get("/backup"), api.get("/wallet"), api.get("/settings/connections"),
        api.get("/signing").catch(function () { return null; }),
        api.get("/host/setup").catch(function (e) { if (e.code === "not_in_this_release") return null; throw e; }),
        api.get("/settings/watching/towers").catch(function () { return null; })]).then(function (r) {
        var b = r[0].words || {}, s = gz.app.status || {}, wt = s.watching || {};
        return h("div", {},
          h("h1", {}, "Settings"),
          h("section", { class: "card", id: "words-box" }, h("h2", {}, "The 24 words"),
            h("p", { id: "words-state" }, b.checked_at ? "Checked on " + u.dateTime(b.checked_at) + "." : "Not checked yet. Without them written down correctly, a lost computer is a lost wallet."),
            ui.actions(h("a", { class: "btn", href: "#/settings/words" }, "Show or check the words"))),
          chainCoins(r[1]),
          h("section", { class: "card", id: "diag-link" }, h("h2", {}, "Diagnostics"),
            h("p", { class: "small mute" }, "A record of what Gazpacho did, kept on this computer, for finding a problem."),
            ui.actions(h("a", { class: "btn", href: "#/settings/diagnostics" }, "Open diagnostics"))),
          h("section", { class: "card", id: "watching" }, h("h2", {}, "Watching"),
            h("p", {}, h("b", {}, "Who watches: "), W.known(W.watching, wt.state) + "."),
            h("p", { class: "small mute" }, "Watching runs only while the app runs, unlocked. In this build nothing of yours is inside a factory, so there is nothing to take out."),
            towersBox(r[5])),
          signingBox(r[3]),
          notifyBox(),
          chainBox(r[2]),
          hostingBox(r[4]),
          lockBox(s),
          s.interface && s.interface.peer_check === "unavailable" ? ui.notice("warn", "Other accounts on this computer can reach Gazpacho's page;", "your password is what keeps them out.") : null,
          h("p", {}, h("a", { href: "#/about" }, "About Gazpacho")));
      });
    }
  };

  /* The words, from Settings: shown with the passphrase typed for that request; checked the same way. */
  gz.screens.words = {
    title: "The 24 words", nav: "settings", topics: [],
    render: function () {
      var body = h("div", { id: "words-body" }), msg = h("div", {});
      function menu() {
        u.clear(body);
        u.add(body, [msg, ui.actions(
          ui.button("Show the 24 words", function () { gz.access.revealInto(body, msg, function () { u.clear(msg); menu(); }); }, "primary"),
          ui.button("Check the words", function () {
            u.clear(body);
            body.appendChild(gz.access.checkForm(function () { u.clear(msg); u.add(msg, ui.notice("ok", "Checked.", "Your words are written down correctly.")); gz.app.refreshStatus(false); menu(); },
              ui.button("Cancel", menu)));
          }))]);
      }
      menu();
      return Promise.resolve(h("div", {},
        h("p", { class: "crumb" }, h("a", { href: "#/settings" }, "Settings")),
        h("h1", {}, "The 24 words"),
        h("p", { class: "lead" }, "Your 24 words bring back your keys and on-chain coins on any computer. Anyone who has them has your keys."),
        h("p", { class: "small mute" }, gz.access.ASKED),
        body));
    }
  };

  /* ---- activity ---- */
  var show = "all";

  /* An entry's own words for its params (19; Slice 1.5 kinds, UX-S1). */
  var STARTED = { host: "You started it.", you: "You started it.", automatic: "It started by itself at the factory's timeout." };
  var ENDED = { host_timeout_recovered: "The factory's coins are back in this wallet.", tree_path_done: "Your branch is on chain." };
  /* Reported while locked and not yet found on chain (UX-D3 (a), owner Q10):
     only the mark is shown; its params and saved copy are not facts yet. */
  function unchecked(a) {
    return a.written_while_locked === true && typeof a.chain_checked_at !== "number";
  }
  /* its headline while unchecked: what was reported, not what happened (UX plan: "Reported while locked: ...") */
  function reported(label) {
    return "Reported while locked: " + label.charAt(0).toLowerCase() + label.slice(1);
  }
  function entry(a) {
    var p = unchecked(a) ? {} : a.params || {}, more = [];
    if (Array.isArray(p.failures)) more.push(W.failuresText(p.failures));
    if (p.nothing_signed === true) more.push("Nothing was signed. Nothing moved.");
    if (p.started_by && W.lookup(STARTED, p.started_by)) more.push(STARTED[p.started_by]);
    if (typeof p.amount_sat === "number" && a.kind === "host_recovery_swept") more.push(u.sats(p.amount_sat) + " back in this wallet.");
    if (p.ended_how && W.lookup(ENDED, p.ended_how)) more.push(ENDED[p.ended_how]);
    return h("li", { "data-kind": a.kind, "data-who": a.who_decided },
      h("span", { class: "t" }, u.dateTime(a.at) + " · "), h("b", {}, unchecked(a) ? reported(W.known(W.activityKinds, a.kind)) : W.known(W.activityKinds, a.kind)),
      h("span", { class: "mute" }, " · decided by " + W.known(W.who, a.who_decided) + (a.rule && a.rule.code ? ", under " + W.known(W.rules, a.rule.code) : "")),
      a.written_while_locked === true ? h("div", { class: "cond-warn", "data-mark": "locked" }, typeof a.chain_checked_at === "number"
        ? "Reported while locked · checked on chain " + u.day(a.chain_checked_at, true) + "."
        : "Reported while locked, not yet checked on chain. Not shown as fact until Gazpacho finds the transaction.") : null,
      more.length ? h("div", {}, more.join(" ")) : null,
      a.has_saved_copy === true && !unchecked(a) ? h("div", {}, h("a", { href: "#/activity/" + a.id }, "The saved copy")) : null);
  }

  /* The saved copy of a spend: the ledger's shape (#186: txid, amount_sat, ...)
     or the UX plan's (UX-S4: txids, in_sat, out_sat, ...). */
  function spendList(s) {
    var rate = s.fee_rate_sat_per_kvb != null ? s.fee_rate_sat_per_kvb : s.feerate_sat_per_kvb;
    var rows = [["Transaction", s.txid || (Array.isArray(s.txids) ? s.txids.join(", ") : null)],
      ["In", s.in_sat == null ? null : u.sats(s.in_sat)], ["Out", s.out_sat == null ? null : u.sats(s.out_sat)],
      ["Amount", s.amount_sat == null ? null : u.sats(s.amount_sat)], ["Fee", s.fee_sat == null ? null : u.sats(s.fee_sat)],
      ["Fee rate", rate == null ? null : String(rate / 1000) + " sat/vB"], ["Replaces", s.replaces_txid],
      ["To", s.destination_index != null ? "this wallet, address index " + u.number(s.destination_index)
        : s.destination == null ? null : s.destination === "own_wallet" ? "your own wallet" : "the factory"]];
    return h("ul", { id: "saved-spend" }, rows.filter(function (r) { return r[1] != null; }).map(function (r) { return h("li", {}, r[0] + ": " + r[1]); }));
  }

  gz.screens.activity = {
    title: "Activity", nav: "activity", topics: ["activity"],
    render: function () {
      return api.get("/activity?show=" + show).then(function (page) {
        var ul = h("ul", { class: "log", id: "activity" }), tabs = h("nav", { class: "sub", "aria-label": "Show" });
        [["all", "Everything"], ["by_app", "Done by the app alone"], ["refusals", "Refusals"]].forEach(function (t) {
          tabs.appendChild(h("a", { href: "#/activity", "aria-current": show === t[0] ? "page" : null, onclick: function (ev) { ev.preventDefault(); show = t[0]; gz.app.go("/activity"); } }, t[1]));
        });
        (page.items || []).forEach(function (a) {
          /* the server filters by `show`; kept here too, for a backend that does not */
          if (show === "refusals" && a.kind !== "refused") return;
          if (show === "by_app" && W.byItself.indexOf(a.who_decided) < 0) return;   /* the app, the watcher, a tower (UX-S3) */
          ul.appendChild(entry(a));
        });
        return h("div", {}, h("h1", {}, "Activity"),
          h("p", { class: "lead" }, "What happened, newest first: what you did, and everything the app did by itself, with who decided and the rule that allowed it."),
          tabs, ul.firstChild ? ul : h("p", { class: "mute" }, show === "all"
            ? "Nothing has happened yet. Everything you do, and everything the app does by itself, appears here." : "Nothing here yet."));
      });
    }
  };

  gz.screens.activityOne = {
    title: "Saved copy", nav: "activity", topics: [],
    render: function (params) {
      return api.get("/activity/" + params[0]).then(function (a) {
        var sc = a.saved_copy, cond = h("ul", {}), k;
        if (sc && sc.conditions) {
          for (k in sc.conditions) cond.appendChild(h("li", {}, W.known(W.conditionNames, k) + ": " + ui.value(sc.conditions[k])));
        }
        return h("div", {},
          h("p", { class: "crumb" }, h("a", { href: "#/activity" }, "Activity")),
          h("h1", {}, unchecked(a) ? reported(W.known(W.activityKinds, a.kind)) : W.known(W.activityKinds, a.kind)),
          h("ul", { class: "log" }, entry(a)),
          sc && unchecked(a) ? h("p", { class: "mute", id: "saved-unchecked" }, "Its saved copy is shown once Gazpacho finds the transaction on chain.")
          : sc ? h("div", {},
            ui.notice("", "A saved copy.", "Stored on " + u.dateTime(sc.saved_at) + ", when this happened. It never changes, whatever the lobby or your conditions are today."),
            sc.terms ? ui.terms(sc.terms, "The terms, as they were") : null,
            sc.fit ? h("div", {}, h("h2", {}, "The fit check, as it was"), ui.fitTable(sc.fit)) : null,
            sc.spend ? h("div", {}, h("h2", {}, "The transaction, as it was made"), spendList(sc.spend)) : null,
            sc.conditions ? h("div", {}, h("h2", {}, "Your conditions, as copied then"), cond) : null) : h("p", { class: "mute" }, "This entry has no saved copy."));
      });
    }
  };

  gz.screens.about = {
    title: "About", nav: "settings", topics: [],
    render: function () {
      var v = api.version || {};
      return Promise.resolve(h("div", { class: "longtext" },
        h("p", { class: "crumb" }, h("a", { href: "#/settings" }, "Settings")),
        h("h1", {}, "About Gazpacho"),
        h("p", {}, "Program " + String(v.program) + ", local API " + String(v.api) + ", network " + String(v.network) + "."),
        h("h2", {}, "Dedication"),
        h("p", {}, "Gazpacho is dedicated to the developers who paid for our freedom to hold our own keys."),
        h("h2", {}, "Credits"),
        h("p", {}, "The SuperScalar design by ZmnSCPxj and its reference code; libsecp256k1 and libsecp256k1-zkp; OpenSSL's libcrypto; libsodium; llhttp; the Lightning and Bitcoin specifications; the EFF's large word list for the suggested password (CC BY 3.0 US); the BIP 39 English word list."),
        h("h2", {}, "Licences"),
        h("p", {}, "Gazpacho is under the MIT licence. The licence texts of the libraries it is built on come with the program's source.")));
    }
  };
})();
