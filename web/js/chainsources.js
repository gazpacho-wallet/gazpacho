// SPDX-License-Identifier: MIT
/* Settings > Chain sources (spec/local-api.md 20.3.1, D-chainwire-3 to -9): the sources in use with what each
   says now, a source unreachable (waiting, and the person's acceptance of the other alone), a change waiting for
   its sources to catch up (and the person's "swap now"), an Electrum server's key to confirm, and the form that
   changes the sources (an own node, an Electrum server, an Esplora server; one to four). Every change is kind A:
   the password in the request, with every host shown and repeated.
   Calls: GET/PATCH /settings/connections, POST /settings/connections/chain/key, .../chain/accept-one-source,
   .../chain/swap-now. */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, ui = gz.ui, api = gz.api;

  var KINDS = [["own-node", "My own node (Bitcoin Core)"], ["electrum", "Electrum server"], ["esplora", "Esplora server"]];
  var KIND_WORDS = { "own-node": "Own node", electrum: "Electrum", esplora: "Esplora" };
  var HINTS = {
    "own-node": "HOST:PORT,cookie=/PATH (or user=NAME,password-file=/PATH). Never the password itself.",
    electrum: "HOST:PORT (TLS on), or HOST:PORT,tls=off on this computer only.",
    esplora: "The server's API address, starting with https."
  };
  var STATE = { ok: "Answering", catching_up: "Checking", lagging: "Behind", disagrees: "Disagrees", unreachable: "Not answering",
    key_unconfirmed: "Key not confirmed", key_changed: "Showed another key: refused", wrong_network: "Another network: refused",
    refused: "Refused" };
  var PENDING = { syncing: "Checking the new sources", held: "Held back", ready: "Ready: switching over" };

  /* The form between live redraws: what the person typed is kept. */
  var draft = null;

  /* A refused change of the sources: the general words for the code, then the program's own reason for this
     source (params.reason, spec/local-api.md 20.3.1: its words, never the text that was sent). */
  function refusal(e) {
    var box = ui.error(e);
    if (box && e && e.params && typeof e.params.reason === "string" && e.params.reason)
      u.add(box, h("span", { class: "src-why" }, " " + e.params.reason + "."));
    return box;
  }

  /* What the program shows as a source's name: its settings up to the first comma (gz_source_address). */
  function addressOf(settings) { return String(settings).split(",")[0].trim(); }

  function stateOf(s) { return Object.prototype.hasOwnProperty.call(STATE, s.state) ? STATE[s.state] : "Unknown"; }

  function keyCell(s, redraw) {
    if (s.kind !== "electrum" || typeof s.key !== "string" && s.key_confirmed !== true) return "";
    if (s.key_confirmed && s.state !== "key_changed") return h("span", { class: "mute" }, "Key confirmed");
    if (typeof s.key !== "string") return h("span", { class: "mute" }, "No key shown yet");
    var msg = h("div", {});
    var btn = ui.button("Confirm this key", function () {
      u.clear(msg);
      ui.askPassphrase({
        title: "Confirm the server's key?", button: "Confirm the key",
        why: "Confirming a server's key changes where Gazpacho reads the chain. Type your password to confirm.",
        extra: h("div", {},
          h("p", {}, s.state === "key_changed"
            ? h("b", {}, "This server now shows another key than the one you confirmed. ")
            : "Gazpacho uses an Electrum server over TLS only with a key you confirmed. ",
            "Check this key with the server's operator before you confirm it:"),
          h("pre", { class: "addr", id: "key-to-confirm" }, s.key)),
        run: function (pass) {
          return api.call("POST", "/settings/connections/chain/key", { address: s.name, key: s.key, confirm_key: s.key, passphrase: pass });
        }
      }).then(function () { redraw(); }, function (e) { if (e.code !== "cancelled") u.add(msg, ui.error(e)); });
    });
    btn.setAttribute("data-key-for", s.name);
    return h("div", {}, h("code", { class: "small" }, u.shortHex(s.key)), " ", btn, msg);
  }

  function table(caption, list, redraw, id) {
    var rows = h("tbody", {});
    list.forEach(function (s) {
      rows.appendChild(h("tr", { "data-source": s.name },
        h("th", { scope: "row" }, KIND_WORDS[s.kind] || "?"), h("td", {}, String(s.name)), h("td", {}, String(s.operator)),
        h("td", { class: "src-state" }, stateOf(s), s.last_error ? h("div", { class: "small mute" }, String(s.last_error)) : null),
        h("td", {}, typeof s.height === "number" ? u.number(s.height) + (s.behind ? " (" + u.number(s.behind) + " behind)" : "") : ""),
        h("td", {}, keyCell(s, redraw))));
    });
    return h("div", { class: "tablewrap" }, h("table", { id: id }, h("caption", {}, caption),
      h("thead", {}, h("tr", {}, ["Kind", "Address", "Operator", "State", "Block", "Key"].map(function (t) {
        return h("th", { scope: "col" }, t);
      }))), rows));
  }

  function formBox(c, redraw) {
    var ch = c.chain || {}, msg = h("div", { id: "sources-msg" }), list = h("div", { id: "source-rows" });
    if (!draft) {
      draft = { rows: (ch.servers || []).map(function (s) { return { kind: s.kind, settings: s.settings || "" }; }), accept: false };
      if (!draft.rows.length) draft.rows.push({ kind: "own-node", settings: "" });
    }
    function rowsDraw() {
      u.clear(list);
      draft.rows.forEach(function (r, i) {
        var sel = h("select", { "aria-label": "Kind of source " + (i + 1), class: "src-kind" });
        KINDS.forEach(function (k) {
          var o = h("option", { value: k[0] }, k[1]);
          if (k[0] === r.kind) o.selected = true;
          sel.appendChild(o);
        });
        var f = ui.field("Source " + (i + 1), { type: "text", value: r.settings, class: "src-settings", autocapitalize: "off",
          spellcheck: "false" }, HINTS[r.kind]);
        sel.addEventListener("change", function () { r.kind = sel.value; rowsDraw(); });
        f.input.addEventListener("input", function () { r.settings = f.input.value; });
        var rm = ui.button("Remove", function () { draft.rows.splice(i, 1); rowsDraw(); });
        rm.disabled = draft.rows.length < 2;
        list.appendChild(h("div", { class: "src-row" }, sel, f.wrap, rm));
      });
      add.disabled = draft.rows.length >= 4;
    }
    var add = ui.button("Add a source", function () { draft.rows.push({ kind: "electrum", settings: "" }); rowsDraw(); });
    var acc = h("input", { type: "checkbox", id: "accept-one" });
    acc.checked = draft.accept;
    acc.addEventListener("change", function () { draft.accept = acc.checked; });
    var limit = (ch.one_source && ch.one_source.limit) || "One source can hide a transaction from you.";
    /* every source set here has one operator, you, however many there are (20.3): the limit is always accepted */
    var one = h("div", { class: "cond-warn", id: "one-source-accept" }, h("label", { for: "accept-one" }, acc, " ",
      "Sources you set here count as one operator, you: they are not compared with another operator's. ",
      h("b", {}, limit), " I accept this."));
    var save = ui.button("Save the sources", function () {
      var sources = draft.rows.map(function (r) { return { kind: r.kind, settings: r.settings.trim() }; });
      var hosts = sources.map(function (r) { return addressOf(r.settings); });
      u.clear(msg);
      ui.askPassphrase({
        title: "Change the chain sources?", button: "Change the sources",
        why: "Gazpacho will read the chain from these hosts only. Check every one of them, then type your password.",
        extra: h("ul", { id: "hosts-to-confirm" }, hosts.map(function (a) { return h("li", {}, h("code", {}, a)); })),
        run: function (pass) {
          return api.call("PATCH", "/settings/connections", { based_on_version: c.version, confirm_hosts: hosts, passphrase: pass,
            chain: { sources: sources, accept_one_source: draft.accept } });
        }
      }).then(function () { draft = null; ui.toast("Saved. The sources in use go on until the new ones have caught up."); redraw(); },
        function (e) { if (e.code !== "cancelled") u.add(msg, refusal(e)); });
    }, "primary");
    save.id = "save-sources";
    rowsDraw();
    return h("section", { class: "card", id: "change-sources" }, h("h2", {}, "Change the sources"),
      h("p", { class: "small mute" }, "Two sources of different operators are compared; your own node checks every block itself. " +
        "Saved sources are used from the next start too. While factories are open, the sources in use keep watching until every new source has reached the same block."),
      list, one, ui.actions(add, save), msg);
  }

  /* One source of a compared set unreachable (D-chainwire-3): nothing rests on the other's word until it is back or
     the person accepts, in words, with the password, that the other answers alone; the acceptance ends by itself. */
  function waitingBox(c, redraw) {
    var w = (c.chain || {}).waiting;
    if (!w || !w.on) return null;
    if (w.accepted) {
      /* fix round 2: the acceptance names one source and its absent partner, since when */
      var since = w.accepted_at ? " since " + new Date(w.accepted_at * 1000).toLocaleString() : "";
      return h("div", { id: "chain-waiting" }, ui.notice("warn", "One chain source is unreachable: using " +
        String(w.accepted_source || "the other") + " alone, as you accepted" + since + ".",
        String(w.accepted_absent || w.unreachable) + " is not answering. " + w.limit + ". This ends by itself when it is back, " +
        "or if " + String(w.accepted_source || "the other source") + " stops answering or shows another key; then you are asked again."));
    }
    var msg = h("div", {});
    var btn = ui.button("Use the other sources alone", function () {
      u.clear(msg);
      ui.askPassphrase({
        title: "Use the other sources alone?", button: "Accept",
        why: "Until " + w.unreachable + " is back, Gazpacho would believe the other sources alone. " + w.limit + ". Type your password to accept.",
        run: function (pass) {
          return api.call("POST", "/settings/connections/chain/accept-one-source",
            { confirm: "accept_one_source", confirm_unreachable: w.unreachable, passphrase: pass });
        }
      }).then(function () { redraw(); }, function (e) { if (e.code !== "cancelled") u.add(msg, ui.error(e)); });
    });
    btn.id = "accept-one-now";
    return h("div", { id: "chain-waiting" }, ui.notice("bad", "One chain source is unreachable: waiting.",
      String(w.unreachable) + " is not answering. Gazpacho believes no block or confirmation on the other's word alone; " +
      "a spend of an output it watches is still checked and acted on, and a transaction already signed to protect your funds is still sent."), btn, msg);
  }

  /* A change that cannot complete because the sources in use are gone or wrong (rev415a M2): the person may confirm it. */
  function swapNow(c, redraw) {
    var msg = h("div", {});
    var btn = ui.button("Swap now", function () {
      u.clear(msg);
      ui.askPassphrase({
        title: "Use the new sources now?", button: "Swap now",
        why: "The new sources are put in use without waiting for them to show the block the wallet follows. Do this only if the sources in use are gone or wrong. Type your password to swap.",
        run: function (pass) {
          return api.call("POST", "/settings/connections/chain/swap-now", { confirm: "swap_now", confirm_version: c.version, passphrase: pass });
        }
      }).then(function () { redraw(); }, function (e) { if (e.code !== "cancelled") u.add(msg, ui.error(e)); });
    });
    btn.id = "swap-now";
    return h("div", {}, btn, msg);
  }

  gz.screens.chainSources = {
    title: "Chain sources", nav: "settings", topics: ["chain", "settings"],
    render: function () {
      return api.get("/settings/connections").then(function (c) {
        var ch = c.chain || {}, redraw = function () { gz.app.redraw(); }, p = ch.pending;
        return h("div", {}, h("h1", {}, "Chain sources"),
          h("p", {}, h("a", { href: "#/settings" }, "Back to Settings")),
          ch.sources_disagree ? h("div", { id: "sources-disagree" }, ui.notice("bad", "The sources disagree.",
            "They show different blocks. Gazpacho acts on nothing they say until they agree again.")) : null,
          waitingBox(c, redraw),
          ch.one_source && ch.one_source.on ? h("div", { id: "one-source" }, ui.notice("warn", "One source.", ch.one_source.limit)) : null,
          h("section", { class: "card", id: "sources" }, h("h2", {}, "In use"),
            (ch.servers || []).length ? table("Chain sources in use", ch.servers, redraw, "sources-table")
              : h("p", { class: "mute" }, "No chain source: the app is not reading the chain."),
            ch.start_uses === "command_line" ? h("p", { class: "small mute" }, "This run was started with sources on its command line; those are used at the next start.") : null),
          p ? h("section", { class: "card", id: "pending" }, h("h2", {}, "Waiting to take over"),
            h("p", { id: "pending-state" }, (PENDING[p.state] || "Waiting") + (p.why ? ": " + p.why : ".")),
            table("New sources", p.servers || [], redraw, "pending-table"), p.confirmed ? null : swapNow(c, redraw)) : null,
          formBox(c, redraw));
      });
    }
  };
})();
