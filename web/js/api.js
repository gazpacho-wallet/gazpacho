// SPDX-License-Identifier: MIT
/* The one place that talks to the program (spec/local-api.md).
   - Every request is a same-origin fetch() in its default mode, with a relative
     address: nothing here names a host, so nothing can leave the local API.
   - The session token lives in sessionStorage and in this closure, and travels
     only in the X-Gazpacho-Session header: never a cookie, a URL, localStorage
     or the page (4.4).
   - The event stream is read with fetch(), not EventSource (10.1).
   - A request refreshes the idle timer (X-Gazpacho-User) only when the person
     touched the page in the last two seconds, and never when it was made
     because an event arrived (4.7). */
(function () {
  "use strict";
  var gz = window.gz;
  var KEY = "gz-session";
  var token = null;
  var lastInput = 0;
  var listeners = [];
  var channel = null;
  var pendingAsk = null;
  var tabId = gz.util.requestId();
  var stream = { state: "stopped", ctrl: null, lastId: null, delay: 2000, timer: null, heard: 0, dropped: false,
    relayHeard: 0, takeover: false, tryAt: 0, busyDelay: 2000 };
  var TAKEOVER_MS = 30000;   /* 4.4: another tab takes over after 30 s without a relayed event or keep-alive */
  var quiet = 0;             /* requests made while > 0 are caused by events, never by the person */
  var api = { version: null, session: null };

  function ApiError(status, body) {
    this.status = status;
    this.code = body && typeof body.code === "string" ? body.code : (status ? "http_" + status : "unreachable");
    this.params = body && body.params && typeof body.params === "object" ? body.params : {};
    this.field = body && typeof body.field === "string" ? body.field : null;
  }

  ["pointerdown", "keydown"].forEach(function (name) {
    document.addEventListener(name, function () { lastInput = Date.now(); }, true);
  });

  function setToken(t) {
    token = t || null;
    try {
      if (token) sessionStorage.setItem(KEY, token);
      else sessionStorage.removeItem(KEY);
    } catch (e) { /* storage refused: the token stays in memory for this page only */ }
  }

  function say(message) {
    if (channel) { try { channel.postMessage(message); } catch (e) { /* closed */ } }
  }

  /* The session ended here (sign-out, idle, lock, a session event, a 401). */
  function signedOut(reason, quiet) {
    var had = !!token;
    setToken(null);
    stopEvents();
    if (had && !quiet) say({ type: "signed_out" });
    if (had && gz.app) gz.app.signedOut(reason);
  }

  function call(method, path, body, opts) {
    opts = opts || {};
    var headers = {};
    var sent = token;
    if (body !== undefined && body !== null) headers["Content-Type"] = "application/json";
    if (sent && !opts.noSession) headers["X-Gazpacho-Session"] = sent;
    if (!opts.background && !quiet && Date.now() - lastInput < 2000) headers["X-Gazpacho-User"] = "1";
    return fetch("/api/v1" + path, {
      method: method,
      headers: headers,
      body: body === undefined || body === null ? undefined : JSON.stringify(body),
      cache: "no-store"
    }).then(function (res) {
      if (res.status === 204) return null;
      return res.json().catch(function () { return null; }).then(function (j) {
        var e;
        if (res.ok) return j;
        e = new ApiError(res.status, j);
        if (!opts.keepSession && sent && sent === token) {
          if (e.code === "not_signed_in") signedOut("signed_out");
          else if (e.code === "wallet_locked") signedOut("locked");
        }
        throw e;
      });
    }, function () {
      throw new ApiError(0, null);
    });
  }

  /* A file the program serves once (the diagnostic export, diagnostics 12.3):
     fetched with the session header, as every call, and saved by the browser
     under `name`. Nothing of it is kept in the page. */
  function download(path, name) {
    var headers = {};
    if (token) headers["X-Gazpacho-Session"] = token;
    return fetch("/api/v1" + path, { method: "GET", headers: headers, cache: "no-store" }).then(function (res) {
      if (!res.ok) {
        return res.json().catch(function () { return null; }).then(function (j) { throw new ApiError(res.status, j); });
      }
      return res.blob().then(function (b) {
        var url = URL.createObjectURL(b), a = document.createElement("a");
        a.href = url;
        a.download = name;
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(function () { URL.revokeObjectURL(url); }, 0);
        return b.size;
      });
    }, function () {
      throw new ApiError(0, null);
    });
  }

  /* A call that may need a fresh sign-in (4.8, kind B): when the program asks
     for one, the passphrase is asked for and the same request is sent again. */
  function act(method, path, body, opts) {
    return call(method, path, body, opts).catch(function (e) {
      if (e.code !== "fresh_sign_in_needed") throw e;
      return gz.ui.askPassphrase({
        title: "Type your password again",
        why: (opts && opts.why) || "This changes what Gazpacho does for you, so it asks for your password again.",
        run: function (pass) { return call("POST", "/session/fresh", { passphrase: pass }); }
      }).then(function () { return call(method, path, body, opts); });
    });
  }

  /* ---- session ---- */
  function load() {
    try { token = sessionStorage.getItem(KEY) || null; } catch (e) { token = null; }
  }

  function refreshSession() {
    var ended = null;
    return call("GET", "/session", null, { background: true, keepSession: true }).catch(function (e) {
      if (e.code !== "not_signed_in") throw e;
      ended = e.params && e.params.ended ? e.params.ended : null;   /* why it ended (10.2), for the sign-in page */
      setToken(null);
      return call("GET", "/session", null, { background: true });
    }).then(function (s) {
      if (ended && !s.ended) s.ended = ended;
      if (!s.signed_in && token) setToken(null);
      api.session = s;
      return s;
    });
  }

  function boot() {
    load();
    openChannel();
    return call("GET", "/version", null, { noSession: true, background: true }).then(function (v) {
      api.version = v;
      return refreshSession();
    });
  }

  function adopt(session) {
    setToken(session);
    return refreshSession();
  }

  function signIn(passphrase) {
    return call("POST", "/session", { passphrase: passphrase.normalize("NFC") }, { noSession: true }).then(function (r) {
      setToken(r.session);
      api.session = r;
      return r;
    });
  }

  function start(body) {
    return call("POST", "/session/start", body, { noSession: true }).then(function (r) {
      setToken(r.session);
      return refreshSession();
    });
  }

  function signOut() {
    return call("DELETE", "/session", null, { keepSession: true }).catch(function () { return null; }).then(function () {
      signedOut("you");
    });
  }

  /* ---- other tabs (4.4): hand-over of a normal session, and "signed out" ---- */
  function openChannel() {
    if (channel || !("BroadcastChannel" in window)) return;
    channel = new BroadcastChannel("gazpacho-session-" + location.port);
    channel.onmessage = function (e) {
      var m = e.data;
      if (!m || typeof m.type !== "string") return;
      /* With no hand-over (the tunnel port set, 3.3), a page of this origin may be another
         service's: no message on the channel is trusted at all (review R7). */
      if (api.session && api.session.handover === false) return;
      if (m.type === "ask") {
        if (token && api.session && api.session.signed_in && api.session.kind === "normal" && api.session.handover &&
            typeof m.nonce === "string") {
          say({ type: "offer", nonce: m.nonce, session: token });
        }
      } else if (m.type === "offer") {
        if (pendingAsk && m.nonce === pendingAsk.nonce && typeof m.session === "string") pendingAsk.done(m.session);
      } else if (m.type === "signed_out") {
        signedOut("signed_out", true);
      } else if (m.type === "event") {
        if (following() && typeof m.topic === "string") {
          relayed();
          deliver({ topic: m.topic, id: m.id || null, seq: m.seq });
        }
      } else if (m.type === "tick" || m.type === "leader") {
        if (following()) relayed();
      } else if (m.type === "leader_gone") {
        /* take over at once; a 429 (the old stream not closed yet) is tried again with a growing delay */
        if (following()) { stream.takeover = true; stream.tryAt = Date.now(); }
      }
    };
    window.addEventListener("pagehide", function () {
      var ctrl = stream.ctrl;
      if (stream.state !== "open" && stream.state !== "reconnecting") return;
      stream.ctrl = null;
      if (ctrl) ctrl.abort();         /* free this tab's slot before the others try for it */
      say({ type: "leader_gone", tab: tabId });
    });
  }

  /* Over the cap, this tab follows what other tabs relay ("too_many"), or,
     once a take-over was answered 429 with nothing relayed since, it says it is
     not following ("not_following", 10.3, review M5). A relay brings it back. */
  function following() { return stream.state === "too_many" || stream.state === "not_following"; }
  function relayed() {
    stream.relayHeard = Date.now();
    if (stream.state === "not_following") setStream("too_many");
  }

  /* Ask the other tabs for a session; null after 500 ms without an offer. */
  function askOtherTabs() {
    var b = new Uint8Array(16), nonce = "", i;
    if (!channel) return Promise.resolve(null);
    crypto.getRandomValues(b);
    for (i = 0; i < b.length; i++) nonce += (b[i] < 16 ? "0" : "") + b[i].toString(16);
    return new Promise(function (resolve) {
      var timer = setTimeout(function () { pendingAsk = null; resolve(null); }, 500);
      pendingAsk = { nonce: nonce, done: function (session) { clearTimeout(timer); pendingAsk = null; resolve(session); } };
      say({ type: "ask", nonce: nonce });
    });
  }

  /* ---- the event stream (10) ---- */
  function setStream(state) {
    stream.state = state;
    listeners.forEach(function (fn) { fn({ topic: "stream_state", state: state }); });
  }

  function deliver(ev) {
    if (ev.topic === "session") { signedOut("ended"); return; }
    listeners.forEach(function (fn) { fn(ev); });
  }

  function block(text) {
    var id = null, name = "message", data = "", lines = text.split("\n"), i, line, ev;
    stream.heard = Date.now();
    for (i = 0; i < lines.length; i++) {
      line = lines[i];
      if (line.slice(0, 3) === "id:") id = line.slice(3).trim();
      else if (line.slice(0, 6) === "event:") name = line.slice(6).trim();
      else if (line.slice(0, 5) === "data:") data += line.slice(5).trim();
    }
    if (name !== "change" || !data) {
      /* a keep-alive: tell the tabs that follow through this one that it is alive */
      if (text.charAt(0) === ":") say({ type: "tick", tab: tabId });
      return;
    }
    try { ev = JSON.parse(data); } catch (e) { return; }
    if (!ev || typeof ev.topic !== "string") return;
    if (id) stream.lastId = id;
    say({ type: "event", topic: ev.topic, id: ev.id || null, seq: ev.seq });
    deliver({ topic: ev.topic, id: ev.id || null, seq: ev.seq });
  }

  function retry() {
    if (!token) { setStream("stopped"); return; }
    stream.dropped = true;
    setStream("reconnecting");
    clearTimeout(stream.timer);
    stream.timer = setTimeout(startEvents, stream.delay);
    stream.delay = Math.min(stream.delay * 2, 60000);
  }

  function startEvents() {
    var ctrl, headers;
    if (!token || stream.ctrl) return;
    ctrl = new AbortController();
    stream.ctrl = ctrl;
    headers = { "X-Gazpacho-Session": token };
    if (stream.lastId) headers["Last-Event-ID"] = stream.lastId;
    fetch("/api/v1/events", { headers: headers, signal: ctrl.signal, cache: "no-store" }).then(function (res) {
      var reader, decoder, buf = "";
      if (res.status !== 200) {
        stream.ctrl = null;
        if (res.status === 429) {
          /* Over the cap (10.3): follow the events other tabs relay. Tried again only to take
             over from a tab that is gone (leader_gone, or 30 s with nothing relayed), with a
             growing delay, so two tabs never push each other out in a loop. */
          var tookOver = following();     /* this was a take-over, and it was refused */
          if (!tookOver) stream.relayHeard = Date.now();
          stream.tryAt = Date.now() + stream.busyDelay;
          stream.busyDelay = Math.min(stream.busyDelay * 2, 60000);
          setStream(tookOver ? "not_following" : "too_many");
          return null;
        }
        if (res.status === 401) { signedOut("signed_out"); return null; }
        if (res.status === 423) { signedOut("locked"); return null; }
        if (res.status >= 400 && res.status < 500) { setStream("stopped"); return null; }
        retry();
        return null;
      }
      stream.delay = 2000;
      stream.busyDelay = 2000;
      stream.takeover = false;
      stream.heard = Date.now();
      setStream("open");
      say({ type: "leader", tab: tabId });
      /* Back after a drop: whatever was missed, the page draws again from nothing.
         (The program replays what it still holds after Last-Event-ID; this covers the rest.) */
      if (stream.dropped) { stream.dropped = false; deliver({ topic: "reset" }); }
      reader = res.body.getReader();
      decoder = new TextDecoder();
      function pump() {
        return reader.read().then(function (r) {
          var i;
          if (r.done) {
            if (stream.ctrl === ctrl) { stream.ctrl = null; retry(); }
            return null;
          }
          buf = (buf + decoder.decode(r.value, { stream: true })).replace(/\r\n/g, "\n");
          while ((i = buf.indexOf("\n\n")) >= 0) {
            block(buf.slice(0, i));
            buf = buf.slice(i + 2);
          }
          return pump();
        });
      }
      return pump();
    }).catch(function () {
      if (stream.ctrl === ctrl) { stream.ctrl = null; retry(); }
    });
  }

  function stopEvents() {
    var ctrl = stream.ctrl;
    clearTimeout(stream.timer);
    stream.ctrl = null;
    stream.lastId = null;
    stream.dropped = false;
    stream.delay = 2000;
    stream.busyDelay = 2000;
    stream.takeover = false;
    stream.tryAt = 0;
    if (ctrl) ctrl.abort();
    if (stream.state !== "stopped") setStream("stopped");
  }

  /* A stream that has gone quiet (no event and no keep-alive for 40 s) is opened again. */
  setInterval(function () {
    var ctrl = stream.ctrl;
    if (stream.state === "open" && ctrl && Date.now() - stream.heard > 40000) {
      stream.ctrl = null;
      ctrl.abort();
      retry();
    }
  }, 10000);

  /* A tab over the cap whose relaying tabs are gone takes the stream over (4.4). */
  setInterval(function () {
    var now = Date.now();
    if (!following() || !token || stream.ctrl || now < stream.tryAt) return;
    if (!stream.takeover && now - stream.relayHeard < TAKEOVER_MS) return;
    stream.dropped = true;            /* events may have been missed: draw again from nothing when it opens */
    startEvents();
  }, 1000);

  /* Run fn with requests that never refresh the idle timer (a redraw caused by an event). */
  function quietly(fn) {
    var p;
    quiet++;
    try { p = Promise.resolve(fn()); } catch (e) { p = Promise.reject(e); }
    return p.then(function (r) { quiet--; return r; }, function (e) { quiet--; throw e; });
  }

  api.ApiError = ApiError;
  api.quietly = quietly;
  api.boot = boot;
  api.call = call;
  api.act = act;
  api.get = function (path, opts) { return call("GET", path, null, opts); };
  /* The factories a screen shows (16.1): every watched one (each page of ?show=watched), then the newest page
     of the whole list for the past ones, each factory once. So a live factory is on the screen however many
     past ones are newer. `incomplete`: the list does not show every factory, with the program's `cause`
     (no_memory, unread_record, watched_bound) and, for the bound, how many watched ones are `left_out` of
     `watched`; `more`: older past ones are not in `items`. */
  api.factories = function () {
    var out = { items: [], incomplete: false, cause: null, left_out: 0, watched: 0, more: false }, seen = {};
    function take(p) {
      (p.items || []).forEach(function (f) { if (!seen[f.id]) { seen[f.id] = true; out.items.push(f); } });
      if (p.incomplete === true) {
        out.incomplete = true;
        if (typeof p.incomplete_cause === "string") out.cause = p.incomplete_cause;
        if (typeof p.left_out === "number") out.left_out = p.left_out;
        if (typeof p.watched === "number") out.watched = p.watched;
      }
    }
    function watched(cursor, n) {
      return api.get("/factories?show=watched&limit=200" + (cursor ? "&cursor=" + encodeURIComponent(cursor) : "")).then(function (p) {
        take(p);
        if (p.next_cursor && n >= 50) out.incomplete = true;   /* never expected: said, not hidden */
        return p.next_cursor && n < 50 ? watched(p.next_cursor, n + 1) : null;
      });
    }
    return watched(null, 0).then(function () { return api.get("/factories"); }).then(function (p) {
      take(p);
      out.more = !!p.next_cursor;
      return out;
    });
  };
  api.download = download;
  api.refreshSession = refreshSession;
  api.adopt = adopt;
  api.signIn = signIn;
  api.start = start;
  api.signOut = signOut;
  api.askOtherTabs = askOtherTabs;
  api.hasToken = function () { return !!token; };
  api.onEvent = function (fn) { listeners.push(fn); };
  api.startEvents = startEvents;
  api.stopEvents = stopEvents;
  api.streamState = function () { return stream.state; };
  api.dropSession = function (reason) { signedOut(reason); };
  gz.api = api;
})();
