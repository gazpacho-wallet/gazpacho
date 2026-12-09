// SPDX-License-Identifier: MIT
/* Settings > Diagnostics (spec/diagnostics.md 11.1): the switch with its
   source and end, the space used and the writer's state, the record newest
   first (redacted unless "Show full detail" is asked for, behind a fresh
   sign-in), and Erase (fresh sign-in and the echo).
   Calls: GET/PATCH /settings/diagnostics, GET /diagnostics/entries,
   POST /diagnostics/erase. */
(function () {
  "use strict";
  var gz = window.gz, u = gz.util, h = u.h, ui = gz.ui, api = gz.api;

  var STATES = { writing: "Writing", holding_until_unlock: "Waiting for the unlock to write", failed: "Stopped after an error", off: "Off" };
  var SOURCES = { person: "you", build_default: "this build's default", command_line: "the command line" };
  /* gzd_component_names (program/diag_types.c) */
  var COMPONENTS = ["", "engine", "runner", "port", "signer", "wallet", "chain", "net", "journal", "file", "timer", "program", "api", "watcher", "diag"];

  /* What the screen shows between redraws: the filters and the level. */
  var view = { type: "", component: "", full: false };

  function stateBox(d, redraw) {
    var msg = h("div", { id: "diag-msg" });
    function set(mode) {
      var b = this;
      ui.run(b, msg, function () {
        return api.call("PATCH", "/settings/diagnostics", { mode: mode }).then(function () { redraw(); });
      });
    }
    var until = d.until ? "until " + u.dateTime(d.until) : d.on ? "until the program stops" : "";
    var btns = d.on ? [ui.button("Turn off", function () { set.call(this, "off"); })]
      : [ui.button("On for 1 hour", function () { set.call(this, "1h"); }, "primary"),
        ui.button("On for 24 hours", function () { set.call(this, "24h"); }),
        ui.button("On until the program stops", function () { set.call(this, "until_restart"); })];
    btns.forEach(function (b, i) { b.id = "diag-set-" + i; });
    return h("section", { class: "card", id: "diag-state" }, h("h2", {}, "Diagnostic mode"),
      h("p", { class: "small mute" }, "A record of what Gazpacho did, kept on this computer and sealed with your wallet's key. It is never sent anywhere."),
      ui.facts([
        ["Now", d.on ? "On" : "Off", d.on && d.source ? " (turned on by " + (SOURCES[d.source] || String(d.source)) + ", " + until + ")" : ""],
        ["Writer", STATES[d.state] || String(d.state)],
        ["Space used", u.number(Math.round((d.used_bytes || 0) / 1024)) + " KiB", " of " + u.number(Math.round((d.cap_bytes || 0) / 1048576)) + " MiB"],
        d.dropped_this_run ? ["Lost this run", u.count(d.dropped_this_run, "entry", "entries"), " (the writer fell behind)"] : null,
        ["Kept for", u.count(d.keep_days || 0, "day", "days")]
      ]), d.state === "failed" ? ui.notice("bad", "The record stopped.", "Turn the mode off and on again to retry.") : null,
      msg, ui.actions.apply(null, btns));
  }

  function entryRow(e) {
    var rest = {}, k;
    for (k in e) if (Object.prototype.hasOwnProperty.call(e, k) && k !== "type" && k !== "c" && k !== "t_ms" && k !== "seq") rest[k] = e[k];
    var when = view.full ? u.dateTime(Math.floor(e.t_ms / 1000)) : "+" + u.number(Math.round(e.t_ms / 1000)) + " s";
    return h("li", { "data-seq": String(e.seq) }, h("b", {}, String(e.type)), " ", h("span", { class: "mute" }, String(e.c) + " · " + when),
      h("pre", { class: "small" }, JSON.stringify(rest)));
  }

  function recordBox(redraw) {
    var box = h("section", { class: "card", id: "diag-record" }), list = h("ul", { class: "log", id: "diag-entries" });
    var msg = h("div", { id: "diag-read-msg" }), more = h("button", { type: "button", class: "btn" }, "Older entries"), cursor = null;
    var type = h("input", { id: "diag-type", type: "text", value: view.type, autocomplete: "off", spellcheck: "false" });
    var comp = h("select", { id: "diag-component" });
    COMPONENTS.forEach(function (c) {
      var o = h("option", { value: c }, c || "Every part");
      if (c === view.component) o.selected = true;
      comp.appendChild(o);
    });
    function path() {
      var q = ["limit=50"];
      if (view.full) q.push("level=full");
      if (view.type) q.push("type=" + encodeURIComponent(view.type));
      if (view.component) q.push("component=" + encodeURIComponent(view.component));
      if (cursor) q.push("cursor=" + encodeURIComponent(cursor));
      return "/diagnostics/entries?" + q.join("&");
    }
    function load(btn) {
      return ui.run(btn, msg, function () {
        var get = view.full ? api.act("GET", path(), null, { why: "Full detail shows the record's transaction ids and amounts, so Gazpacho asks for your password again." })
          : api.call("GET", path(), null);
        return get.then(function (r) {
          (r.entries || []).forEach(function (e) { list.appendChild(entryRow(e)); });
          cursor = r.next_cursor || null;
          more.hidden = !cursor;
          if (!list.firstChild) u.add(list, h("li", { class: "mute" }, "Nothing recorded yet."));
          if (r.entries_invalid) u.add(msg, ui.notice("warn", "Some entries could not be read.", u.count(r.entries_invalid, "entry was", "entries were") + " left out."));
          msg.setAttribute("data-keep", "");
        });
      });
    }
    var apply = ui.button("Show", function () {
      view.type = type.value.trim();
      view.component = comp.value;
      cursor = null;
      u.clear(list);
      load(this);
    });
    var level = ui.button(view.full ? "Hide full detail" : "Show full detail", function () {
      view.full = !view.full;
      redraw();
    });
    more.addEventListener("click", function () { load(more); });
    more.hidden = true;
    level.id = "diag-level";
    more.id = "diag-more";
    u.add(box, [h("h2", {}, "The record"),
      h("p", { class: "small mute" }, view.full ? "Full detail: transaction ids, amounts and times as recorded." :
        "Redacted: identifiers replaced, amounts rounded, times counted from the first entry."),
      h("div", { class: "actions" }, h("label", { for: "diag-type" }, "Type "), type, " ", h("label", { for: "diag-component" }, "Part "), comp, apply, level),
      msg, list, ui.actions(more)]);
    load(apply);
    return box;
  }

  function eraseBox(redraw) {
    var msg = h("div", { id: "diag-erase-msg" });
    var btn = h("button", { type: "button", class: "btn danger", id: "diag-erase" }, "Erase the record");
    btn.addEventListener("click", function () {
      ui.confirm({
        title: "Erase the diagnostic record?", yes: "Erase", danger: true,
        /* 11.1 (B-L4); "password" for the spec's "passphrase", by the interface's wording rule */
        body: h("p", {}, "This deletes the record on this device. Copies of this device's files made elsewhere, such as a disk backup, can still be read with your password or your 24 words.")
      }).then(function (yes) {
        if (!yes) return;
        ui.run(btn, msg, function () {
          return api.act("POST", "/diagnostics/erase", { confirm: "erase_diagnostics" }, { why: "Erasing the record cannot be undone, so Gazpacho asks for your password again." })
            .then(function (r) {
              ui.toast("Erased " + u.count(r.segments_deleted || 0, "file", "files") + ".");
              redraw();
            });
        });
      });
    });
    return h("section", { class: "card", id: "diag-erase-box" }, h("h2", {}, "Erase"), msg, ui.actions(btn));
  }

  gz.screens.diagnostics = {
    title: "Diagnostics", nav: "settings", topics: [],   /* no live redraws: they would reload the record */
    render: function () {
      return api.get("/settings/diagnostics").then(function (d) {
        var redraw = function () { gz.app.redraw(); };
        return h("div", {}, h("h1", {}, "Diagnostics"),
          h("p", {}, h("a", { href: "#/settings" }, "Back to Settings")),
          stateBox(d, redraw), recordBox(redraw), eraseBox(redraw));
      });
    }
  };
})();
