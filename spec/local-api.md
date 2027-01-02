# The local API: program to interface

Specification draft 6, 2026-12-03. **Draft 6 adds attention codes and a round state for the signing checks (section "Changes in draft 6") and is not itself reviewed.** Draft 5, 2026-11-16, amended 2026-11-17 after its review. **Draft 5 was reviewed once (the review of PR 49, verdict "accept after fixes"; its notes are not in the repository). This text carries those fixes, listed in "Changes after the review of draft 5". A confirmation of them (accept after one Medium fix) asked for C1 to C5, applied as listed at the end of that section.** It closes the fifteen gaps the Slice 1 interface found when it was wired to draft 4 (`docs/ux/slice1-screens.md`, "Gaps"; `docs/handoff/2026-11-15-interface-wiring.md`), and applies the owner's decisions of 13 November (`docs/ux/decisions.md` 16a to 16e: automatic host funding, several lobbies at once, host accountability, member signing modes, understudies). The table "Changes from draft 4", below, maps each gap to its change. Draft 4 (2026-11-12) answered the independent review of draft 3 (`docs/reviews/review-local-api-d3.md`) and was read with its companions by the cross-specification review 1 (`docs/reviews/review-cross-spec-1.md`), whose fixes it carries ("Changes after cross-spec review 1"); it is kept unchanged at `docs/specs-history/local-api-d4.md`, draft 3 (`8e4f9cb`) at `docs/specs-history/local-api-d3.md`, draft 2 at `docs/specs-history/local-api-d2.md`, draft 1 at `docs/specs-history/local-api-d1.md`. The tables of changes from drafts 3, 2 and 1 are kept as those drafts had them.

It replaces the prototype's proposal (`web/API.md` on branch `ui-prototype`), which was written from the screens' side and left the start-up token, paging and the restored wallet undesigned.

This is the interface between the `gazpacho` program (C; host and member in one, with no role question, owner decision 4) and its local web interface (concept H, `docs/ux/concept-h-recommended.html`). The program serves the interface and answers this API. Nothing else talks to it in 1.0.0 except the program's own command line and the test harness.

Items marked **(open)** are listed in section 24. Values marked **proposed** are first choices the owner has not confirmed. Items marked **default, owner to confirm** are conservative choices Slice 1 builds against now; each is listed in section 24.1 with what changes if the owner chooses otherwise.

**Sources.** `web/API.md` and `web/README.md` (`ui-prototype`); `docs/ux/options-map.html` and `docs/ux/concept-h-recommended.html` (`ux-concepts`); `docs/ux/decisions.md`, `docs/SLICE1-WORK.md`, `docs/SLICES.md`, `docs/DESIGN.md`, `docs/THREAT-MODEL.md`, `docs/reviews/ux-critique.md`, `docs/reviews/review-local-api-d1.md`, `docs/reviews/review-local-api-d2.md`, `spec/storage-encryption.md` (draft 3), `spec/exit.md` (draft 2, and the review of draft 1), `docs/reviews/review-local-api-d3.md`, `docs/reviews/review-cross-spec-1.md`, `spec/messages.md`, `spec/terms.md`, `spec/journal.md`, `spec/signing-round.md`, `spec/safety-rule.md`, `spec/discovery.md` (`specs-slice1`). For draft 5: `docs/ux/slice1-screens.md`, `docs/handoff/2026-11-15-interface-wiring.md`, `docs/ux/decisions.md` 16, `docs/OPEN-QUESTIONS.md`, and the interface of PR 47 (`web/js/api.js`, `tests/web/`).

**Web standards cited** (checked 2026-11-12 against the documents themselves, not from memory):

| Short name | Document | What this specification relies on |
|---|---|---|
| RFC 6265 8.5 | RFC 6265, HTTP State Management Mechanism, section 8.5 "Weak Confidentiality", https://www.rfc-editor.org/rfc/rfc6265#section-8.5 | "Cookies do not provide isolation by port": a cookie readable by a service on one port is readable by a service on another port of the same host. Hence no cookie at all (4.3) |
| RFC 6265bis | draft-ietf-httpbis-rfc6265bis, https://datatracker.ietf.org/doc/draft-ietf-httpbis-rfc6265bis/ | `SameSite` is decided by site, and a site ignores the port; so `SameSite=Strict` does not separate two loopback ports |
| HTML origin | HTML Living Standard, "Origins", https://html.spec.whatwg.org/multipage/browsers.html#origin | An origin is a tuple of scheme, host and port; two origins are same origin only if scheme, host and port are equal; "same site" ignores the port |
| HTML storage | HTML Living Standard, "Web storage", https://html.spec.whatwg.org/multipage/webstorage.html | `sessionStorage` is the session storage area of the window's origin (port included), per top-level browsing context; it is copied into a new auxiliary browsing context (a window opened by the page) |
| HTML messaging | HTML Living Standard, "Broadcasting to other browsing contexts", https://html.spec.whatwg.org/multipage/web-messaging.html | A `BroadcastChannel` message reaches only contexts with the sender's storage key, so only pages of the same origin |
| HTML SSE | HTML Living Standard, "Server-sent events", https://html.spec.whatwg.org/multipage/server-sent-events.html | `EventSource` takes no request headers other than its own (`EventSourceInit` has only `withCredentials`); a status other than 200 fails the connection without a reconnect; the note on per-server connection limits and a shared worker |
| Fetch | Fetch Living Standard, https://fetch.spec.whatwg.org/ | "CORS-safelisted request-header" names only `Accept`, `Accept-Language`, `Content-Language`, `Content-Type` (three values) and `Range`, so any other header forces a preflight across origins; "append a request `Origin` header": a non-`cors` request that is not `GET` or `HEAD` gets `Origin: null` under `no-referrer` |
| Fetch Metadata | W3C Fetch Metadata Request Headers, https://w3c.github.io/webappsec-fetch-metadata/ | `Sec-Fetch-Site` and `Sec-Fetch-Dest`; `same-site` for another port of the same host |
| MDN storage | MDN, `Window.sessionStorage`, https://developer.mozilla.org/en-US/docs/Web/API/Window/sessionStorage | Practical behaviour: partitioned by origin and tab, survives reloads, cleared when the tab closes; a page opened by another page starts with a copy |
| Chrome LNA | Chrome for Developers, "Local Network Access", https://developer.chrome.com/docs/modern-web-guidance/guides/security/local-network-access | A permission prompt (`loopback-network`) for public or local pages reaching loopback; it applies only when a request crosses into a more private address space; Private Network Access preflights "were never enforced as a blocking requirement" |

Added in draft 3 (each checked 2026-11-12 against the document itself):

| Short name | Document | What this specification relies on |
|---|---|---|
| RFC 8785 | Rundgren, Jordan, Erdtman, "JSON Canonicalization Scheme (JCS)", RFC 8785, https://www.rfc-editor.org/rfc/rfc8785 | The canonical form behind the request digest (7.4): I-JSON input, no duplicate names (3.1); strings with only the control characters, `"` and `\` escaped, the short forms `\b \t \n \f \r`, everything else as itself, lone surrogates an error (its section on strings); numbers as ECMAScript writes them (its section on numbers); object members sorted by their names' **UTF-16 code units** as unsigned integers, recursively, array order kept (3.2.3) |
| Fetch Metadata, navigation | W3C Fetch Metadata Request Headers, "Sec-Fetch-Site", https://w3c.github.io/webappsec-fetch-metadata/ | `none` only for a navigation "explicitly caused by a user's interaction with the user agent" (typing, a bookmark); otherwise each URL of the request is compared with the request's origin. With HTML's definitions an opaque origin (a `file:` page) is same site with nothing but itself, so a navigation started by the first-run redirect file (4.3) is expected to arrive `cross-site`; test 23.6 item T5 confirms it per browser |
| proc(5) | Linux `proc(5)`, mount option `hidepid`, https://man7.org/linux/man-pages/man5/proc.5.html | Mode 0, "Everybody may access all /proc/pid directories", is "the traditional behavior, and the default"; only mode 1 or 2 stops other users reading files such as `/proc/pid/cmdline`. Hence the redirect file (4.3) |
| sock_diag(7) | Linux `sock_diag(7)`, https://man7.org/linux/man-pages/man7/sock_diag.7.html | `NETLINK_SOCK_DIAG` (named so since Linux 3.3; its predecessor `NETLINK_INET_DIAG` since 2.6.14) looks up a TCP socket by source and destination address and port; the answer's `idiag_uid` "is the socket owner UID". The page says nothing about which users may query; the program queries only its own connections' peers (3.4) |
| proc_pid_net(5) | Linux `proc_pid_net(5)`, https://man7.org/linux/man-pages/man5/proc_pid_net.5.html | `/proc/net/tcp`: "The "uid" field holds the effective UID of the creator of the socket". The fallback of 3.4 |
| unix(7) | Linux `unix(7)`, `SO_PEERCRED`, https://man7.org/linux/man-pages/man7/unix.7.html | Returns the peer's `pid`, `uid`, `gid` "in effect at the time of the call to connect(2), listen(2), or socketpair(2)". The local socket's user check (3.2) |
| getpeereid(3) | FreeBSD `getpeereid(3)`, https://man.freebsd.org/cgi/man.cgi?query=getpeereid&sektion=3 | The peer's effective user and group of "a connected Unix-domain socket", as at its `connect(2)`. The same check on the BSDs and macOS (3.2) |
| GetExtendedTcpTable | Microsoft, `GetExtendedTcpTable`, https://learn.microsoft.com/en-us/windows/win32/api/iphlpapi/nf-iphlpapi-getextendedtcptable | With `TCP_TABLE_OWNER_PID_CONNECTIONS` and `AF_INET` or `AF_INET6`, rows of `MIB_TCPTABLE_OWNER_PID` / `MIB_TCP6TABLE_OWNER_PID` give each endpoint's local and remote address and port and the owning process id. Windows Vista and later |
| OpenProcessToken | Microsoft, `OpenProcessToken`, https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-openprocesstoken | The process handle needs `PROCESS_QUERY_LIMITED_INFORMATION`; "If the process being checked was started by a different account, the checking process needs to have the SE_DEBUG_NAME privilege enabled". So, for the program, failing to open the token is itself the sign of another account (3.4) |
| Jupyter redirect | Jupyter Server configuration, `ServerApp.use_redirect_file`, https://jupyter-server.readthedocs.io/en/latest/other/full-config.html | Default `True`: launching the browser by a redirect file "prevented the authentication token used to launch the browser from being visible"; `False` launches "by using a URL and visible token (as before)". The precedent for 4.3 |
| MDN Clipboard | MDN, "Clipboard API", Security considerations, https://developer.mozilla.org/en-US/docs/Web/API/Clipboard_API ; MDN browser-compat-data, `http/headers/Permissions-Policy.json`, https://github.com/mdn/browser-compat-data/blob/main/http/headers/Permissions-Policy.json | In Chromium, writing needs the `clipboard-write` permission or transient activation; in Firefox and Safari, transient activation only, and the `clipboard-write` permission is "not supported (and not planned to be supported)". The compatibility data lists the `Permissions-Policy` header and its `clipboard-write` feature in Chrome from 85, and as not supported in Firefox (bug 1531012) and Safari. So the header limits only Chromium's asynchronous Clipboard API (12.7) |
| Chrome bfcache no-store | Chrome for Developers, "Back/forward cache for Cache-Control: no-store pages", https://developer.chrome.com/docs/web-platform/bfcache-ccns ; web.dev, "Back/forward cache", https://web.dev/articles/bfcache | Chrome has been rolling out back/forward caching of `no-store` pages (experiments from Chrome 116, "expected to reach 100% in March and April 2025"); such a page is evicted when a `fetch` from it returns `Cache-Control: no-store`, or on cookie changes, and is kept 3 minutes; other browsers may still refuse such pages. `pagehide` fires "when a page unloads or when the browser tries to put it in the bfcache"; the `freeze` event is "only supported in Chromium-based browsers" (12.7) |
| HTML autofill | HTML Living Standard, "Autofill", https://html.spec.whatwg.org/multipage/form-control-infrastructure.html | For `autocomplete="off"`: "the user agent should not remember the control's data, and should not offer past values to the user", and "values are reset when reactivating a document". Crash and session restore are not addressed (12.7, test T7) |
| Clear Site Data | W3C Clear Site Data, https://w3c.github.io/webappsec-clear-site-data/ | Acted on only for a response with the credentials flag whose URL is "a priori authenticated" (a term from Mixed Content); `"storage"` clears every session storage area of the origin in the user agent, every tab included. A second wall only (4.4) |
| Bitwarden matching | Bitwarden, "URI match detection", https://bitwarden.com/help/uri-match-detection/ | Its "Host" option matches "the hostname and (if specified) port"; "Android Password Manager clients cannot currently match URIs based on port or path" (12.7) |

Added in draft 5 (checked 2026-11-16 against the document itself):

| Short name | Document | What this specification relies on |
|---|---|---|
| HTML workers | HTML Living Standard, "Shared workers and the `SharedWorker` interface", https://html.spec.whatwg.org/multipage/workers.html | The constructor is `constructor((TrustedScriptURL or USVString) scriptURL, …)`, and its first step gets a Trusted Type compliant string for `TrustedScriptURL` with the sink name "SharedWorker constructor". Under the pages' `require-trusted-types-for 'script'; trusted-types 'none'` (5.4) no policy can make a `TrustedScriptURL`, so a page cannot create a shared worker; hence 10.3 has none |

## Changes, 2027-01-02: a refused plan's coin, and a transaction the program does not know (job walletow)

SAFE lane (it decides which coins a plan may use, and when a figure is called complete). What #466 left owed. The events are tests: `program_wport`, `test_refused_plan_keeps_its_coin` and `test_hh52_shown_and_hidden` (HH-52 of `docs/design-2026-12/THREAT-MODEL-2.md`); the harness's wait, `program_stop_wait`. No record, message or signer change.

| Change | Where |
|---|---|
| D-walletow-1 [OPTIONS] How long the tests wait for a program to stop. `program_journal_powercut_full` failed once: the journal was closed, and the program stood in the last syncs of its diagnostics when its 10 seconds were over. Options: (a) a longer limit; (b) the time in which a thread waits for the disk (uninterruptible sleep) is counted apart, with a limit of its own, 120 seconds; (c) the program gives its diagnostics up at a stop after a time. Chosen: (b): a program that hangs, polls or spins still has 10 seconds, and is caught as before; (a) would hide one; (c) loses the last lines of a record meant for faults, for no gain to the wallet, whose storage is closed by then. Revisit if a person's stop is seen to take long on a slow disk | tests |
| D-walletow-2 [OPTIONS] The coins of a journal's plan that the coin list refused (started again with its funding in the mempool, its coin is not in the list). When the funding fell out, the coin showed free, and another lobby could plan it while the engine still sent the first funding. Options: (a) hold its coins while its factory lives; (b) try the plan again at each list; (c) both. Chosen: (c). With (a) alone the plan is never held again in that run, so its funding can be neither signed nor spent back, its factory may never end, and the coin stays set aside. With (b) alone a plan of two coins of which one is back leaves that one free. A plan is not held while another live plan has one of its coins. The hold ends with the plan's release or its factory's end, whichever comes | 18 |
| D-walletow-3 [OPTIONS] A transaction the program does not know that spends the wallet's coins while a read runs. Its output at a change address was told only while in the mempool: mined meanwhile, it was counted beside the coin it spent, and the state was `complete`. Options: (a) `scanning` whenever such an output is not B deep; (b) ask the server for its bytes, whose hash is its txid, count what it spends as for the wallet's own, and do not show a read that holds both sides; `scanning` when the bytes cannot be had, and, as D-fix466d-6 says, always while it is not confirmed at the read's tip; (c) read twice. Chosen: (b): the double count is cured where it can be seen, and told where it cannot. It closes the case of D-fix466d-5 too when the server gives the bytes. Cost: one lookup for each such transaction, at most 8 a read; with more than 8, or with no bytes given, the state is `scanning` until they are B deep, which anyone who pays a known change address can cause | 18 |
| D-walletow-4 [UNCLEAR] An output at a change address that is B deep or deeper, by a transaction not known, beside the coin it spends. No honest server shows both unless a reorganisation of B blocks falls into the read, or one of several machines behind its address is B blocks late; one that lies can as well make up a coin, or leave one out. Options: (a) ask for the bytes of these too: a lookup for every change coin at every read, or a store of what was asked; (b) leave it. Chosen: (b): the figures are one server's word, and checking a coin against the chain itself is a piece of its own. Revisit with that piece | 18 |

## Changes, 2027-01-01: a read that the wallet's own transactions overtake (job fix466d)

SAFE lane (it tells a host what it owns, and which coins a plan may use). Found by the third review of the work below: after a restart the journal sends its funding again while the first read runs, and that read was published with the coin and its change both, `state` `complete`. D-fix466c-5 now holds for every transaction that spends the wallet's coins, from wherever it comes. The events are tests: `program_wport`, `test_overtaken_*`, and for D-fix466d-4 and the raised spend-backs `test_journal_plan_ended_early` and `test_spend_back_raised_often`.

| Change | Where |
|---|---|
| D-fix466d-1 [OPTIONS] How a read is known to be of two moments. Options: (a) look for the journal's waiting plans as well, in the list of free coins; (b) know every own transaction before the first address is asked, count each of its coins wherever the read counts it, and drop a read during which one was signed, handed back or ended; (c) read twice, and publish when both agree. Chosen: (b): (a) leaves the coins that are not deep enough or not confirmed, and a spend-back that takes a funding's place; (c) doubles the lookups of every start | 18 |
| D-fix466d-2 [OPTIONS] A read that holds neither a coin nor what came of it, the funding having fallen out of the mempool meanwhile (or the coin spent by a transaction not known). Options: (a) `complete`; (b) not published, read again; (c) published, `scanning`, reason `coin_spent`. Chosen: (c): less than is owned, and said; with (b) a coin spent elsewhere would hold the list back for good | 11.2, 18 |
| D-fix466d-3 [OPTIONS] When an overtaken read is made again. Options: (a) after 15 seconds, as after a server that failed; (b) after one second, the wait doubling while it goes on. Chosen: (b): at a start every plan waits for that list | 11.2 |
| D-fix466d-4 [DEVIATION] A plan of the journal whose lobby ends before the first coin list. It was held all the same when the list came, and nothing freed it: its coins were set aside, and every later read put off, until the next start. Options: (a) leave it; (b) forget it with its lobby. Chosen: (b). Its coins are free only as the next read finds them unspent, and a read begun before the end of a funding that spent them is dropped | 18 |
| D-fix466d-5 [UNCLEAR] After a restart the journal gives back only the last spend-back of a funding. If the server still has an earlier one, and the last reaches it between the lookups of their two change addresses, both are counted until the next read. Options: (a) the journal keeps every spend-back; (b) the case stays, and is told. Chosen: (b), with D-fix466d-6: it takes two rare things within a few lookups, and it can offer no coin to a plan | 18 |
| D-fix466d-6 [OPTIONS] An output in the mempool at one of the wallet's change addresses, made by a transaction the program does not know: a spend-back the journal no longer has, a funding an older journal lacks, one that was buried and is taken back. Only the wallet's own transactions pay these addresses, so it may spend a coin that is counted too. Options: (a) `complete`; (b) `scanning`, reason `coin_spent`, the sums as read. Chosen: (b): the program cannot tell that the sum is right. Somebody who sends to a known change address can cause it, until that is mined | 11.2, 18 |
| D-fix466d-7 [OPTIONS] Whether overtaken reads ask for attention. Options: (a) as failed reads do, at the third; (b) never; (c) only when they go on: three in a row are not counted, the sixth raises the item, some 31 seconds of waits after the first. Chosen: (c): with (a) the program's own fundings would raise it, with (b) a server that keeps showing a coin and its change both would hold the first list back with nobody told | 11.2, 11.4 |
| D-fix466d-8 [OPTIONS] What the pages say for the reason `coin_spent`. Options: (a) as for every `scanning`, that coins may be missing; (b) that a coin moved and a figure may be too high or too low until the next read. Chosen: (b): with D-fix466d-6 the sum can be too high, and no funding need be under way. The words for a failed server (`tip`, `lookup`), whose reason takes the place of `coin_spent`, and for `incomplete`, which keeps its own, say too that a figure may be too high | 18 |

## Changes, 2027-01-01: the figures are whole between two reads too (job fix466c)

SAFE lane (it tells a host what it owns). Found by the second review of the next section's work: when a funding went live its input left the figures at once and its change came only with the next read, which waits for every other live plan; `state` said `complete` meanwhile. What the wallet may spend is the same. The table of events and their sums is a test: `program_wport`, `test_figures_*`.

| Change | Where |
|---|---|
| D-fix466c-1 [OPTIONS] What stands for a spent coin between its funding's end and the next read. Options: (a) nothing, and `state` `scanning`; (b) `unconfirmed_sat`, since at `as_of_height` it was not confirmed; (c) `set_aside_sat` and `waiting_sat`, listed with `held_for: "burial"` and `confirmations` 0. Chosen: (c): the funding is buried, so it is never called unconfirmed, and it moves to `free_sat` at the next read as any change does | 18 |
| D-fix466c-2 [OPTIONS] The state while a new block's read is put off by a live plan. Options: (a) `complete`, the height in `as_of_height` being the only sign; (b) `scanning`, with the reason `funding_plan_live`. Chosen: (b): the block may have paid this wallet (a sweep, an exit, a payment), which no figure shows. A host's state is then `scanning` for most of a funding | 11.2, 18 |
| D-fix466c-3 [OPTIONS] A funding given up. Its own spend-back is known to the satoshi, and stands for the coin as in D-fix466c-1. A spend by a transaction the program does not know may have paid this wallet or not. Options: (a) keep the coin in a figure; (b) leave it out, `scanning`, reason `coin_spent`. Chosen: (b): never more than is known to be owned | 11.2, 18 |
| D-fix466c-4 [UNCLEAR] An input of a given-up funding that the engine did not watch (past the first two) is not offered until the next read, and was in no figure. Options: (a) leave it out, `scanning`; (b) set aside, when the funding ended by the wallet's own spend-back; left out as in D-fix466c-3 otherwise. Chosen: (b): then nothing says it is spent | 18 |
| D-fix466c-5 [DEVIATION] A read during which a funding of the wallet's own was sent or ended holds the coin and its change both, or neither. It is not published: the figures stay, `state` is `scanning`, reason `coin_spent`, and it is read again. Such a read could also offer the spent coin to the next plan, whose funding the network would refuse; it no longer does | 11.2, 18 |

## Changes, 2027-01-01: a host's change shown from its first confirmation (job fix466)

SAFE lane (it tells a host what it owns). Found by the first review of the next section's work: a funding's change was in no figure from its first confirmation until it was 3 blocks deep, while `state` said `complete`. What the wallet may spend is the same.

| Change | Where |
|---|---|
| D-fix466-1 [OPTIONS] Which figure holds confirmed change that is not deep enough to use. Options: (a) `unconfirmed_sat`, widened to "or not deep enough"; (b) `free_sat`, with a field that says how much of it cannot be used; (c) `set_aside_sat`, with `held_for: "burial"` on the coin and the sum `waiting_sat`. Chosen: (c): a confirmed coin is never called unconfirmed, and `free_sat` stays what a funding may use now, so a reader that opens a lobby on it is not misled | 11.2, 18 |
| D-fix466-2 [UNCLEAR] A coin mined in a block above `as_of_height`, found while the wallet read, was in no figure either. Options: (a) leave it out until the next read; (b) count it in `unconfirmed_sat`. Chosen: (b): at the height the answer names it was not confirmed | 18 |

## Changes, 2027-01-01: a member's own wallet shown (job memwallet)

SAFE lane (it tells a member what it owns). Found by the payment run's review: a member's `GET /wallet` answered 0 and no coin, whatever it owned.

| Change | Where |
|---|---|
| A member's payout wallet, once open, is what its `GET /wallet`, `status.coins` and `status.money` show | 11.2, 18 |
| D-memwallet-1 [UNCLEAR] No word existed for a wallet the program has not opened. Options: (a) an error, `coins_unknown` or a new one; (b) a field `state` with the coin list's three words and `not_open`. Chosen: (b): one vocabulary with `status.coins`, and the settings page, which loads this call with five others, does not fail for every member of a release build | 18 |
| D-memwallet-2 [DEVIATION] What is not known is `null`, for a host's wallet before its first read too, which answered 0. Options: (a) keep 0 beside the state; (b) `null` for a member only; (c) `null` for both. Chosen: (c): a reader that looks at the figure alone must not read "you own nothing". A program that adds these figures must allow for `null` | 11.2, 18 |
| D-memwallet-3 [OPTIONS] A member's wallet is shown and nothing more. Options: (a) the host's pointer for a member too, each call then refused by role; (b) a pointer of its own that only the showing reads. Chosen: (b): any new call on the host's wallet stays shut to a member unless somebody opens it | 18 |
| D-memwallet-4 [DEVIATION] `unconfirmed_sat` was a stand-in, always 0. It is now the sum the last read found in the mempool, of a host's wallet too, so a coin a reorganisation takes back does not vanish. Options: (a) keep 0; (b) list such coins in `coins` with 0 confirmations; (c) the sum alone. Chosen: (c): what is not confirmed is never listed as a coin. Not seen before the next read: a payment made between two blocks | 18 |
| D-memwallet-5 [OPTIONS] `status.money`'s `on_chain_free_sat` and `set_aside_sat` were never filled by the program: 0 for a host as well, on the home page. They now come from the same read | 11.2 |
| D-memwallet-6 [UNCLEAR] A member's `POST /wallet/address` stays `501`. The payment run wants an address before the signing round, and no wallet is open then: opening it at the start would begin a chain scan for every member, which the design avoids, and index taking before the payout floor is told needs its own check. Options: (a) leave it; (b) open the wallet at the first request. Chosen: (a), for the owner | 18 |

## Changes, 2026-12-26: no factory dropped from view beyond 256 scopes (job fact256; the review of #400, Medium)

SAFE lane (it reads engine state for the person, and decides what the status says is watched). Additive: one query value, and two fields that appear only in the error state. Each choice the spec did not settle is tagged D-fact256-n for the register.

| Change | Where |
|---|---|
| The program's list of factories is no longer a fixed 256 places filled over the wallet's whole life. Every factory the journal knows is held, live and past; past factories take no bounded place | 16.1 "As the program builds it" |
| D-fact256-2 [OPTIONS] (reworked in the fix round, 2026-12-26, after both reviews of #426) A bound of 1,024 remains, on the watched factories that `?show=watched` lists and the pass at each block follows; it bounds work, never what is held or counted. Above it the least urgent are left out of that listing by one stated rule (16.1), never the newest, and the page says how many (`left_out`, `watched`). A factory that memory gave no place, or whose record does not read, is not dropped in silence either: `GET /factories` answers `incomplete: true` with `incomplete_cause`, and `GET /status` answers `watching.factories_incomplete: true`. All absent otherwise | 11.2, 16.1 |
| D-fact256-8 [CRITICAL] **When a factory stops being watched** (fix round; reworked in fix round 2, 2026-12-27, after the two re-checks of #426; the duty's own function since #399 merged, the same day): only when the watch duty really ends, and the node says when. A factory the node holds a duty for (a breach in a channel's table, a released payment's claim owed, an exit under way, a spent channel output on which `gz_xd_duty` holds a duty) is watched whatever `exit_ended` says. With no such duty, its watch ends when `exit_ended` is saved with `ended_how` 1, 2, 4, 5, 6, 10, 11 or 14; and where `ended_how` says the channel output was taken (7, 8, 9, 12, 13, 15), only when `gz_xd_duty` says the duty has ended for every channel of the factory. `unexplained_spend` and a value the build does not know end nothing | 11.2, 16.1 |
| D-fact256-11 [DEVIATION] (narrowed 2026-12-27, #399 merged) A breach whose own penalties are final still keeps its factory watched for good: it stays in the channel's table until another spender of the channel output is final, and a breach in the table always means watched. `gz_xd_duty` could end it once every revoked output is resolved; the node does not list those outputs to it yet (the member program's wiring, `docs/SLICE-3-PLAN.md` 7.3), so by the function's own rule each is missing and owed. The watch ends later than it could, never sooner; no-AF: nothing is put after 1.0, the listing is 1.0 work of that section | 16.1 |
| D-fact256-17 [OPTIONS] Where `gz_xd_duty` is asked. The node asks it for each member's channel whose output is reported spent, with what the member's own penalty file and commitments say took it (a revoked commitment, the host's current one or the member's own, or nothing they explain) and the depth of the newest agreed report, burial at the channel part's 6; it names the factory as a duty (`GZ_NODE_DUTY_CHANNEL`) or says the duty has ended for every channel (`ended`). It is not asked for a channel whose output is not reported spent: for an unspent output the function keeps the watch for the payouts at E, and a factory that ended by the close every signer signed, a void funding or its payouts never has its channel output on chain; those end by the record, as before. Other way: every `ended_how` through the function, which would keep every such factory watched for good | 16.1 |
| D-fact256-18 [UNCLEAR] A payout at E that spends the channel output is not told apart from a spend nothing explains (the channel part knows no payout transaction): the duty then holds and the factory stays watched. No such payout exists while payouts are placed only on the creation round's outputs (`[MILESTONE-ONLY]` MT-48, `docs/design-2026-12/DESIGN-2-BUILD.md` 1.2); the member program's wiring (`docs/SLICE-3-PLAN.md` 7.3, rule 4) must name it before they move | 16.1 |
| D-fact256-19 [OPTIONS] After a start the spend of a channel output is known from the record alone until the chain answers the watch again; until then the node names a duty (nothing of the duty is saved, `exit_drain.h`), so an ended factory of this kind reads `live` for the first moments of a run. Other way: save the last verdict (a save point #399 chose not to have) | 16.1 |
| D-fact256-12 [OPTIONS] The program asks the node for its duties by factory (`gz_node_duties`, `node_read.h`: the channels' tables of breaches and the holds of the lock, `gz_node_il_holds`) at every call that reads the list, and keeps no rule of its own. Other way: read the breaches from the journal's `chan_spend` field 11 (a second reader of that record, and nothing of the claims) | 16.1 |
| `watching.state` is never `nothing_to_watch` while `factories_incomplete` is true: the factory the list lacks may be live | 11.2 |
| D-fact256-3 [OPTIONS] `GET /factories?show=watched` lists only the factories the watch decision counts (`all`, the default, lists every one). The screens ask for it, with every page, so a live factory is on the screen however many past ones are newer | 16.1 |
| D-fact256-4 [OPTIONS] `watching.factories_watched` is counted as the records are saved, by the rule of 11.2 from the newest `funding_status`, not by a walk at each call | 11.2 |

## Changes, 2026-12-24: the factories as the program shows them, and the words check kept (Slice 1, job factview)

SAFE lane (it reads engine state for the person). Read only: no new way to change a factory. Each choice the spec did not settle is tagged D-factview-n for the register.

| Change | Where |
|---|---|
| The program answers `GET /factories`, `GET /factories/{id}` and `…/dates` from the journal's records (the funding engine's, the close basis, the lobby's terms) and the funding engine's memory, rebuilt at every start: a factory formed before a restart is listed after it, with the same id | 16.1 "As the program builds it" |
| D-factview-1 [OPTIONS] A factory's local id is `fac_` and the saved local id of the lobby it came from without `lob_` (random, saved, one factory per lobby), else 16 hex of a labelled hash of the fingerprint; the exit and close calls take the lobby's id too | 7.3, 16.1 |
| D-factview-2 [OPTIONS] `funding.confirmations`, `funding.needed` and `funding.height` are `null` until the funding engine has heard from the chain in this run (its chain facts are memory only) | 16.1 |
| D-factview-3 [OPTIONS] `host.link` and `host.last_heard_at` are `null`: Slice 1 does not follow the host's link per factory | 16.1 |
| D-factview-4 [OPTIONS] The list's row: `id`, `fingerprint`, `lobby_id`, `name`, `role`, `state`, `still_watched` (abandoned only), `host`, `members`, `funding`, and `next_date` (a date, 7.2), the screen's "next date first" | 16.1 |
| D-factview-5 [OPTIONS] A member's `members` and `tree` are `null` until its factory is Live: the member saves the participant list (the close basis) only then | 16.1 |
| D-factview-6 [UNCLEAR] Before a confirmation a member's `funding.state` is `not_broadcast`: a member cannot see the mempool, so it never says `broadcast` or `seen` | 16.1 |
| D-factview-7 [DEVIATION] The words check is saved by the node's API engine (command 0x0d07, record `words_checked` field 2 `checked_at`); a check that passed but could not be saved answers `503 node_stopped` and keeps its `check_id` usable | 7.5, 12.3, 12.5 |
| D-factview-8 [OPTIONS] `state` from the funding engine's newest `funding_status`: acked, awaiting the person, broadcast: `awaiting_funding`; live, live late: `live` (`funding_reorganised` while the guard says reorganised); abandoned, failed, dropped, funded not live: `abandoned` (`still_watched` only for a member's abandoned); dead: `dead` | 16.1 |
| D-factview-9 [UNCLEAR] Slice 1's dates: `factory_ends` (`source` `signed_term`, provenance `term_start_plus_life` with `end_height`) and, while awaiting, `funding_deadline` (`worked_out`, `ack_height_plus_deadline`); `state` is `ok` or `passed` (no thresholds for `soon` and `urgent` are set) | 16.2 |

## Changes, 2026-12-20: fee help presets and hold alerts, solo tree (solo-4; owner direction, tentative)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane: the setting bounds what the wallet spends by itself. Not itself reviewed. The owner's direction of 2026-12-20 (`spec/exit.md` 6.4a step 3 as amended that day); every number and choice is **[TENTATIVE, owner to confirm]**. The procedure is built as library code (`core/exit/exit_solo.c`, solo-4); the handlers, the setting's storage and the screens come with the program's wiring (D-solo4-1), so every row below is "Release: the program's wiring of solo-4".

| Change | Where |
|---|---|
| New Wallet setting `payout_fee_help`: the presets Off, Low, Normal (default), High and advanced limits clamped to 25% | 20.1 |
| New event topic `exit_payout`: an alert for the person on a payout hold, its raise, its end, or an ask | 10.2 |
| New attention code `exit_payout_ask`: the absolute fee cap refused an automatic child, or Off's one try is spent | 11.4 |
| `exit_payout_held` and 16.3a: the automatic limit is the preset's L, not min(o(r), 25%); on a hold the wallet stops raising by itself | 11.4, 16.3a |
| New activity entry `exit_payout_hold_resolved` (the hold's end), and the diagnostics log lines of every payout event, never a secret | 11.4 |

## Changes, 2026-12-29: the opt-in host reserve (owner decision OD-16 (b))

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane (it decides what the member's channel accepts). Not itself reviewed.

| Change | Where |
|---|---|
| Condition `require_host_reserve`, off by default; turning it off, or lowering `planning_feerate` while it is on, is a loosening | 13.1, 13.2 |
| `fit.rows` may name `host_reserve_sat`, with a sentence in `plain` | 14.1 |
| `exit_cost.host_reserve_sat` is the declared reserve, no longer always 0; `host_reserve_required` and `host_reserve_after_join` added; the fourth sentence of `plain` says what it costs and that the host is told | 14.1 |

## Changes, 2026-12-17: ending a held payout by choice, solo tree (owner question 7, rule (iv))

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane: it lets the person spend above the automatic ceiling. Not itself reviewed; the code is not yet built (`docs/design-2026-12/SOLO-TREE.md` 6, solo-4). The owner decided on 2026-12-17 that by itself the wallet never spends more in total than the ordinary fee at that moment, and more only by the person's own action on a screen that shows the cost and the wait first (`exit.md` 6.4a step 3).

| Change | Where |
|---|---|
| New attention code `exit_payout_held`: a solo-tree payout held at E by a competitor or an occupant | 11.4 |
| New calls `GET /api/v1/factories/{id}/exit/held`, `POST …/exit/end-hold/preview` and `POST …/exit/end-hold` (kind A) | 16.3a |
| `exit_step_held_back` stays for saved leaf-pair factories only | 11.4 |

## Changes, 2026-12-16: the exit-cost display (owner decision OD-16 (b))

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** FAST lane: display only. Not itself reviewed. Owner decision OD-16 (b), 2026-12-13: no host reserve by default in K = 1 leaves, and the member is shown its exit cost before joining (`terms.md` 4.2a "The display"; `exit.md` 5.10; `docs/design-2026-12/SPARE-LIQUIDITY.md` 6). No fee rule, budget, bid, fit or reserve changes: `max_exit_cost_sat` still compares `worst_sat`, and nothing here is declared to the host.

| Change | Where |
|---|---|
| `exit_cost` gains the member's own figures at its planning rate (C_leaf with its worst pin, C_factory over the tree at the lobby's `target`, leaving alone now with the commitment and sweep), the receiving room with and without a reserve, `host_reserve_sat` 0, who pays (`fee_paid_from`, 16.1's key), that fees change (`fees_can_change`), the same figures at 1, 10 and 50 sat/vB (`by_rate`), at the current rate (`now`, `null` with `now_missing` while the program has no fee estimate), and plain sentences (`plain`). In a lobby's own object, not in list rows | 14.1 |
| A member's factory (16.1) carries `exit_cost` while `live` | 16.1 |
| The interface shows them on the join screen and in the factory view, with the note that the fees come from the member's own funds and change with the fee market | `web/js/lobbies.js`, `web/js/factory.js` |
| Review fix round 1 (rev276a): `leave_now_pinned_sat` added and shown (`exit.md` 5.10 requires C_leave's worst pin on the join screen: 51,306 at T1-4, 10 sat/vB); one key name, `fee_paid_from` (16.1's), not `fees_paid_from`; the `max_exit_cost` refusal says the compared figure is before the channel's own closing and gives the card's full figure beside it | 14.1 |

## Changes, 2026-12-11: the idle lock and what holds it (B0-4, B0-13)

**Spec only, not reviewed; SAFE lane, two reviews before any code.** Plan draft 5 B0-4 and B0-13 (register G37), OD-30 (its fallback N) and OD-37. It reverses D13's "idle never locks".

| Change | Where |
|---|---|
| The idle lock: N, what counts as use, the clock, and the holds (a signing round, hosting, a deadline-bound action); the lock moment (freeze, check, then drop or wait); the screen's reasons; the sealed deadline list; the tests T-B0-5 and R-B0-5 with its variants; decisions IL-D1 to IL-D17 | 4.10 (new) |
| Idle sign-out stays; D13's "never locks" is superseded | 4.7, 24.1 D13 |
| A manual lock with a deadline-bound action: refused (`deadline_pending_unwatched`) until the Q11 notification exists; from then, `409 deadline_pending` and a second confirmation that names the amount, the deadline and the items. `held_for_payment` is withdrawn | 4.5, 4.7, 4.8, 4.10 IL-7, 8.1 |
| The locked wallet's deadlines from the sealed list B10 (storage 8.7.2) and the design-2 `unlock_by`; the Q11 notification from `unlock_by − WAKE_LEAD` once Q11 exists, and no reminder promised before | 4.10 IL-8 |
| `idle_lock` in the session and the unlocked status; attention `idle_lock_waiting`; session reason `idle_lock`; activity `wallet_locked`, rule `idle_lock`; date kind `claim_on_chain_by` | 4.5, 4.10, 7.2, 10.2, 11.4, 19 |
| Setting `wallet_lock_after_idle_s` (300, 900, 3600; never on test networks only), saved in the journal; longer is kind B | 4.8, 7.5, 20.4 |

**Fix round 1 (2026-12-12; reviews revlocka and revlockb of #233, both NACK).**

| Finding | Change | Where |
|---|---|---|
| revlocka M1, revlockb H-1: the check and the drop were not atomic | The lock moment is a fixed sequence for both locks, and again after a round wait: freeze payments and ready checks, check the holds, then drop or wait. A manual lock that finds an unconfirmed item after a round wait is not done (`lock_not_done`). T-B0-5 item 7 fires a payment at each step | 4.10 IL-5, IL-10; 11.4 |
| revlocka M2, revlockb M-1, M-2, L-2: no design-2 date source; a reminder was promised that the interim line does not give | The sealed deadline list B10, written in the anchored batch of `release` or `exit_started`; the design-2 `unlock_by`; no reminder promised before Q11, so a manual lock with a deadline-bound action is refused until then; one text per item kind; a restart variant | 4.10 IL-7, IL-8, IL-10; storage 8.7.2, 8.7.4; `exit.md` 4.4 |
| revlocka M3, revlockb M-3: hold (a) ended at h | Each hold ends only when its outcome is settled: the payment removed, or its output's spend buried (the claim, or the host's timeout spend); (b) and (c) the same for their outputs | 4.10 IL-4 |
| revlocka L1, revlockb L-1 | `lock.since` gains `idle` | 4.7 |
| revlocka L2 | The test option divides every duration; item 5 asserts `due_at` | 4.10 IL-2, IL-10 |
| revlocka L3 | A forcing variant of R-B0-5 | 4.10 IL-10 |
| revlocka L4 | While the lock waits, browser sessions end (`idle_lock_waiting`); the signed-out page says it waits, without amounts | 4.10 IL-5, IL-6; 10.2 |
| revlocka L5 | IL-D5's revisit names its measure | 4.10 IL-11 |
| revlockb L-3 | The command line marks a command only when its input and output are terminals | 4.10 IL-3 |
| revlockb L-4, L-5 | R-B0-5 asserts the lock before the sweep, asserts the wait at three points, and gains a restart variant | 4.10 IL-10 |
| revlockb L-6 | Payments stay frozen while the lock is due (IL-D11) | 4.10 IL-5 |
| revlockb L-7 | The fail-closed trade-off is stated, and shown as `chain_in_doubt` (IL-D12) | 4.10 IL-4, IL-6 |
| Nits | `"idle_lock": null\|{…}` in the session shape; one interface text per kind; an `items_digest` echo; the two new mutants listed | 4.5, 4.10 |

**Fix round 2 (2026-12-12; revlocka ACK at 2139544f with L6 and two nits; revlockb NACK round 2).**

| Finding | Change | Where |
|---|---|---|
| revlockb M2-1, revlocka L6: committed, unreleased payments stayed unanswered through a long wait, so PM-13 made the host force the member's path | IL-5 step 3 fails them back when the wait starts, and fails back every new committed add while it lasts. T-B0-5 item 8 and R-B0-5's P2 assert a prompt fail-back, and that no path transaction is published | 4.10 IL-5, IL-10, IL-D11 |
| revlockb M2-2: the refusal said "start it again", and a restarted Gazpacho is locked | The text and the `payment_secret_released` headline say to start Gazpacho **and unlock it with your passphrase** before the deadline; a web test asserts the words | 4.7, 4.10 IL-7, IL-D17; `exit.md` 6.6 |
| revlockb L2-1 | Every refused manual lock lifts the freeze; T-B0-5 item 9 and the manual-lock variant assert that a later payment is credited | 4.10 IL-5 |
| revlockb L2-2 | H2's wait ends the browser sessions too; H2's end is stated | 4.10 IL-4, IL-5, IL-D15 |
| revlockb L2-3 | A host that ignores the fail-back does not stop the lock; the cost is recorded | 4.10 IL-5, IL-D16 |
| revlockb L2-4 | A reconnection moment in T-B0-5 item 7 | 4.10 IL-10 |
| revlocka nits 1 and 2 | Steps 2 and 4 check H1 to H3, with H2 explained; a fault at the final check keeps the freeze and runs again from step 2 | 4.10 IL-5 |

## Changes, 2026-12-10: the channel's update_fee ceiling, a member condition (decision C463)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Decision C463 (register row 264 revised, tentative). Not itself reviewed.

| Change | Where |
|---|---|
| Condition `max_channel_feerate` (sat per 1,000 vB): the member's ceiling for the host's `update_fee` (`channel.md` 6.2 CN-15). Default (`null`): the member's `max_tree_feerate`. Neither set: no channel is opened for the member (fail closed) | 13.1 |
| Raising or removing the ceiling in force is a loosening (`loosens` names `max_channel_feerate`) | 13.2 |

## Changes, 2026-12-09: the cooperative close (`close.md`)

**Built on tentative owner decisions (2026-12-07) and decision register row 252; not itself reviewed.** A marked, dated exception to the frozen proto specs (D2B-19).

| Change | Where |
|---|---|
| Factory `state` `closing`; the factory object's `close`; `ended_how = all_signed_close` defined | 16.1 |
| New 16.5: the member's `GET …/close`, `POST …/close/approve`, `POST …/close/decline`; the host's `POST …/close/preview` and `POST …/close` | 16.5 |
| Attention `close_offered`, `close_unfinished`; activity `close_signed`, `close_confirmed` | 11.4, 19 |


## Changes, 2026-12-08: the recover calls as built (P5 build step 6; TENTATIVE)

Built on tentative owner decisions (2026-12-07) and the coordinator's of 2026-12-08; not reviewed. Where this build departs from 15.6:

| Change | Where |
|---|---|
| `{id}` of the recover calls is `fac_` and the hosted lobby's id after its `lob_` (factories have no id of their own before 1.0.0) | 15.6 |
| The preview is bound to the exact tip as well: any new tip answers `preview_expired` (stricter than "a new tip changes the schedule's first transaction") | 15.6 |
| Preview ids live in the program's memory only: single-use and 10 minutes as in 7.4, but not saved as spent (7.5); a restart forgets them, so a confirm after a restart answers `preview_expired` | 15.6, 7.5 |
| Each sweep's `txid`, `vsize` and `fee_sat` come from the signer's own build (`gz_sg_host_sweep_preview`: every check of `host_sweep`, no signature, no pin), at the index the take would use now | 15.6 |
| The release path (`fee_rate_sat_per_kvb`, `releases`) is not built: a rate answers `bad_value`, a preview after the start `not_yet`. The answer adds `held_sat`; `recover_progress` has no `*_so_far` amounts and `wait` yet | 15.6 |
| A tree the signer does not hold this start answers `no_recovery_plan` with `params.reason = recovery_unheld` (fail closed) | 15.6 |
## Changes, 2026-12-08: the activity ledger built (local-api 19)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. Each change is marked "(ledger edit 2026-12-08)" where it is made.

| Change | Where |
|---|---|
| Kinds `funding_spent_back` (host) and `lobby_dropped_for_room` (member); `funding_speed_up` reserved for the funding speed-up | 19 |
| Rule codes `host_funding_auto`, `funding_deadline`, `watch_budget` | 19 |
| A list row carries `has_saved_copy`; the saved copy of a spend is `saved_copy.spend` (txid, amount, fee, fee rate, the txid it replaces, destination) | 19 |
| `params` fields of the entries the core writes in Slice 1, and what each entry's saved copy holds | 19 |
| The field numbers of `activity_entry` (`0x000d0012`) | `journal.md` 9.1 |

## Changes, 2026-12-08: diagnostic mode (a dated addition under the proto-spec freeze)

Not reviewed. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Owner decisions of 2026-12-08 (`spec/diagnostics.md` 1, DG-O1 to DG-O4). Privacy-relevant: two independent reviews before any code. Release mark **1.0.0**, built early (phase 2 of `spec/diagnostics.md`).

| Change | Where |
|---|---|
| A fifth settings scope, Diagnostics, with its calls: the mode, reading entries, following a chain, export, erase | 20.5 |
| Fix round 1 (reviews rev183a, rev183b): entries served redacted unless `level=full` with a fresh sign-in; `entries_invalid` and `segments_unreadable`; exports built in memory, bounded, `export_busy` and `export_too_large`; `mode` rule as `spec/diagnostics.md` 3.1 | 20.5 |
| `status.diagnostics` (the banner), also while locked | 11.1, 20.5 |
| Event topic `diagnostics` | 10.2 |
| `settings_changed` activity entries for the mode (its `params.scope = "diagnostics"`) | 19 (no new kind) |
| `GET /api/v1/about` gains `diagnostics_default` (`on`, `off`) | 20.4 |

## Changes, 2026-12-09: towers (the tower build plan's E4)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Attention codes `no_live_tower`, `tower_behind` and `tower_lost_data` (11.4); the tower setting and its list with the last-heard light (20.2.1; `last_heard_light` worked out by the program, and both instants as Unix seconds, added with the build's TB-M6); the strip's `watching.towers`. Answers `watchtower.md` open point WT-5.

## Changes, 2026-12-08: design-2 outcomes (DESIGN-2-BUILD S4)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. A marked, dated exception to the frozen proto specs, as S3's below (D2B-19).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Step kinds `payout` and `distribution` (required by `spec/exit.md` 10.2, missing here) | 16.3 | JR-3 |
| `ended_how` gains `paid_at_end_date`, `distribution_paid`, `host_commitment_after_end`, `penalty_taken`, `mixed` | 16.1 | JR-4 |
| Attention codes `payout_due`, `paid_at_end_date`, `forced_by_host` | 11.4 | JR (3.4) |
| Fix round 1 (revd2sb L6, made in S4): `exit_cost.coin_for_end_date` | 14.1 | TM-3 |

## Changes, 2026-12-08: the exit-fee rate and the worst-case exit cost (DESIGN-2-BUILD S3)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. A marked, dated exception to the frozen proto specs (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19: the note recommends editing `spec/`, which governs the code, and carrying each edit into the new set).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Conditions `min_tree_feerate`, `planning_feerate`, `max_exit_cost_sat` (`terms.md` 9) | 13.1 | TM-2, TM-4 |
| Lobby field `exit_cost`: capacity, R, the host's prepaid fees and the worst-case exit costs C_E and C_leave, shown before joining (`spec/exit.md` 5.10) | 14.1 | TM-3 |

## Changes, 2026-12-07: stuck fundings (Slice 1.5, P9)

Not itself reviewed. **Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** From owner decision 17c (`docs/ux/decisions.md`) and `docs/notes/stuck-funding.md`. Host only, except the waiting status, which members see too.

| Change | Where |
|---|---|
| The host setting `speed_up_output` (`auto`, `always`, `never`) | 15.7 |
| The funding's `speed_up` (its handle, and the warning when it has none) in the host's lobby object | 15.7, 15.3 |
| The "Speed up" preview and call, by a child only | 15.7 |
| The waiting status (`waiting`: N, M and its level) in the host's and the member's lobby objects | 15.7 |

## Changes, 2026-12-06: the host's recovery (Slice 1.5, P5, INTERIM)

Not itself reviewed. From the P5 design; the engine's rules are `spec/exit.md` 6.8's. Every value below is INTERIM and goes at the re-import of #508.

| Change | Where |
|---|---|
| Release mark S1.5 | 2 |
| The recover calls at the host's path, the preview and its binding (the receive mark included), kind A with `confirm_back_sat`, the error states, the release path, `recover_progress`, `host_view.recovery` | 15.6, 4.8, 16.1 |
| `ended_how`: the host's factory `host_timeout_recovered` or `funding_spent_elsewhere`; a member's `host_timeout` | 16.1 |
| Attention codes `host_sweep_below_floor`, `host_recovery_held`, `host_recovery_unplanned`; activity kinds `host_recovery_started`, `host_recovery_swept`, `host_recovery_done`; date kind `recover_step_due` | 11.4, 19, 7.2 |
| The lock's answer lists `host_recovery_pending` | 4.5, 4.7 |
| The exit-slot rule: `exit_slots_full` when a hosted lobby is opened | 14.4, 15.1 |
| Preview ids spent from Slice 1.5, for the recover preview | 7.4, 7.5 |

## Changes in draft 6 (2026-12-03): the signing checks

Not itself reviewed. From `safety-rule.md` draft 5 (C7's watch budget, C11) and `exit.md` draft 4 (10.2).

| Change | Where |
|---|---|
| Attention codes `watch_dropped`, `watch_budget_full` and `lobby_two_live` | 11.4 |
| Last round of #138: `words_only_scan` in every reminder to keep the words or an export | 11.4, 14.2 |
| Second confirmation of #138: calls `POST /payout-indexes/clear` and `POST /lobbies/{id}/stop-following`; attention `host_fault_payout_script`; `unready` reason 4 not a refusal | 11.4, 14.2, 15.3 |
| Confirmation reviews of #138: attention `payout_scripts_claimed`; join errors `closed_seat_followed` and `payout_scripts_claimed`; reason 130 | 11.4, 14.2, 15.3 |
| Reviews of #138: the host's seat for `round_abort` reasons 128 (refused, `safety_check`) and 129 (not a refusal) | 15.3 |
| Reviews of #138: attention codes `funded_not_live` and `gate_failed`; round state and outcome `funded_not_live`; `still_watched` false once a lobby is dropped; `dead` through input 0; `leave` always allowed (no `too_late`); `watch_budget_full` `which: abandoned` | 11.4, 14, 16.1 |
| Re-reviews of #137, round 4: attention code `funding_unwatched` | 11.4 |

## Changes from draft 4

From the Slice 1 interface's wiring to draft 4 (`docs/ux/slice1-screens.md`, "Gaps", numbered as there; `docs/handoff/2026-11-15-interface-wiring.md`) and from the owner's decisions of 13 November (`docs/ux/decisions.md` 16). Gazpacho has not been released and the interface is compiled into the program, so nothing is kept for an older client: a field that named one lobby now names a list, and the two one-lobby errors are withdrawn. Each change below is written as requirements on the program (the server) and on the interface (the client), with a rationale, its error codes and an example, in the section named. The review's fixes follow in the next section; where they changed a row below, the row says so.

| Gap | Change | Where |
|---|---|---|
| 1. Several lobbies at once (owner decision 16b) | `already_in_lobby` and `already_hosting` withdrawn. Up to `max_joined` and `max_hosted` lobbies at once (8 and 4, **proposed**, D22), then `409 lobby_limit_reached`; joining a lobby this program hosts is `409 own_lobby`. Status gains `lobbies[]` (each lobby with a seat or hosted, its `role` `joined` or `hosted`, stage and own code) and `doing.role`; every attention item with a `lobby_id` carries `lobby_role`. Single-lobby fields become lists: `pause.lobby_ids`, `lock.lobby_ids`, `held_lobbies`, `hosting_lobby_open.params.lobby_ids`. `GET /lobbies?show=mine` | 2.1, 4.5, 4.7, 7.5, 8.1, 11.1, 11.2, 11.3, 11.4, 14.2, 14.4, 15.1, 22, 24 |
| 2. Member signing modes (owner decision 16d) | As first written, draft 5 gave per-lobby modes A, B and C that the core does not have. After the review they follow the composite node's signing gates (`docs/notes/composite-node.md` 12.2): one setting, `member_signing`, with `at_join` (C, the default) and `auto` (A, only behind a fresh sign-in) in Slice 1 and `when_unlocked` in 1.0.0. Under `at_join` the passphrase comes with the person's ready, and a closed gate takes the seat out of the count. B has no core counterpart (24.2 item 36) | 4.7, 4.8, 7.5, 11.2, 11.4, 14.1, 14.2, 14.3, 15.3, 22, 23.1, 24 |
| 3. The suggested passphrase | `POST /api/v1/wallet/passphrase/suggest`: six words drawn by the program from its EFF list with the system's random source, checked against storage 4.1 before they are sent. The page no longer makes one | 2.1, 4.3, 12.2, 12.9 |
| 4. The host cannot see why a member left at signing | Host seat state `refused`, with `refusal` (`at_stage`, `which`, `condition`, `yours`, `offered`, `signed`), never `left`; `round.params.refused`; attention `member_refused` and an activity entry. The condition and the two values need a protocol record (24.2 item 33) | 11.4, 15.3, 22, 23.1, 24 |
| Accountability (owner decision 16c) | `accountability` on the lobby object, for every member: the host's signed lobby-wide counts in 1.0.0 (removed by the host, with reasons, among them); in Slice 1, only what this member's own program saw, said to be unsigned | 14.1, 14.6, 22 |
| 5. No `doing.code` for "removed by the host" | `removed_by_host`, sticky, priority 24a, with the host's reason | 11.2, 22 |
| 6. "Your lobby starts soon" | Attention `lobby_starts_soon` (S1, `heads_up`; `important` for a locked seat, 14.3), 15 minutes before the deadline or one seat short of the target (**proposed**, D23) | 11.4 |
| 7. Standby seats | Understudies are **1.0.0** (owner decision 16e): swap rules, `doing.code = standing_by`, `you.standby` and the host's `standby` filled in 1.0.0, `null` in Slice 1 until the protocol has their messages | 2.1, 11.2, 14.1, 14.5, 15.3, 24.2 item 21 |
| 8. The `SharedWorker` against the pages' policy | No worker. Each tab opens its own stream; a tab answered `429 too_many_streams` follows the events another tab relays (`event`, `tick`), and takes over on `leader_gone` or after 30 s with nothing relayed, retrying a `429` after 2 s doubling to 60 s, as built in PR 47. `worker-src 'none'`; the worker's messages are withdrawn | 4.4, 5.4, 8.1, 10.1, 10.3, 23.2 items 32 and 49, 23.6 T3 |
| 9. After a restore, what `GET /wallet/setup` says | `restoring`, then `created_not_finished` until `finish-setup`, or `ready` if it was made; `finish-setup` is accepted while `restoring` | 12.1 |
| 10. Lobby rows | A row's `fit` is `{ class, counted_from, rows }`, `rows` holding only rows that fail or fit only now, in 13.4's shape | 14.2 |
| 11. Why a session ended | The `session` event carries `reason`; a request with an ended token answers `401 not_signed_in` with `params.ended`; `GET /session` answers `ended`; a failed words check answers `session_ended: true` | 4.5, 8.1, 10.2, 12.3 |
| 12. The delay after a wrong passphrase | `wrong_passphrase` carries `params.retry_after_s` and `params.wrong_in_row` | 4.3, 8.1 |
| 13. Copying an address | `clipboard-write=(self)`; one copy control, for an on-chain receiving address, never for a secret | 5.4 |
| 14. About | No change to the API: `GET /about` stays 1.0.0 and the interface holds the Slice 1 texts (decision 7), now said in 2.1 | 2.1 |
| 15. The hijack warning after `wallet_exists` | `first_run_launched_at` is answered for 10 minutes from the launch, in that run, whether or not a wallet exists by then | 4.3, 4.5, 23.1 |
| Owner decision 16a | Host funding is broadcast by the program itself once H1 passes, on by default; before real money it becomes a setting whose default stays on | 15.2 |

## Changes after the review of draft 5

The review of PR 49 (2026-11-17, "accept after fixes"; not in the repository) found two High, six Medium and seven Low points. The coordinator's decisions for this round are applied: **the core is the source of truth** for the signing modes (H2), and Slice 1 offers what the core builds now (M6, pending the owner). Not reviewed again.

| Finding | Change | Where |
|---|---|---|
| **H1** High. A `join` in mode A bypassed the fresh sign-in | No request but `PUT /api/v1/signing` can result in mode A, and that one is kind B with `confirm_member_signing: "auto"`. `join` and `ready` take no mode | 4.8, 14.2, 14.3, 23.1 item 27 |
| **H2** High. The modes contradicted `composite-node.md` 12.2 and PR 44 on six points | 14.3 rewritten on 12.2. It describes the node-wide `member_signing` (AUTO, WHEN_UNLOCKED, AT_JOIN) and the per-lobby gate, which is opened by the person's ready with the passphrase and bound to the values digest readied for. The factory key is derived only then and wiped when that check's last attempt ends. A closed gate sends `unready` reason 3 and the host shows the seat `locked`. A check already answered runs to its end, and a lock is held from the answer. The table maps A to AUTO and C to AT_JOIN. B has no counterpart, and the core change it would need is stated. Withdrawn: draft 5's `sign_mode`, `PUT …/sign-mode`, `POST …/unlock`, `host_sign_mode`, `sign_auth`, `waiting_for_passphrase`, `doing.code = passphrase_needed` and D21's 10 minutes | 4.7, 7.5, 11.2, 11.4, 13.1, 14.1, 14.2, 14.3, 15.1, 15.2, 15.3, 22, 23.1, 24 |
| **M1** The words the person reads overstated the modes | 14.3 interface rule 4 gives the words for each setting, saying what `at_join` protects (the factory key) and what it does not (the seed while unlocked), and section 22 has the row | 14.3, 22 |
| **M2** Slice 1 accountability could read as proof | In Slice 1, `counts` is `null` and `contradictions` is always `[]`. No count, total or "nobody" line is shown unless `signed` is `true`, and the member's own removal is worded as what the host said | 14.6, 22, 23.1 item 34 |
| **M3** Several lobbies: three ambiguities | When a seat stops counting toward `max_joined` (and toward `status.lobbies`). A seat stays shown as `refused` until the lobby's next attempt (its next ready check) or until the lobby ends; a member that rejoins comes back as a new seat with a new key, beside the refused one (decision K21, 15.3). Several lobbies can be readied with one passphrase (`POST /api/v1/lobbies/ready`) | 14.2, 14.4, 15.3 |
| **M4** `unlock` and request ids | `unlock` is withdrawn (H2). A replay of any passphrase-bearing call is looked up before the body is checked, may omit the passphrase, and answers the object's current state | 7.4 |
| **M5** A tab following relays could go silent | A tab whose take-over keeps getting `429` with nothing relayed shows "not following", and reads `GET /status` every 5 s while it has a lobby | 10.3, 22, 23.2 item 32, 23.6 T3 |
| **M6** The modes' release | Slice 1 offers the gates, with `at_join` the default and `auto` behind a fresh sign-in. The full A/B/C choice and B are 1.0.0. Pending the owner, with the owner's words quoted | 14.3, 24.1 D24, 24.2 item 36 |
| **L1** A junk start token raised the hijack warning | The token is checked before `wallet_exists`: an unknown token answers `bad_code` | 4.3, 23.2 item 48, 24.2 item 42 |
| **L2** The understudies' premise was stale | `messages.md` section 9 and 14.5 now say what standby still lacks: the swap's notice and the signed receipts. Standby joins already exist | 2.1, 14.1, 14.5, 15.3, 24.2 item 21; `messages.md` 9 |
| **L3** Tests for the passphrase-bearing calls | The clearing rule covers every passphrase field. 23.2 item 17 covers the new calls under the shared counter and the Origin checks. 23.3 item 7 covers the suggested words | 14.3, 23.2, 23.3 |
| **L4** Order of checks, and the `wrong_passphrase` example | A passphrase-bearing `join` or `ready` runs every other check first. The example now has `field: null`, as the server sends. The server does not yet send the new params (24.2 item 42) | 4.3, 14.2, 24.2 |
| **L5** `not_unlocked_in_time` needed a saved record | It is saved as its activity entry, in the batch that records the start | 14.1, 24.2 item 37 |
| **L6** A squatter's service worker | A row in 5.7 and test 23.6 T14 | 5.7, 23.6, 24.2 item 43 |
| **L7** The reason after a lock | While the wallet is locked, `423 wallet_locked` wins, with `params.ended` | 8.1, 10.2 |

**After the confirmation** (C1 to C5):

| Finding | Change | Where |
|---|---|---|
| **C1** Medium. `PUT /api/v1/signing` was said to act at once, but the core reads `member_signing` only when the node is made | The change takes effect at the next start. The answer says so (`takes_effect: "next_start"`, with the saved value in `pending`), and so does the screen. A core change to switch while running is open point 46 for P4.3 | 14.3, 11.4, 24.2 item 46 |
| **C2** `unready` reason 3 existed only in PR 44 | `messages.md` 6.5 carries the reason, identical to PR 44's section | `messages.md` 6.5; 14.3 |
| **C3** `POST /api/v1/lobbies/ready` acts on several lobbies | The per-lobby checks run before the passphrase. One request id covers the call and is saved with the first lobby's save. A replay answers the whole `results` list with current states | 7.5, 14.2 |
| **C4** Four leftover sentences | 4.5's lock answer, 4.8's replay sentence, `not_when_unlocked` in 8.1, test 23.1 item 33 | 4.5, 4.8, 8.1, 23.1 |
| **C5** Which sign-outs close the node-wide gate | Listed, 1.0.0 | 14.3 rule 5 |

## Changes after cross-spec review 1

Alignment fixes from `docs/reviews/review-cross-spec-1.md`, made in one pass with `spec/exit.md`, `spec/storage-encryption.md`, `spec/safety-rule.md` and `spec/journal.md`. No new draft number: the design is unchanged; only where the documents disagreed.

| Item | Change | Where |
|---|---|---|
| D1 | A short, damaged or unrecognised penalty file never gives `nobody_locked`: `watcher_locked`, reason `penalty_file_short` (`at_risk`), the watcher using what the file holds. `spec/exit.md` now says the same, so 24.2 item 31 is closed | 4.7, 23.2 item 43, 24.2 item 31 |
| D4, D5 | **The lock echo `confirm_unlock_by_height` is required only when an `unlock_by` exists** (something to take out); otherwise `confirm_locked` alone. `watching.unlock_by` is `null` when nothing is to take out; draft 4's "otherwise the earliest `open_by`" is withdrawn. **Slice 1 therefore needs only `confirm_locked`.** Inside `WARN_LEAD` of `leave_by` the warning is the stronger one | 4.5, 4.7, 4.8, 11.1, 23.2 item 19, 24.1 D13 |
| Slice 1 and the key store | Slice 1 has **no OS key store requirement**: it makes no KB and no store record, and its attempts file uses the plain-checksum mode (storage 12.3); the keyed mode starts once a bundle exists (1.0.0) | 4.7, 24.2 item 24 |
| D6 | While locked with the chain view in doubt, `watching.state` stays `watcher_locked`, reason `chain_in_doubt`: the watcher still acts on `spec/exit.md` 4.5's estimate. `nobody_chain_in_doubt` is for the unlocked node | 4.7, 11.2 |
| D8 | `spec/exit.md` 10.2's attention codes (`exit_needs_fee_coin`, `payments_stopped_for_exit`, `exit_step_late`, `exit_step_held_back`, `exit_fee_budget_reached`, `exit_missed`, `funding_double_spent`, `restored_commitment_choice`, `unexplained_spend`), `creation_dead`'s `params.cause` and `ended_how = void_funding` are folded in (1.0.0); 24.2 item 28 is closed | 11.2, 11.4, 16.1, 22, 24.2 item 28 |
| D9 | The factory object's example has `exit.transactions: 5` at depth 2 and `exit.blocks: 66`; the rule (d + 3; the lead E − `leave_by`) is stated | 16.1 |
| D10 | 16.2's provenance example uses 7.2's code `leaf_timeout_less_burial_exit_margin` and inputs; 7.2's example uses signet's burial of 3 | 7.2, 16.2 |
| D11 | 16.3 holds the one list of step states and kinds, which `spec/exit.md` 2 cites; `waiting` is defined | 16.3 |
| D13 and the API's saved state | Record type numbers assigned in `journal.md` 9.1, area 0x000d (Local API), for every row of 7.5; Slice 1 input W3 is closed for the type numbers (the field numbers stay with the code tables) | 7.5 |
| D15 | The locked headlines name `leave_by_locked`, the date the locked status carries | 4.7 |
| D16 | The headline code `nobody_watching` is renamed **`nobody_watching_locked`**, so the code `nobody_watching` means only the attention item (`at_risk`), raised alongside | 4.7, 22 |
| Locked-member gap (review section 4 step 6) | New headline row **`host_closed`**, first in the table: the host closed the channel with its own current commitment (S4, or H17 at `host_force_by`) while locked; `doing.params.watcher = host_closed` | 4.7, 11.2, 22, 23.2 item 42 |
| Stale references | Exit draft 2 named as written; the draft-2 change table marked superseded; pause applied at step 7 of 4.7, not step 3; `lock_after_idle_s` renamed `sign_out_after_idle_s` (idle never locks); "every call but the five of 4.7"; the calls allowed on the socket while locked listed the same way in 4.6, 4.7 and 23.2 item 21 | Header, 4.6, 4.7, 7.5, 11.3, 20.4, 23.1 item 22, 23.2 item 21 |

## Changes from draft 3

From `docs/reviews/review-local-api-d3.md` (R1 to R12, and its section 4 table), the contradictions that `docs/reviews/review-exit-d1.md` section 4 item 6 lists against this document, and the decisions shared with `spec/storage-encryption.md` draft 3 and `spec/exit.md` draft 2. "Storage" below now means storage draft 3.

| Finding | Change | Where |
|---|---|---|
| **R1** High in 1.0.0 (wording written now). The locked wallet was described as finishing an exit | **A locked wallet never leaves in time on its own**: it publishes the tree path and answers the host's old states, and the person must unlock by `unlock_by` to finish. The 4.7 table, the lock warning, the locked page, 11.2 and section 22 say so. The locked headlines are `spec/exit.md` 5.6's table, first match wins, with its `waiting_for_unlock` row and its "unlock now" row for a tree step late while locked (`tree_step_late`), extended here with rows for a short penalty file, for files behind and for nobody watching in 1.0.0; each row has a code and a tier in `watching.headline`. `doing.params.watcher` gains `publishing_tree_steps` (draft 3's `leaving_alone`) and `waiting_for_unlock`. The locked status carries `unlock_by`; the lock confirmation echoes it (`confirm_unlock_by_height`, replacing `confirm_open_by_height`); `next_action.what` no longer has `starts_leaving_alone`. In Slice 1, which has no channels, there is no `unlock_by` and nothing promises an exit | 4.5, 4.7, 4.8, 7.2, 11.2, 22 |
| **R2** Medium. Draft 3 followed storage draft 1 | Every row of the review's table: no `watch.key` (no key store means no bundle: reason `no_key_store`); the socket token in a per-user runtime folder outside the data folder (storage 12.2); no date in the clear, the watcher serves them from the opened bundle; the name **`watcher_locked`** everywhere; the watcher's log is untrusted input, and if the watcher published tree steps the commitment goes out first, before any host is contacted and whatever the pause; the lock is **held** (`held_for_payment`, 1.0.0), not refused, while an incoming payment's secret is released and unsettled. References name storage draft 3; the owner amendments of decisions 13 and 14 that this API depends on are listed as pending (24.2 item 7) | 3.2, 4.2, 4.5, 4.7, 11.2, 24.2 |
| **R3** Medium. Storage's rollback start rule had no API answer | New `wallet = files_behind` (`params.cause`: `behind`, `possibly_old`), `doing.code = files_behind` at priority 1a, a session of kind `files_behind`, and `POST /api/v1/wallet/start-as-restore` (S1, kind A, `confirm: "restore_new_keys"`), which leads into `journal.md` 8.2. Staying locked is the other choice. The watcher runs meanwhile (1.0.0). A section 22 row: never "your wallet is fine" | 4.3, 4.5, 4.7, 8.1, 11.2, 22 |
| **R4** Medium, 1.0.0 desktop. Snap browsers cannot open a redirect file under `~/.local/share` | On Linux the program reads the default browser's desktop entry; for a snap or Flatpak browser it writes the redirect file in an owner-only, non-hidden folder that confinement lets the browser read (the download folder), or goes straight to the code flow. The code is shown by a desktop notification sent over D-Bus by the program itself, **never by running `notify-send` with the code as an argument**, or by `gazpacho first-run-code`. A stale `first-run.html` is deleted at every start. T6 names snap Firefox and snap Chromium | 4.3, 23.6 T6 |
| **R5** Low-Medium. Any website could drive the start-token counter | The 256-bit start token has **no wrong-attempt counter**: a wrong token is refused and counts nothing. The interface presents a fragment only if it has the token's exact form (43 base64url characters). Only typed codes count toward the code limit | 4.2, 4.3, 5.2 |
| **R6** Low-Medium. The locked status showed dates and counts where no peer check runs | The locked status carries dates and counts only on a connection that passed the same-user check, on the local socket, or to a session; where `peer_check = unavailable` it carries the state, the reason and the headline only (`dates_hidden: true`) | 4.7 |
| **R7** Low, 1.0.0 tunnel. A same-origin page could attach to the SharedWorker | No SharedWorker while the tunnel port is set (every tab its own stream). In every case the worker serves a port only after that port presented a session token the program accepts, and ignores `token` and `sign_out` from any other port | 4.4, 10.3 |
| **R8** Low. Same-user check edges | macOS: the `libproc` approach recorded for 24.2 item 26. Windows: an elevated browser of the same account is expected to be **refused (fail closed)**, and test 45 says so; the PID race is closed by re-reading the table after opening the process and comparing its creation time with the accept. A container port or any root-owned forwarder is refused as another account; a program running as root treats every other user as another account | 3.4, 23.2 item 45 |
| **R9** Low. Setup session lifetime | Stated: it ends at idle sign-out or stop like any session; ended before `create`, the plain address says "Start Gazpacho again, or type the code it prints", and `gazpacho first-run-code` or a restart gives a new way in | 4.3 |
| **R10** Low. RFC 8785 details | "The **top-level** `passphrase` member"; UTF-16 order equals byte order for this API's ASCII names; vector E15 in `tools/spec-vectors.py` (kept in section E) | 7.4, 23.1 item 18 |
| **R11** Low (scope). Does Slice 1 build the watcher? | **No.** A locked Slice 1 wallet reports `watching.state = nobody_locked`, reason `no_bundle`, and test 41 expects that | 4.7, 23.2 items 41 to 43 |
| **R12** Low. Small points | 24.2 item 23 cross-references `spec/exit.md` 9.4 for the host's signed funding; "maximum privacy" (`watch_while_locked: false`) is refused while something is to take out unless confirmed with the date it puts at risk (`spec/exit.md` W5), in 20.2 and 4.8 | 4.8, 20.2, 24.1 D17, 24.2 |
| Section 3 notes | A stale redirect file is deleted at start; a junk token answers `bad_code`, never `token_used`, so it raises no hijack warning | 4.3 |
| `exit.md` review 4.6a | `nobody_locked` stays, for the watcher off or unable to run; `watcher_locked` is the running watcher | 11.2 |
| `exit.md` review 4.6c | `branch_partly_on_chain` is `important` in 1.0.0, with no timed steps | 11.4 |
| `exit.md` review 4.6d | The provenance code of `start_leaving_by` is `leaf_timeout_less_burial_exit_margin`, with `spec/exit.md` 4.4's inputs | 7.2 |
| `exit.md` review 4.6e, 4.6f | `lock.state = held_for_payment`; no clear date | 4.5, 4.7 |
| Shared decision: unlock order | 4.7's sequence is storage 8.2's: the derivation while the watcher runs; stop the watcher; the journal and its start rule; the node from the journal and the chain servers; the log merged as untrusted input; the commitment first if tree steps were published; then the pause, the dates that passed, the hosts. A failed unlock and a journal found behind each leave the watcher running | 4.7 |

## Changes from draft 2

Kept as draft 3 had it, as history: the rows N2 and "Storage's requirements" describe draft 3's watcher ("keeps watching and leaving alone", `locked_watcher`, a clear date) and are **superseded by draft 4's 4.7**. Every new finding (N1 to N16), the residuals the review noted against round-1 findings, every Slice 1 gap of its section 5, and its section 6 on the defaults, from `docs/reviews/review-local-api-d2.md`. Draft 2: `docs/specs-history/local-api-d2.md`. "Storage" below means `spec/storage-encryption.md` draft 1.

| Finding | Change | Where |
|---|---|---|
| N1 High. The sign-in layer rested on a specification that did not exist | `spec/storage-encryption.md` now exists (draft 1, unreviewed). This draft uses its five operations (set up, unlock, check, drop, words; storage 8.2), its passphrase rules (storage 4.1: NFC, at least 15 code points, at most 1,024 bytes, a blocklist, no composition rules), its attempts file `attempts.gza` (storage 12.3: a missing or damaged file is the strictest state), its export format (storage 11) and its watch-and-exit bundle (storage 8.7). Every "being written" is gone. `journal.md` section 2 and open point 1, `wallet-keys.md` section 8 and `THREAT-MODEL.md` 2.7 still say Slice 1 is unencrypted; storage's table "What it changes elsewhere" names each change, for those documents' writers (24.2 item 22) | 4, 4.2, 4.3, 12.2, 12.4, 12.6, 24.2 items 7, 22 |
| N2 High (1.0.0), Medium (S1). A locked wallet stopped watching; restarts lock; nobody is told | **A locked wallet keeps watching and leaving alone** from the sealed watch-and-exit bundle (storage 8.7, E-D13): it watches, answers an old state and leaves alone by its dates with transactions that are already fully signed, and pays fees only with already-signed fee children. It signs nothing new, does not answer the host, joins nothing, takes part in no round and takes no payment. The 4.7 table says exactly that. Storage 8.7 is itself being redrafted after its first review; this API's shape does not depend on which already-signed transactions the bundle can finally hold (4.7). The locked `GET /status` has a fixed shape carrying `watching` and `doing`, the number of factories watched and the next height at which the watcher acts (the one date readable before unlocking, storage 8.7.6), and nothing else: no amounts, outpoints or addresses (storage 8.6 item 3). New `watching.state` value `locked_watcher`; `nobody_locked` now means locked **and** the watcher is not running, with a reason. `lock_held` appears in `GET /session` and status as `lock`, and sessions live until the key is actually dropped. Locking while anything needs watching needs the same confirmation as going offline: a fresh sign-in, a confirm string, and an echo of the earliest date, with the warning saying what locked still does. The unlock sequence is stated (merge the watcher's log, apply the saved pause, record passed dates, then connect). A restart is no longer a silent stop while the watcher runs; what remains (a host service that must also sign after a reboot; a platform without a key store for the bundle key) is in 24.2 items 23 and 24 | 4.2, 4.5, 4.7, 7.5, 11.1, 11.2, 11.3, 20.2, 22, 23.2 items 19, 41 to 44 |
| N3 Medium-High. The start token on the browser launcher's command line | The program **opens the browser on a redirect file**: an owner-only HTML file in the owner-only data folder, holding a `<meta http-equiv="refresh">` and a link to the address with the token in its fragment, so only the file's path is on any command line (Jupyter Redirect). It listens before it launches. The token is **spent at its first presentation**, whatever follows, and the file is deleted then or when the token expires. A start link already used, or a wallet that appeared, within the token's 10 minutes is worded loudly in the page and in the terminal ("Someone may have used this program's start link …"). `GET /` accepts the redirect's `cross-site` top-level navigation only while no wallet exists. With 3.4, another user cannot even connect where the operating system can tell. Tests: a second user polling every process's command line catches nothing | 3.4, 4.3, 5.2, 23.2 item 37, 23.6 items T5, T6 |
| N4 Medium. The passphrase was the only barrier against other operating-system users | **Same-user check on every TCP connection** where the operating system can tell: Linux `NETLINK_SOCK_DIAG` (fallback `/proc/net/tcp`), Windows `GetExtendedTcpTable` then the owning process's token. A connection from another user, or one whose owner cannot be found, is checked at accept, before any byte of the request is read, and gets a fixed `403` answer, code `other_user`, then the connection is closed. Honest fallbacks: macOS and any system where the lookup is unavailable say so in status (`interface.peer_check`) and the terminal, and the passphrase is then the barrier, as in draft 2. The local socket checks `SO_PEERCRED` / `getpeereid` as a third wall. Password-manager guidance is added to 12.7; an optional sign-in phrase against a squatting page is recorded for 1.0.0 (24.2 item 25) | 3.2, 3.4, 5.3, 5.7, 12.7, 23.2 items 31, 45 |
| N5 Medium. Fresh sign-in was a 5-minute window shared by every sensitive call | Two kinds of confirmation. **Passphrase in the request** (no window, nothing left open): the words calls, opening a hosted lobby, and in 1.0.0 every spend (send, speed-up, payments, leave alone, force-path, force-close), export, replace, remove and passphrase change. The passphrase is checked under the one counter of 4.3 and never enters the request digest. **The 5-minute window** stays only for reversible trust changes (resume, loosening, chain servers, watching, lock while watched, and the like). The sign-in itself still opens the window, which now gives nothing irreversible. Echoes are stated to catch client bugs and stale previews, not a hostile script | 4.8, 7.4, 12.3, 12.6, 15.2, 16.3, 17, 18 |
| N6 Medium. The setup session against fresh sign-in | Stated: the setup session needs no fresh sign-in for `create`, `restore` and `finish-setup`, which carry the passphrase being set; after `create` or `restore` the session is an ordinary one whose window starts then. The words calls always carry the passphrase (storage 9.1: the words are sealed under a key from the passphrase), so the check right after creation asks for it once more, with the three words. A tab closed between `create` and `finish-setup` leaves a wallet in `created_not_finished`; no start token is accepted any more, and a normal passphrase sign-in leads back into setup | 4.3 "The setup session", 12.2, 12.3 |
| N7 Medium (1.0.0, tunnel). The `BroadcastChannel` hand-over gave a live token to any same-origin page | No hand-over while `interface.tunnel_port` is set: every tab signs in. Every session is **bound to the `Host` it was created under** and refused under any other. Sessions created under the tunnel port end when no request has named that port for 2 minutes (**proposed**). The hand-over and worker messages are now specified (4.4) | 3.3, 4.4, 23.6 item T2 |
| N8 Medium. Two status values reassured when they must not | `creation_abandoned` is **not sticky while `still_watched` is true**: it stays at its priority until the creation is `dead` or `live`. Section 22's stale row "A locked app still signs" replaced by the signed-out row and two locked rows. `watching.state` for `restoring` is the new `nobody_restoring` (the restored wallet does not know its factories), with an S1 attention item; `lock_held` is the `lock` field | 11.2, 11.4, 12.4, 22 |
| N9 Medium-Low. The 24-word rules promised more than a browser delivers | D9 changed as the reviewer proposed: shown **until the person presses Done**, hidden when the tab is hidden (and shown again by "Show again" while the screen is open), a **10-minute ceiling**, cleared on `pagehide`, `freeze`, Done, the ceiling, sign-out and lock. No clipboard copy: what stops a copy is `user-select: none` and no copy control; `clipboard-write=()` is kept but stated to limit only Chromium's asynchronous Clipboard API (MDN Clipboard). "What these rules do not stop" lists the copies a page cannot wipe (response bodies and parsed strings, input values, DevTools, the back/forward cache, crash dumps). `/` is now served `no-store`. Session restore of typed words is a browser test (T7) | 5.4, 12.7, 23.3 item 5, 23.6 items T7, T9 |
| N10 Low. `Clear-Site-Data` on loopback | Kept as a second wall; the interface removes the token itself and nothing depends on the header | 4.4, 23.6 item T4 |
| N11 Low. The `SharedWorker` stream | Tabs post the token to the worker, which holds it while any tab lives; sign-out tells the worker; the worker script is served with the same `Cross-Origin-Embedder-Policy` and `Cross-Origin-Resource-Policy` as the pages; a browser without `SharedWorker` uses the elected tab | 4.4, 5.4, 10.3, 23.6 item T3 |
| N12 Low. `request_id` details | A replay after a restart answers the saved status with the object's current state (the body is not saved). The digest is SHA-256 over the body in **RFC 8785** canonical form with the `request_id` kept and the `passphrase` member removed | 7.4, 7.5 |
| N13 Low. Passphrase limits | **One counter and one slot for every call that runs the key derivation**, checked **before** the derivation; one derivation at a time and at most one queued (storage 8.2); the counter lives in `attempts.gza`, and a missing or damaged file is the strictest state (storage 12.3). The ninth sign-in ends the session unused longest | 4.2, 4.3 "Attempt limits", 23.2 items 17, 46 |
| N14 Low. Cross-references and stale text | Section 15's intro says local ids; the references to 4.3, 4.5 and 4.6 that should name 4.4, 4.6 and 4.8 are corrected throughout; "Draft 2 had 'no secret in any URL'" now says draft 1; 23's first-to-run list includes items 19 and 37 | 4.3, 5.2, 5.3, 7.4, 10.1, 10.3, 14.2, 15, 15.4, 23 |
| N15 Low. `same-site` refused on `GET /` | Still refused, now with a plain page "Open Gazpacho by typing its address yourself", not a bare `403` | 5.2 |
| N16 Low (1.0.0). The export is protected by the passphrase alone | Stated next to the export: offline, only the passphrase and the export's own key derivation protect it, and a later passphrase change does not re-protect exports already made (storage 4.7, 11, 14) | 12.6 |
| F4 residual (Low, 1.0.0) | The host-node file checks are re-run whenever the file is re-read, and each file is opened without following a link and then checked through its open descriptor | 15.5 |
| F16 residual | Section 15's intro (N14) | 15 |
| Gaps 1 to 4, 6 to 8 (review section 5) | 1: storage now exists (N1). 2: the locked status shape, `lock`, the locked page's words and the unlock sequence (N2). 3: the setup session and the closed-tab path (N6). 4: the redirect file, the order, the hijack wording (N3). 6: replay after restart, RFC 8785 (N12). 7: the ninth session and the one counter (N13). 8: `creation_abandoned` while still watched, `nobody_restoring` (N8) | As in those rows |
| Gap 5. The hand-over and worker protocol | Specified (4.4) | 4.4 |
| Gap 9. Pause applied at unlock | 7.5 and 11.3 say "at unlock" | 7.5, 11.3 |
| D2 | Accepted with N7: no hand-over when the tunnel port is set; every session bound to its `Host` | 4.4, 24.1 |
| D5 | Changed: every Lightning payment carries the passphrase in its request (N5), not a 5-minute window | 4.8, 17, 24.1 |
| D9 | Changed as N9 | 12.7, 24.1 |
| D13 | Idle never locks (kept). Lock while anything needs watching needs the offline-style confirmation, and says what the watcher still does (N2) | 4.7, 24.1 |
| D14 | Kept, with the guidance of N4 | 12.7, 24.1 |
| D15 | Kept, with N13 | 4.3, 24.1 |
| D16 | Changed: the fragment stays; the delivery is the redirect file (N3) | 4.3, 24.1 |
| Storage's requirements on this API (storage 8.6, and its notes for this document) | 4.7 says a locked wallet keeps watching and leaving alone; the 4.2 table no longer drops the key at `revoke-all` (which keeps the wallet unlocked, as 4.5 and 4.9 always said); reveal and the backup check carry the passphrase in their own body; status while locked shows no amounts, outpoints or addresses; derivations answer when done, one at a time; the socket token exists only while unlocked (storage 12.2), so a locked or new program answers its few socket calls without one | 3.2, 4.2, 4.6, 4.7, 4.9, 12.3 |
| Owner decision 10, provisional for Slice 1 (owner's yes pending): seat removal and standby seats | Host seat removal before the ready check is S1 (provisional); `you.standby` and the host's standby seats are S1 (provisional), their protocol messages still to come (`messages.md` section 9 lists standby seats as having none). Invitation-only lobbies (decision 10) stay 1.0.0: `terms.md` still reserves type 38 | 2.1, 13.3, 14.1, 15.2, 15.3, 24.2 item 21 |

## Changes from draft 1

Every finding (F1 to F24) and every Slice 1 gap (G1 to G14, the numbered list of the review's section 3) of `docs/reviews/review-local-api-d1.md`. Draft 1: `docs/specs-history/local-api-d1.md`.

| Finding | Change | Where |
|---|---|---|
| F1 High. Session cookie reaches every loopback port; `GET /session` returned the check value | **No cookie at all.** The session token is returned once, in the body of the sign-in answer, kept by the interface in `sessionStorage` (per origin, so per port, and per tab), and sent as the header `X-Gazpacho-Session` on every call. `GET /session` never returns a secret. The check value and `X-Gazpacho-Check` are gone: the session header is itself a non-safelisted header, so a cross-origin request with it needs a preflight, which is refused. The event stream is read with `fetch()` and the same header, not `EventSource`. Any `Cookie` header is ignored and never logged. Kept unchanged under the passphrase sign-in of owner decision 14. Tests: a server on another loopback port receives no Gazpacho credential; a replayed request without the header gets nothing | 4.4, 4.5, 5.3, 5.7, 10.1, 10.3, 23.2 items 4, 8, 33, 34 |
| F2 High. The phrase check was an oracle | The check answers only `ok: true` or `false` for the whole set, never which position was wrong; `check-start` needs a fresh sign-in; at most 3 checks in any 24 hours per wallet, one answer each, counted in the journal so a restart does not reset them; a failed check locks the session; new random positions for every check. Test: no sequence of calls without a fresh sign-in returns any information about any word | 12.3, 7.5, 23.2 item 35 |
| F3 High. "Cancelled" reported as "nothing was signed" after partial signatures | `you.outcome` and `doing.code` are decided from the member's **own round state** (its `exposure` and `round_ended` records), never from the host's message. If any partial signature was sent in any attempt of the lobby, the outcome is `signing_unfinished`, then `abandoned`, `dead` or `started`, and the host's `cancel` appears only as `cancel_received: { reason }`. `cancelled` and `lobby_cancelled` are reachable only when no partial signature was ever sent. New section 22 row; contract test | 11.2, 14.1, 22, 23.1 item 12 |
| F4 High (1.0.0). Host-node settings could send any local file to any address | `PUT /host/node` needs a fresh sign-in and echoes the address; the files must be regular files outside the program's data folder, of the expected form and size; the node's TLS certificate is pinned from its own certificate file; the credential is sent only after that pinned handshake succeeds, and only to the saved address. `test` takes no address or path: it uses only the saved setting. No other call reads a path; calls that take an address send no credential | 15.4, 15.5 |
| F5 Medium. Fresh sign-in missing on actions that spend or expose money | One rule: **every call that moves money or changes whom the program trusts needs a fresh sign-in and an explicit echo** of the amount or target the person saw. Table of every such call, including opening a hosted lobby (`confirm_funding_sat`), starting it, chain-server and watching changes, resuming from pause and loosening conditions. A user-added chain server counts as the person's own operator, never as a second public one | 4.6, 13.2, 15.2, 20.2, 20.3 |
| F6 Medium. `request_id` not bound to the request, forgotten at restart | A `request_id` is bound to method, path and a digest of the body; reuse with any of them different answers `409 request_id_reused`. Ids of outward calls are saved in the journal with the action's first save, so a retry after a restart answers the saved result instead of acting again. Review and preview ids are single-use and saved as spent | 7.4, 7.5 |
| F7 Medium. Chain-view, watching and `doing` not fully mapped | A normative table from `connection.chain.state` to `money.chain_view`, `watching.state` and whether signing may happen; a normative priority order for `doing.code`, every at-risk value above `paused`, `held_for_signing` shown as `signing`; money in `awaiting_funding` counted apart (`forming_sat`); `still_watched` on every abandoned creation; `while_closed` split into separate fields with a stated precedence for the headline | 11.2, 11.5, 14.1, 16.1, 22 |
| F8 Medium. Private-network claim out of date | Sentence and test removed. Text now: browsers may also ask the person before a public page reaches loopback (Chrome's Local Network Access); nothing here depends on it, and it does not apply between two loopback origins. The unspecified-address route added to the `Host` test | 5.3, 23.2 items 2 and 10 |
| F9 Medium. The idle lock never fired | Only requests marked `X-Gazpacho-User: 1`, which the interface sets only from input-event handlers, refresh the idle timer. Background refreshes after events never do. Test: with events flowing and no input, the browser is signed out on time. Idle signs the browser out; it never drops the key (4.7) | 4.7, 23.2 item 19 |
| F10 Medium. Event-stream caps caused reconnect loops | One stream per browser, held in a `SharedWorker` or by one tab elected over `BroadcastChannel`; a stream over the cap is answered `429 too_many_streams` and the interface does not retry it; the fetch reader has no automatic reconnect to loop | 10.1, 10.3, 23.2 item 32 |
| F11 Medium. The API's state had no home in the journal | Section 7.5 names exactly what must be saved for this API and with which batch; Pause survives a restart; the same list is added to `journal.md` as the open point "API needs". No field numbers are invented (Slice 1 input W3) | 7.5, 11.3; `journal.md` section 13 |
| F12 Medium. Fake interface and sign-in denial by another local user | Port squatting accepted in 5.7, with the interface's defence stated: the words are asked for on two screens only (restore of a wallet that does not exist yet, and the check right after they were shown), and every words screen says so. The sign-in attempt counter counts only requests that passed the `Host`, `Origin`, content-type and fetch-metadata checks; wrong passphrases raise a delay (and five wrong first-run codes cancel only the codes that existed then); denial by a local process and the 32 connection slots are accepted and stated | 4.2, 5.7 |
| F13 Medium, owner decision. The 24 words in the browser | **Decided by the owner** (decision 12, 2026-11-12, received during this revision): the words may appear in the browser, under "typical rules for key handling for wallets". Draft 2 had first kept `DESIGN.md` section 13 as the default (words in a terminal only); that default is replaced, and `DESIGN.md` section 13 now says so. Section 12.7 states the rules concretely: loopback only; shown at creation and on reveal after a fresh sign-in; never in URLs, logs, events, caches (`no-store`) or page storage; no clipboard copy by default; cleared from the page after display; the check never says which position is wrong; attempt limits; the program wipes its copies after use; word fields without autocomplete, autocorrect or spell-check | 1, 12, 12.7, 23.3 items 5 and 6, 24.1 D1 |
| F14 Medium. C parser with no fuzzing | A parser with a published fuzzing record, coverage-guided fuzzing of request line, headers and JSON under sanitizers in CI, a limit of 64 headers | 3.1, 23.5 |
| F15 Medium. Unencrypted backup export | Export ships only with encryption at rest (`journal.md` open point 1); until then it answers `409 export_needs_encryption`. "Unencrypted in Slice 1" removed | 1, 12.6 |
| F16 Medium. Unlisted lobby identifiers in URL paths | Lobbies and factories are addressed by a **local opaque id** (`lob_…`, `fac_…`) in paths, events and attention items; the rules fingerprint travels only in bodies (`fingerprint`) | 5.5, 7.3, 10.2, 14, 15, 16 |
| F17 Low. `Referrer-Policy: no-referrer` and `Origin: null` | `Referrer-Policy: same-origin`, and the interface's requests use `fetch()` in its default mode, never a form or `mode: "same-origin"`. Test: every unsafe call from the real interface succeeds | 5.4, 23.2 item 36 |
| F18 Low. Headers only on pages and API answers | `Cross-Origin-Resource-Policy`, `X-Content-Type-Options` and a `default-src 'none'; frame-ancestors 'none'` policy on every response, error answers and static files included | 5.4 |
| F19 Low. Duplicate and planted cookies | Moot: no cookie is set or read. Stated, with a test | 4.3, 23.2 item 34 |
| F20 Low. Format characters in text from other people | Unicode format characters (category Cf, bidirectional controls and zero-width characters among them) are dropped; the interface renders every `{ text, by }` inside an isolating element and never as a link; host addresses are validated against the grammar of section 21 | 5.6, 14.1 |
| F21 Low. Bearer clients and fresh sign-in | Bearer requests are accepted on the local socket only, never on the TCP port; they are exempt from fresh sign-in (the holder of the token file is the same operating-system user); `revoke-all` rotates the token | 4.5, 4.6 |
| F22 Low. Statements stronger than the sources | "Four walls" replaced by a table of which wall applies to which kind of caller; the terminal sentence reworded; "nothing more" corrected; the port argument of 3.1 corrected | 3.1, 4.2, 5.3, 5.7 |
| F23 Low (1.0.0). Windows | Recorded as 1.0.0 items: a code without a console, `gazpacho open` waiting for a key, a named pipe as the default local socket on Windows until AF_UNIX access lists are verified, the token file's access list set at creation | 3.2, 4.1, 24.2 items 4 and 5 |
| F24 Low. Consistency | Every S1 call in table 2.1 (lock, revoke-all, the S1 parts of backup and dates, the discovery query state); `refused_by_host` outcome; stated lifetimes of sticky codes; `discovery/query` returns at once; the 10 s limit marked as this API's own; a reserved place for standby seats; the pause boundaries | 2.1, 11.2, 11.3, 14.1, 21 |
| Owner decision 11 (2026-11-12): Slice 1 ships with the interface | Every Slice 1 action is reachable through the API and the interface, restore and the backup check included; the command line is for start-up and diagnostics; the walkthrough runs through the interface | 2, 2.1, 3.1, 3.2, 12, 23.1 item 1 |
| Owner decision 13 (2026-11-12): files encrypted from the start, also on test networks | The API handles a locked wallet: the program starts locked, does nothing until the passphrase unlocks the storage key, and says so (`wallet = locked`, `watching.state = nobody_locked`, `doing.code = wallet_locked`, `423 wallet_locked`); backup export is the file as encrypted on disk. The cryptography is left to `spec/storage-encryption.md` | 4, 11.2, 12.6 |
| Owner decision 14 (2026-11-12): sign-in like a desktop wallet | Sign-in is the wallet passphrase, checked by unlocking the storage, rate-limited; first run is protected by a one-use start token in the fragment of the address the program opens itself, with a terminal code as the headless fallback; fresh sign-in is the passphrase again; locking drops the key. Section 4.1 explains why a browser interface needs more than a desktop program. Sign-in codes for every sign-in, `unlock` by code and `sign-in-codes` are gone | 4, 12.2, 12.4, 12.7, 23.2 items 17 to 21, 37 to 39 |
| Owner, 2026-11-12: ports and the tunnel | 39735 and 39736 accepted; one optional extra tunnel port, off by default, risks stated | 3.1, 3.3, 23.2 item 40 |
| Owner, 2026-11-12: one lobby each, limits editable | One joined and one hosted lobby at a time in Slice 1; the copying rule accepted | 13.2, 14.2, 15.1, 24.2 |
| G1 Where the API's state is saved | Section 7.5 | 7.5 |
| G2 How the start happens | The host's program applies the start rule by itself (`LOBBY.md`); `start` is only an early start; precedence stated | 15.2 |
| G3 Session transport after F1 | Section 4 | 4 |
| G4 The words in the browser | Owner decision 12; rules in 12.7 | 12.7, 24.1 D1 |
| G5 Slice 1 values of money and factory fields | Stated per field | 11.2, 16.1 |
| G6 Which confirmations make a factory live | `needed` = the larger of the program's floor (3 on signet, proposed) and the member's copied `min_confirmations`; the host uses the floor | 16.1 |
| G7 The host's view of the tree | `host_view.tree` added | 16.1 |
| G8 Slice 1 defaults | Idle sign-out 15 minutes; funding fee rate 100 sat/kvB (0.1 sat/vB); IPv6 on when `::1` exists | 4.7, 18, 3.1 |
| G9 Pause boundaries and `held_for_signing` | Stated per member round state | 11.3 |
| G10 `discovery/query` timing | Returns `202` at once; state at `GET /discovery/queries/{id}` | 21 |
| G11 Several programs on one machine | `--data-dir` and `--interface-port` or `--no-interface`, stated for the walkthrough | 3.1 |
| G12 Doing priority and chain mapping | 11.2 | 11.2 |
| G13 Sticky outcome codes | 24 hours or until the next join, never above a live state | 11.2 |
| G14 `request_id` storage and scope | 7.4, 7.5 | 7.4, 7.5 |

## Contents

1. Ground rules
2. Release marks and the Slice 1 subset
3. Transport
4. Authentication
5. Browser security
6. Versioning
7. Conventions: fields, units, identifiers, text from other people
8. Errors
9. Pagination
10. The event stream
11. Status and the always-present strip
12. First run, wallet keys, backup and restore
13. Conditions and terms
14. Lobbies
15. Hosting
16. Factories
17. Payments
18. On-chain wallet
19. Activity record
20. Settings by scope (20.5 Diagnostics, 2026-12-08)
21. Discovery
22. Status values the safety wording needs
23. Tests
24. Open points

---

## 1. Ground rules

These carry over from the prototype and from `DESIGN.md` section 13.

| Rule | Meaning |
|---|---|
| **The program decides; the screens show** | Fit checks, dates, whether a payment may go, which item is most urgent: all computed by the core and returned as codes and numbers. The interface holds the wording. No rule is re-implemented in JavaScript |
| **Keys and channel state never enter the browser, except the 24 words under fixed rules** | No private key, seed, nonce, channel state, signed transaction or journal record crosses this API. The one exception is the 24 words (owner decision 12, 2026-11-12; `DESIGN.md` section 13 updated): shown over loopback only, at creation and, with the passphrase typed for that request, on reveal; typed for the backup check and for a restore; never in a URL, log, event, cache or page storage; cleared from the page after use; wiped from the program's memory after use (section 12.7). The backup file is exported only once it is encrypted (12.6) |
| **Loopback only** | The program listens on the local machine only. There is no remote access in 1.0.0 (section 3) |
| **No secrets in URLs or logs** | The passphrase, tokens, codes and backup bytes travel only in request and response bodies or in a request header named for them (`X-Gazpacho-Session`, `Authorization` on the local socket). Never in a path, a query string, a cookie, a log line or an event. One exception, by owner decision 14: the first-run start token, in the fragment of the address written in the program's owner-only redirect file, which the browser is opened on, so it is on no command line; spent at first use, only while no wallet exists (4.3, 5.5) |
| **One API for every client** | The interface, the command line and the test harness use the same calls. The command line authenticates differently (section 4.6) |
| **A status is never softened** | Every state the safety wording must distinguish has its own value (section 22). The API never merges "did not sign" with "signing did not finish", or "nobody is watching" with "watching". Each enumeration's values are complete and mutually exclusive; where several could hold at once, a stated priority picks one and the others stay visible as separate fields |
| **The member's own records decide** | What the API says about the member's signatures and money is computed from the member's own saved records (`journal.md`), never from a message of the host's. A host's message can add information (`cancel_received`), never remove a warning |
| **Moving money or trust needs the person, freshly** | Every call that spends, shows the words or cannot be undone carries the passphrase in its own request; every call that changes whom the program trusts needs a fresh sign-in. Both need an echo of the amount or target the person was shown (section 4.8) |
| **Only the person's own operating-system account connects** | Where the operating system can say who owns a connection, the program refuses every other account before reading a byte (3.4) |

---

## 2. Release marks and the Slice 1 subset

Every call and every reserved field carries one mark.

| Mark | Meaning |
|---|---|
| **S1** | Slice 1's minimum. The program and the interface build these first. Slice 1 is done when one host and at least three members, each a separate process, form a factory on signet twice from a clean start, and a member whose conditions are not met is seen to refuse (`SLICES.md`). **Slice 1 ships with the interface** (owner decision 11, 2026-11-12): every Slice 1 action (creating or restoring a wallet, the backup check, conditions, finding and joining a lobby, hosting a lobby, the signing moment and refusals, the live factory) is done through these calls from the interface. The command line is for start-up and diagnostics only |
| **S1.5** | Slice 1.5's additions (the exit engine's tree half: the member's path and the host's recovery). Every S1.5 value of the host's recovery (15.6) is also **INTERIM** (`spec/exit.md` 1.2): it exists only while the tree carries host-only timeout leaves, and is removed at the re-import of #508 |
| **1.0.0** | In the first release, after Slice 1. Built with the engine that needs it (payments with Slice 2, leaving alone with Slice 3, rotation with M4) |
| **Later-1.0 reserved** | Reserved for later in 1.0, mostly its receiving-room phase (after renewal, in the owner's build order). Earlier drafts called this mark "1.1.0 reserved"; there is no 1.1. The program still sends the old wire label `"1.1.0"` for it: a label, not a release. Path and field names are fixed now, so the interface can keep its hidden place for them (decision 3). The program answers `501` with code `not_in_this_release` and `params.release = "1.1.0"` |
| **later reserved** | As Later-1.0, with `params.release = "later"` |

[MILESTONE-ONLY] MT-28, Release names: "1.0.0" in older text is the first milestone; the rest of 1.0 follows in the owner's build order. Here: the "Later-1.0 reserved" tier (formerly "1.1.0 reserved"; wire label `"1.1.0"`): sales of receiving room, `covered_sat`, `channels`, `timed` levels and the derived payout address. Real 1.0: the full set of `docs/full-scope/README.md` 1.1; built in the owner's order (`docs/PLAN.md`, "What 1.0 is, and the build order"). Designed: `docs/full-scope/README.md` 1.1.

### 2.1 The Slice 1 subset in one table

| Area | Calls | Why Slice 1 needs it |
|---|---|---|
| Session and unlocking | `GET /api/v1/session`, `POST /api/v1/session/start` (first run), `POST /api/v1/session` (passphrase), `POST /api/v1/session/fresh`, `DELETE /api/v1/session`, `POST /api/v1/wallet/lock`, `POST /api/v1/session/revoke-all`, `POST /api/v1/wallet/start-as-restore` (files older than the last saved state, 4.7); for the command line only, `POST /api/v1/wallet/unlock` and `POST /api/v1/first-run-codes` | Nothing else works without an unlocked wallet and a session (owner decisions 13, 14) |
| Version | `GET /api/v1/version` | The interface checks it matches |
| Events | `GET /api/v1/events` | Signing takes seconds; the screen must follow it live |
| Status | `GET /api/v1/status`, `PUT /api/v1/pause` | The strip is on every screen. Pause must work from the first build |
| Keys | `GET /api/v1/wallet/setup`, `POST /api/v1/wallet/create`, `POST /api/v1/wallet/phrase/reveal`, `POST /api/v1/wallet/phrase/check-start`, `POST /api/v1/wallet/phrase/check`, `POST /api/v1/wallet/restore`, `GET /api/v1/wallet/restore`, `POST /api/v1/wallet/finish-setup`, `POST /api/v1/wallet/passphrase/suggest` (12.9) | A member needs keys to join; a host to sign terms and fund. Creating, checking and restoring are done in the interface (owner decision 11) |
| Backup state | `GET /api/v1/backup`, the `words` part only | The `words_not_checked` item needs `words.checked_at` |
| Conditions | `GET /api/v1/conditions`, `POST /api/v1/conditions/preview`, `PUT /api/v1/conditions` | "A member whose conditions are not met is seen to refuse" |
| Finding the host | `POST /api/v1/discovery/query`, `GET /api/v1/discovery/queries/{id}`, `GET /api/v1/settings/connections` (read only: chain servers and known hosts) | Slice 1 has no Nostr: "the member is given the host's address directly". A query by address also adds the host to the known list |
| Lobbies | `GET /api/v1/lobbies`, `GET /api/v1/lobbies/{id}`, `POST /api/v1/lobbies/{id}/join`, `PUT /api/v1/lobbies/{id}/ready`, `POST /api/v1/lobbies/{id}/leave`, `POST /api/v1/lobbies/ready` (several at once, 14.4); `GET`/`PUT /api/v1/signing` (the signing gates, 14.3); `you.standby` (1.0.0, answered `null`, below) | Join and ready, behind the signing gate (owner decision 16d; composite node 12.2) |
| Hosting | `POST /api/v1/host/preview`, `POST /api/v1/host/lobbies`, `GET /api/v1/host/lobbies`, `GET /api/v1/host/lobbies/{id}`, `POST /api/v1/host/lobbies/{id}/start`, `POST /api/v1/host/lobbies/{id}/cancel`; `DELETE /api/v1/host/lobbies/{id}/seats/{seat}` (**provisional**, below); the standby seats of the host's view (1.0.0, answered `null`) | Open and start; removing a seat before the start; seeing a member's refusal (15.3) |
| Factories | `GET /api/v1/factories`, `GET /api/v1/factories/{id}`, `GET /api/v1/factories/{id}/dates` (S1: `factory_ends` and `funding_deadline` only) | "The screen shows the lobby, the tree and the confirmation" |
| Funding | `GET /api/v1/wallet`, `POST /api/v1/wallet/address` | The host receives signet coins and funds last; the funding's confirmations show in the factory |
| Record | `GET /api/v1/activity`, `GET /api/v1/activity/{id}` | The refusal, with its two numbers, is seen afterwards |
| About | None: `GET /api/v1/about` stays 1.0.0. In Slice 1 the interface holds the dedication line, the credits and a licence note itself (decision 7; draft 5, gap 14) | The About screen |

Everything else is 1.0.0 or reserved. A call marked "1.0.0" elsewhere in this document is not in Slice 1 even where it says what a partial answer would hold; this table is the whole Slice 1 list.

**Provisional for Slice 1** (owner decision 10, applied to Slice 1 on 2026-11-12 with the owner's yes pending): host removal of a seat before the ready check. Removal uses an existing seat state (`messages.md` seat state 6, "removed"), so it can be built now. **Standby seats are understudies in 1.0.0** (owner decision 16e, 2026-11-13; 14.5): their swaps and receipts have no protocol messages yet (`messages.md` section 9; standby joins exist, 6.3), so Slice 1 carries the API shape (14.1 `you.standby`, 15.3 `standby`) and the program answers every standby value as `null`. If the owner says no to removal in Slice 1, it moves back to 1.0.0 and nothing else changes. Every **status value** of section 22 exists from Slice 1 on, even where Slice 1 cannot reach it, so the interface's tables are written once.

---

## 3. Transport

### 3.1 HTTP on loopback

- **HTTP/1.1** with JSON bodies (RFC 8259, UTF-8). No HTTP/2, no TLS: traffic on the loopback interface never leaves the machine, and a certificate for `127.0.0.1` would teach users to click through warnings.
- The program **listens on `127.0.0.1` only**, and also on `::1` when the machine has it (a second socket; on by default, Slice 1 included). Never on the unspecified (all-interfaces) address, for IPv4 or IPv6, or on any other interface address.
- **Port:** **39735** on signet and **39736** on testnet4 (accepted by the owner, 2026-11-12), so two networks can run side by side. Set with `--interface-port` or Settings, Application (section 20.4; takes effect at the next start).
- **Data folder:** `--data-dir <folder>` names the folder that holds the journal, the key file, the guard and mark files, the watcher's files and the local socket; the socket token lives outside it (4.2, storage 12.2). One program per data folder: the journal's lock refuses a second (`journal.md` section 2).
- **Several programs on one machine** (Slice 1 runs a host and three members, each a separate process, on one build server): each needs its own `--data-dir` and either its own `--interface-port` or `--no-interface`. The walkthrough (23.1 item 1), which runs through the interface (owner decision 11), starts the host on the default port and each member on a port of its own (for example 39745, 39746, 39747). Automated runs may start members with `--no-interface` and drive them over their local sockets, with the same calls.
- **Binding rules.**

| Case | What the program does |
|---|---|
| The configured address is not a loopback literal (`127.0.0.1`, `::1`) | Refuses to start, and says why. There is no flag to override this in 1.0.0 |
| The port is in use | Refuses to start the interface and says so in its terminal output, naming the port. It never picks another port by itself, so the address a person has bookmarked never silently becomes another program's. This does not stop another program from taking the port while Gazpacho is not running and pretending to be it; that is accepted, with the defence stated in 5.7 |
| `SO_REUSEADDR`/`SO_REUSEPORT` | Not set on POSIX. On Windows the socket is opened with `SO_EXCLUSIVEADDRUSE`, so no other process can bind the same port alongside it while Gazpacho holds it (it does not stop a process that bound the port first) |
| `--no-interface` | No listening socket at all. The command line still works over the local socket (3.2) |

- **Limits** (proposed): 32 open connections; at most 64 header lines; request line and headers 16 KiB; JSON body 64 KiB; backup upload 16 MiB (section 12.6); headers must arrive within 10 s and a body within 30 s; idle keep-alive connections closed after 60 s. Past a limit the connection is closed, or answered `413`/`431`. Any local process can hold the 32 connections open within these timeouts and so deny the interface; that is accepted (5.7).
- **The parser.** The request line and headers are parsed by an HTTP/1.1 parser with a published fuzzing record (for example one fuzzed continuously in OSS-Fuzz), not one written for this program; JSON likewise, or a small parser written here and fuzzed as section 23.5 requires. Requests that are later refused are still parsed, so the parser faces every local process and every web page.
- Request bodies need `Content-Length`. `Transfer-Encoding: chunked` in a request is refused with `411`; a request with both is refused with `400` (no request smuggling through a proxy that is not supposed to exist).
- `Connection: Upgrade` (WebSocket or anything else) is refused with `400`, code `no_upgrade`.

### 3.2 The local socket, for the command line

- On POSIX, the program also listens on a Unix-domain socket, `interface.sock` in its data folder, inside a folder readable by the owner only (mode 0700; the socket 0600). On Windows (1.0.0; Slice 1 runs on the Linux build server), a named pipe created with an explicit security descriptor that allows the owner only, until it is verified that an AF_UNIX socket's access list is enforced on connect as POSIX enforces mode 0600 **(open, 24.2 item 5)**.
- It speaks exactly the same HTTP/1.1 API. The `Host` header must be `localhost`. Browsers cannot reach it.
- **The peer's user is checked.** On accept, the program reads the connecting process's user (`SO_PEERCRED` on Linux, unix(7); `getpeereid` on the BSDs and macOS) and closes any connection from another user, `root` included, before reading a byte. With the folder's mode 0700 this is a second wall beside the first.
- While the wallet is **unlocked**, every request on it needs the socket token (section 4.6). The token file exists only while the wallet is unlocked (storage 12.2: made at unlock, deleted at lock and stop), so while **no wallet exists** or the wallet is **locked** the socket answers exactly these calls without a token, and refuses every other with `401`: `GET /api/v1/version`, `GET /api/v1/status`, `POST /api/v1/wallet/unlock` (which needs the passphrase), while the files are behind `POST /api/v1/wallet/start-as-restore` (which needs it too, 4.7) and, with no wallet, `POST /api/v1/first-run-codes`. Only the person's own account reaches the socket (folder mode and the peer check), and that account can already read every file the program keeps (5.7), so nothing is lost.
- It is the **only** place the socket token is accepted (4.6), and the socket token never unlocks a wallet by itself.
- The command line is for start-up and diagnostics (owner decision 11). Every Slice 1 action is reachable through the interface; the command line and the test harness use the same calls over this socket.

### 3.3 What remote viewing means in 1.0.0

There is none. A person who runs Gazpacho on a server and looks at it from another machine (as Slice 1 does on the build server, `SLICES.md`) uses an SSH tunnel that ends on the server's loopback. To the program that is a loopback connection, and every rule here applies unchanged, including the `Host` check.

**An optional extra port for a tunnel** (owner, 2026-11-12). By default the tunnel's local port must equal the program's port. A person may set **one** extra port, `--tunnel-port <n>` or Settings, Application, `interface.tunnel_port` (1.0.0; fresh sign-in), **off by default**. When set, the `Host` check (5.1) also accepts `127.0.0.1:<n>`, `localhost:<n>` and `[::1]:<n>`, and the `Origin` check accepts the matching `http://` origins. The program still listens only on its own port; the extra port only names what the far end of the tunnel is called. The risks, which the setting states next to it:
- **Another service on the viewing machine.** Whatever web page is served at `localhost:<n>` on the machine with the browser becomes the same origin as the interface while the tunnel is down. Draft 2 understated this (review N7): the program keeps running on the server, so a still-open tab's session stays valid, and a page of that origin could have asked the tab for it over the hand-over channel. So, while the tunnel port is set: **no session is ever handed between tabs** (each tab signs in, 4.4); every session is bound to the `Host` it was created under (4.2) and refused under any other; and a session created under the tunnel port **ends when, for 2 minutes, no request naming that port has arrived and no event stream naming it has been open** (**proposed**; an open tab keeps its stream open while the tunnel is up, 10.3, and a tunnel that drops closes it). Choose a port nothing else uses, and close the interface's tabs when the tunnel closes.
- **Another service on the program's machine at that port** gains nothing from the setting (its requests are still checked like any local process's), but a person who confuses the two ports may type the passphrase into the wrong page.
- **A tunnel opened to all interfaces** (an SSH `-L` without a loopback bind address and with gateway ports allowed) lets other machines reach the interface. Gazpacho cannot see this; the setting says to bind the tunnel to loopback.
- Off again by clearing the setting; it takes effect at the next start.

With an SSH tunnel, the connection reaching the program comes from the SSH server's process that forwards it. In OpenSSH this is expected to be the logged-in user's own session process, so that the same-user check of 3.4 passes for the person's own tunnel and refuses another account's. That was not checked against OpenSSH's documentation for this draft; test 23.2 item 45 confirms it on the build server before anything relies on it.

### 3.4 Who may connect: the same-user check

Draft 2 left other operating-system users on the same machine with only the passphrase between them and the 24 words (review N4). Now, **on every accepted TCP connection, before reading a byte**, the program asks the operating system which account owns the other end, and refuses every account but its own: a fixed `403` answer, code `other_user`, then the connection is closed. A loopback connection has both ends on this machine, so the other end is a socket the system can name.

| System | How | When the owner cannot be found |
|---|---|---|
| Linux (Slice 1) | `NETLINK_SOCK_DIAG` with `inet_diag_req_v2`, asking for the TCP socket whose source is the peer's address and port and whose destination is the program's; the answer's `idiag_uid` is that socket's owner (sock_diag(7)). Fallback when the netlink family is unavailable: the `uid` column of `/proc/net/tcp` or `/proc/net/tcp6` for the row with the peer's local address and port (proc_pid_net(5)) | Refused, as another user: a peer that closed before the lookup, or a socket the system does not list, is not served |
| Windows (1.0.0) | `GetExtendedTcpTable` with `TCP_TABLE_OWNER_PID_CONNECTIONS` for `AF_INET` and `AF_INET6`, the row whose local endpoint is the peer's, then that process's token (`OpenProcess` with `PROCESS_QUERY_LIMITED_INFORMATION`, `OpenProcessToken`, the token's user) compared with the program's own (GetExtendedTcpTable; OpenProcessToken). Then the table is read again: the row must still name that process, and the process's creation time (`GetProcessTimes`) must precede the accept, which closes the race in which the process exits and its id is reused (review R8) | Refused. Opening another account's process token needs a privilege the program does not hold (OpenProcessToken), so a failure is itself the sign of another account. **An elevated browser of the same account** may also be refused by this rule; that is the expected outcome (fail closed), not a fault: the interface is used from a browser that is not elevated (review R8; test 23.2 item 45) |
| macOS, other systems | No check yet. The review of draft 3 (R8) names an approach for macOS: `proc_listpids` over the program's own user, then `proc_pidfdinfo` with `PROC_PIDFDSOCKETINFO` to find the process holding the peer's socket; `libproc` lists only processes the caller may inspect, so "not found among my own processes" can be refused. To be assessed (24.2 item 26) | Not applicable |

**Honest fallbacks.** Where no check runs (macOS, a Linux system where neither the netlink family nor `/proc/net` can be read, for example in some containers), the program says so once in its terminal and in status (`interface.peer_check`: `same_user_only`, `unavailable`), and the interface's Settings, Application shows "Other accounts on this computer can reach Gazpacho's page; your passphrase is what keeps them out". The passphrase and its attempt limits (4.3) are then the barrier, as in draft 2. Nothing else changes.

**What it does and does not do.**
- It turns 5.7's "other operating-system users" row from "the passphrase only" into a defended row, removes their denial of sign-in, and stops another user taking the first-run start token even if they read it (4.3).
- It does not separate programs of the same user: that account is the boundary (5.7).
- `root` (or an administrator) is another account to this check, and can defeat it anyway; that is accepted. So is any forwarder that runs as root or as a service account: a port published from a container (`docker-proxy`), a system `socat`, a root-owned proxy. Their connections are refused as another account's (review R8).
- A program that itself runs as `root` (a build server may) treats every other user as another account; test 23.2 item 45's `root` case cannot be run there.
- The lookup costs a system call per connection. Connections are few (one browser, 32 at most, 3.1).

---

## 4. Authentication

Sign-in works as in professional desktop wallets (owner decision 14, 2026-11-12, citing Sparrow): the person unlocks with the **wallet passphrase**, which is also what decrypts the program's files (owner decision 13: files are encrypted from the start, on test networks too). The cryptography (how the passphrase becomes the storage key, the cipher, the file formats) is `spec/storage-encryption.md`'s (draft 3, "storage" below). This section uses six of its operations (storage 8.2): **set up** (passphrase rules, then the key file and the journal), **unlock** (passphrase in; storage key in memory, or "wrong passphrase" out, or "these files are older than this wallet's last saved state"), **start as restore** (after that answer, with the passphrase again), **check** (while unlocked: is this the passphrase?), **drop** (lock), and **words** (the passphrase opens the 24 words for one reveal or one check). Each runs Argon2id, about a second at the default (storage 4.2), one at a time on a thread of its own, at most one queued. A call that runs one answers when it finishes; the interface shows "Checking…" meanwhile, and the 10 s and 30 s limits of 3.1 apply to receiving the request, not to the answer.

### 4.1 Why a browser interface needs more than a desktop wallet does

Sparrow is a desktop program: its window is drawn by the program itself, and nothing else on the machine can type into it. Gazpacho's window is a web page, and the program behind it answers HTTP on loopback. **Every other web page open in the same browser can send requests to loopback**, and every other program on the machine can too. A passphrase alone would therefore not be enough: a page on any site could post guesses, or post requests with a session it somehow obtained, and before any passphrase exists anyone who reached the port first could create or restore a wallet. So, on top of the passphrase, the program refuses requests that are not from its own page (section 5: exact `Host`, `Origin`, fetch metadata, no CORS, JSON only), keeps the session token where no other port's page can read it (4.4; review F1), rate-limits passphrase attempts, and protects the first run with a start token only the program's own browser launch carries (4.3).

### 4.2 The pieces

| Piece | What it is | Lives | Lifetime |
|---|---|---|---|
| **Wallet passphrase** | Chosen by the person at first run (12.2, 12.4), under storage 4.1's rules: normalised to NFC, at least 15 code points, at most 1,024 bytes of UTF-8, not on the blocklist, not "gazpacho" or the wallet's name, not three or more of the wallet's own words in order; no composition rules | Only in the person's head. The program receives it in a request body, uses it for one derivation, and wipes it (storage 8.4; 12.7's rules apply to it as to the words). Never stored, logged, put in a digest, or sent anywhere | Until the person changes it (1.0.0, `POST /api/v1/wallet/passphrase`, the old passphrase in the request) |
| **Storage key** (MSK, storage 4.3) | Random, wrapped under a key derived from the passphrase | The program's memory, only while the wallet is unlocked | Dropped at lock and at stop. **Kept at `revoke-all`**, which signs everyone out but leaves the wallet unlocked (4.5, 4.9; draft 2's table said otherwise) |
| **Bundle key** (KB, storage 8.7.3) | Random, independent of the passphrase | Only the operating system's key store, with storage's store record of counters beside it, and the program's memory, locked or not. There is no file fallback: with no key store there is no bundle, and a locked wallet watches nothing (reason `no_key_store`, 4.7) | For the wallet's life. It opens only the watch-and-exit bundle, the penalty file, the watcher's log and the attempts file's tag (4.7). 1.0.0: Slice 1 builds no watcher |
| **Start token** | 32 random bytes, base64url (43 characters), made only while **no wallet exists** | The program's memory, and the fragment of the address in the redirect file the program opens in the browser (4.3) | **Spent at its first presentation**, whatever follows; 10 minutes. A new one, and a new redirect file, at every first-run launch. **No wrong-attempt counter** (review R5): a wrong token is refused and counts nothing |
| **First-run code** | 10 characters from a 32-letter alphabet, `ABCDE-FGHJK` (50 bits). The fallback when the program cannot open a browser (headless, a server reached through a tunnel) | The program's memory; printed to the terminal | One use, 10 minutes, at most 3 unused; only while no wallet exists |
| **Socket token** | 32 random bytes, file `socket.token` in a per-user runtime folder **outside** the data folder (storage 12.2: `$XDG_RUNTIME_DIR`, the macOS per-user temporary folder, the Windows user temporary folder; a subfolder named by a hash of the data folder's path; folder owner-only, file POSIX 0600 or an owner-only access list set at creation) | For the command line and the test harness on the local socket only (4.6) | **Made at unlock, deleted at lock and at stop** (storage 12.2); rotated by `revoke-all`. None exists while the wallet is locked or absent (3.2) |
| **Session token** | 32 random bytes, base64url, sent as the header `X-Gazpacho-Session` | The program's memory, with the `Host` value it was created under; the interface keeps it in `sessionStorage` and memory, never in a cookie, `localStorage`, markup or a URL (4.4) | Until sign-out, idle sign-out, the key actually being dropped at lock, or program stop. Valid only under its own `Host` (`401 not_signed_in` under another). Three kinds: `setup` (4.3), `files_behind` (4.7) and `normal`. **At most 8**: a ninth sign-in ends the session unused for longest, because tabs closed without signing out leave sessions until their idle sign-out, and refusing would lock the person out; ending one needs the passphrase, so it is no denial by anyone else |

Nothing about sessions is saved to disk. A restart locks the wallet and signs everyone out; the watcher (4.7) runs while it is locked.

### 4.3 Getting in

**Normal sign-in (a wallet exists).**
1. The program starts with the wallet **locked**: it holds no storage key, so it cannot read its journal and does nothing for the person yet (4.7). It prints the plain address, with nothing secret in it.
2. The interface shows one field: the wallet passphrase. The person types it; the interface sends `POST /api/v1/session` with `{ "passphrase": "…" }`.
3. The program unlocks the storage with it. On success it starts the core from the journal, starts a session and answers with the session token **in the body**. On failure: `401 wrong_passphrase`.
4. If the wallet is already unlocked (another tab, or a signed-out browser while the program kept running), the passphrase is checked against the unlocked storage in the same way and a new session is started; the key is not unlocked twice.

**First run (no wallet, no passphrase yet).** Nothing protects the port except who gets there first, so the program makes sure that is the person. Draft 2 opened the browser at the address with the token in it; on Linux that address then sat on the command line of the launcher and the browser, which every local user can read by default (proc(5): `hidepid` mode 0 "is the traditional behavior, and the default"; review N3). Now:
1. At every start the program first deletes any `first-run.html`, and any `gazpacho-first-run-*` folder of its own (below), left by an earlier run (a crash between writing and deleting it would otherwise leave a spent token on disk). It starts listening (3.1), then makes the start token and writes the **redirect file** `first-run.html` in its data folder (folder 0700, file 0600; on Windows an owner-only access list set at creation). The file holds no script, only `<meta http-equiv="refresh" content="0;url=http://127.0.0.1:<port>/#start=<start token>">` and the same address as a link, for a browser that ignores the refresh.
2. It opens the default browser **on the file's path**. Only the path, which reveals nothing, is on any command line; the token is inside a file only the person's account can read. Jupyter Server launches its browser the same way by default (`ServerApp.use_redirect_file`, Jupyter redirect).
   - **Confined browsers** (review R4). On Linux the data folder is under `~/.local/share`, and snap-packaged browsers, Ubuntu's default Firefox among them, cannot read files under hidden folders of the home directory (Launchpad bug 1959417, cited by the review); Jupyter's users met exactly this. So on Linux the program reads the default browser's desktop entry (`xdg-settings get default-web-browser`, then the entry's location): an entry from snapd's or Flatpak's exported applications means a confined browser. For one, the redirect file goes instead into a new owner-only folder `gazpacho-first-run-<random>` in the person's download folder (`xdg-user-dir DOWNLOAD`), which is not hidden and which snap's `home` interface and the usual Flatpak browser permission are expected to allow (test 23.6 item T6 confirms it per package), and that folder is deleted with the file. Where the folder cannot be made, or the browser's package is not recognised as one that can read it, the program opens the browser on the plain address and uses the code flow (below).
   - **The code, without a command line.** When the code flow is used and standard output is not a terminal (a program started from a desktop menu), the program shows the code in a desktop notification that it sends itself over the session D-Bus (`org.freedesktop.Notifications`). It **never runs `notify-send` or any other program with the code as an argument**, which would put the code in `/proc/*/cmdline` again. Without a notification service the code is printed only to a terminal, or given by `gazpacho first-run-code` over the local socket.
3. The token is in the **fragment**. A browser never sends the fragment in the HTTP request (it is not part of the request target), so it never reaches the program's request line, any proxy or any access log. The interface reads it at load, at once replaces the address with the plain one (`history.replaceState`), and sends the token in the body of `POST /api/v1/session/start` with `{ "start_token": "…" }`.
4. **The token is spent at its first presentation**, whether or not that session then creates a wallet, and the program deletes the redirect file at once. It also deletes the file when the token expires (10 minutes) and at stop. A second presentation answers `409 token_used` with `params.used_at`.
5. The program answers a **setup session** (below).
6. A page opened any other way while no wallet exists, including another browser, another user's page, or a bookmark, sees "Open Gazpacho from the program, or type the code it printed" and can do nothing.

**A hijacked first run is said loudly.** If, within 10 minutes of the program opening the browser, the interface presents a start token and gets `token_used`, or gets `wallet_exists` while it holds no session, it shows, in place of every other screen:

> Someone may have used this program's start link before you. If you did not just set up Gazpacho in another tab or window, do not use this wallet and do not send coins to it. Stop Gazpacho and delete its data folder, then start again.

and the program prints to its terminal when the token was used, and whether that request came from this account (3.4). Where the same-user check runs, another account cannot connect at all, so this guards against a program of the person's own account, or a system without the check.

**Draft 5, gap 15: the 10 minutes after `wallet_exists`.**
- The program MUST answer `first_run_launched_at` in `GET /api/v1/session` from the moment it opened the browser on the redirect file, or printed or notified the first-run code, until 600 s later, in the same program run, **whether or not a wallet exists by then**. Outside that window, and in any later run, it MUST answer `null`.
- The interface MUST show the warning above when, holding no session, it presents a start token and gets `409 token_used`, or gets `409 wallet_exists` from `POST /api/v1/session/start`, and `GET /api/v1/session`, read again on that error, answers a `first_run_launched_at` less than 600 s before now by the machine's clock (the program and the browser share it).
- **A junk token raises no alarm** (review L1). The program MUST check a presented start token against this run's token **before** it checks whether a wallet exists. A token that is not this run's real token answers `400 bad_code`, with or without a wallet. Only the real token answers `409 token_used` (presented again) or `409 wallet_exists` (presented first, after a wallet was made with a code). Without this rule, any link of the token's form opened in the first 10 minutes would make the interface tell the person to delete the data folder. The API server of PR 47 answers `wallet_exists` to a junk token today, so this is a change to it (24.2 item 42).
- Rationale: draft 4's server answered the field only while no wallet existed, so at the one moment the `wallet_exists` half of the rule needed it, it was `null`, and the interface showed the ordinary sign-in screen. The field is a time, not a secret: it says no more than the redirect file's own modification time.
- Errors: none new.
- Example: the program's own start link is opened three minutes after someone created the wallet with a first-run code. The token was never presented, so the answer is `wallet_exists`, not `token_used`:

```
POST /api/v1/session/start        { "start_token": "…43 characters…" }
409 { "code": "wallet_exists", "message": "A wallet already exists.", "field": null, "params": {} }
GET /api/v1/session
200 { "wallet": "unlocked", "signed_in": false, "handover": true, "first_run_launched_at": 1794434100, "ended": null }
```


**Fallback for headless use.** When the program cannot open a browser (no display, a server viewed through a tunnel, a service), it prints a first-run code to its terminal if standard output is a terminal, and `gazpacho first-run-code` prints a new one over the local socket. The person types it in the page; `POST /api/v1/session/start` with `{ "code": "ABCDE-FGHJK" }` gives the same setup session. No redirect file is written in this case.

**Why a token in a URL is allowed here, and only here.** Draft 1 had "no secret in any URL" (5.5). The owner's design needs one: only the start token, only in the fragment, spent at first use, 10 minutes, valid only while no wallet exists, and removed from the address bar at load. What remains is that the browser may have recorded the address with its fragment in history (or synced history) before the interface replaced it, and that an extension with access to tabs or history sees it; by then the token is spent, and once a wallet exists no start token is accepted at all. A test (23.3 item 3) checks that no other URL ever carries a secret.

**The setup session** (review N6). `POST /api/v1/session/start` answers a session of kind `setup`.
- It can call only: `GET /api/v1/wallet/setup`, `POST /api/v1/wallet/create`, `POST /api/v1/wallet/restore`, `GET /api/v1/wallet/restore`, `POST /api/v1/wallet/finish-setup`, `POST /api/v1/wallet/passphrase/suggest` (12.9), the words calls of 12.3, `GET /api/v1/status`, `GET /api/v1/events`, `GET` and `DELETE /api/v1/session`. Anything else: `403 not_setup_call`.
- It needs **no fresh sign-in** for `create`, `restore` and `finish-setup`: no passphrase exists before them, and `create` and `restore` carry the passphrase being set.
- When `create` or `restore` succeeds, the session becomes `kind: normal`, and its fresh-sign-in window (4.8) starts at that moment, as if the passphrase had just been typed, because it just was.
- The **words calls are never covered by any window**: they carry the passphrase in their own body (12.3; storage 9.1, the words are sealed under a key from the passphrase). So the backup check right after creation asks for the passphrase once more, with the three words.
- **Its lifetime** (review R9) is any session's: it ends at idle sign-out (15 minutes without input, 4.7), at sign-out and at stop. If it ends **before** `create` or `restore`, the start token is already spent, so the plain address says "Start Gazpacho again, or type the code it prints": a restart makes a new token and redirect file, and `gazpacho first-run-code` gives a code over the local socket. After `create` it is an ordinary session, below.
- **A tab closed between `create` and `finish-setup`**: the wallet exists and is unlocked, `setup.state = created_not_finished` (7.5), and no start token or code is accepted any more. The plain address shows the passphrase field; a normal sign-in (`POST /api/v1/session`) leads the interface back into setup at `finish-setup`, and the words are shown again only by `reveal`. The same after a restart in between, with the unlock first.

**Attempt limits** (review N13). One rule for every call that runs the key derivation, so that no call is a cheaper oracle than another and no flood exhausts memory:
- **Which calls.** `POST /api/v1/session`, `POST /api/v1/session/fresh`, `POST /api/v1/wallet/unlock`, the words calls (12.3), every call that carries the passphrase in its request (4.8), and `create`, `restore` and the passphrase change (which set one).
- **Order.** `Host` (5.1), `Origin` and fetch metadata (5.2), content type (5.3) and the session or setup checks run first; a request refused by any of them touches no counter, so a page on any other origin, another loopback port included, cannot. Then, **before any derivation is started**: the attempts file's delay, then the slot. **One derivation runs at a time and at most one waits** (storage 8.2): a request that finds both taken answers `429 rate_limited`, `params.retry_after_s = 1`, without counting as wrong. So 32 connections sending passphrases at once start one derivation, not 32.
- **One counter for all of them**, kept in `attempts.gza` outside the encrypted store (storage 12.3: a count of wrong passphrases in a row, the last wrong time, and the time until which attempts are refused). One attempt per second; after 5 wrong in a row the delay doubles with each further wrong attempt, up to 15 minutes (**proposed**, D15). Every delay, the one-second one included, lasts at least its full length from the answer: its end is kept in whole seconds, rounded up (storage 12.3), so `retry_after_s` right after an answer can be one more than the delay. A right passphrase resets it. `create` and `restore` take the slot but cannot be wrong.
- **The delay is told** (draft 5, gap 12). Every `401 wrong_passphrase` MUST carry `params.retry_after_s`, the seconds until the counter takes the next attempt (at least 1), and `params.wrong_in_row`. The interface MUST hold the button for `retry_after_s` and SHOULD say when the delay starts to grow (after 5 wrong in a row). Both are learnt anyway by trying again; telling them saves the person guessing, and gives a local program sending passphrases nothing it did not have. Example: `401 { "code": "wrong_passphrase", "message": "Wrong passphrase.", "field": null, "params": { "retry_after_s": 4, "wrong_in_row": 7 } }`. `field` is `null`, as the server sends it. The API server of PR 47 sends `params: {}`, so sending both values is a change to it (24.2 item 42); until then the interface treats a missing `retry_after_s` as 1.
- **A missing or damaged attempts file is the strictest state** (storage 12.3): attempts are refused for 15 minutes from the moment it was found missing. Deleting it therefore never resets the limit; only the person's own account can delete it anyway (5.7).
- **Start token**: no counter at all (review R5). A cross-site navigation to `GET /` is allowed while no wallet exists (5.2), so any web page could make the interface present junk five times; with a counter that would cancel the codes. The token cannot be guessed (256 bits), so a wrong one is refused with `bad_code` and changes nothing, and only the real token's first presentation spends it. The interface presents a fragment only if it has the token's exact form (43 base64url characters), and otherwise ignores it.
- **First-run codes**, which arrive only as typed input: one attempt per second; 5 wrong in a row cancel every code that existed then. They run no derivation and have their own counter.
- Wrong attempts are logged as a count only. When they arrive faster than a person types, the program prints to its terminal that wrong passphrases are arriving from another program.
- A local process of the person's own account can still slow sign-in by sending wrong passphrases, because the delay is per program; where the same-user check does not run (3.4), so can another account's. Accepted (5.7).
- The passphrase's strength against offline guessing of a stolen file is storage's (its key derivation and the rules of storage 4.1), not this API's.

### 4.4 The session token, and why there is no cookie

**The program never sets a cookie, and ignores every `Cookie` header.** A browser sends cookies for `127.0.0.1` to every port of the host ("cookies do not provide isolation by port", RFC 6265 8.5), and `SameSite` does not separate ports either, because a site ignores the port (HTML origin; RFC 6265bis). A cookie would reach every other web server the person opens on loopback, which could replay it (review F1).

- The interface keeps the session token in **`sessionStorage`**, which belongs to the window's origin, port included (HTML storage; HTML origin), so a page on another port cannot read it. It is per tab, survives a reload and is cleared when the tab closes (MDN storage). Not in `localStorage`, a cookie, markup or a URL.
- A new tab asks over a `BroadcastChannel` whether an open tab holds a session; only same-origin pages receive the message (HTML messaging). If none answers within 500 ms, it shows the passphrase field. **No hand-over at all while the tunnel port is set** (3.3; review N7): a page of the same origin may then be another service's, so every tab signs in. The interface learns this from `GET /api/v1/session` (`handover: false`).
- Every API call except `GET /api/v1/session`, `GET /api/v1/version`, `POST /api/v1/session` and `POST /api/v1/session/start` carries `X-Gazpacho-Session`. (`GET /api/v1/status` also answers without one while the wallet is locked, with the locked shape of 4.7 only.) A non-safelisted header forces a cross-origin preflight (Fetch), which is refused (5.3).
- A session is valid only under the `Host` value it was created under (4.2), so a token taken from the `127.0.0.1` origin is refused under `localhost` or under the tunnel port.
- Script inside the interface's own origin can read the token; the defence is the content-security policy and the no-HTML-sinks rule (5.4).
- Sign-out and lock: the interface removes the token from storage and memory, and tells the other tabs (below). The answer also carries `Clear-Site-Data: "cache", "storage"`, as a **second wall only**: the specification it comes from acts only on responses it calls "a priori authenticated", and whether each browser honours it on `http://127.0.0.1` is a test (23.6 item T4). Nothing depends on it (review N10).
- Another server on loopback that the person visits receives no Gazpacho credential, and a replayed request without the header reaches only the four calls above and static files (tests 23.2 items 33, 34).

**The hand-over and relay messages** (review section 5, gap 5; draft 5 drops the worker, 10.3). Interface-internal, fixed here so that every tab is built to one protocol. The channel is named `gazpacho-session-<port>`; every message is an object with a `type`.

| Message | From, to | Fields | Meaning |
|---|---|---|---|
| `ask` | New tab, channel | `nonce` (16 random bytes, hex) | "Does any tab hold a session?" Never sent while `handover` is `false` |
| `offer` | A tab with a session, channel | `nonce` (the asker's), `session` | Sent only in answer to an `ask` received within the last second, and only while that tab's session is `normal` (never a setup session). The asker takes the first `offer` whose nonce is its own and checks it with `GET /api/v1/session` before showing anything |
| `signed_out` | Any tab, channel | | The session ended (sign-out, idle, lock, a `session` event, any `401`). Every tab drops its copy and shows the passphrase field |
| `leader`, `leader_gone` | A tab whose own stream opened or closed, channel | `tab` (random id) | `leader` when its stream opens; `leader_gone` when it closes the stream, on `pagehide` (after aborting the stream), and when its stream fails and it starts reconnecting. A tab following relays takes over on `leader_gone` or after 30 s with nothing relayed (10.3) |
| `event` | A tab holding a stream, channel | `topic`, `id`, `seq` | One relayed event (10.2), never content. A hint to ask again under the receiving tab's own session, never trusted as data |
| `tick` | A tab holding a stream, channel | `tab` | One relayed keep-alive (10.3), so a tab following relays knows the stream still lives (draft 5) |

**No worker** (draft 5, gap 8). Draft 4 held the stream in a `SharedWorker`. The pages' policy (5.4) has `require-trusted-types-for 'script'; trusted-types 'none'`, and the `SharedWorker` constructor passes its script address through Trusted Types (HTML workers: it takes `(TrustedScriptURL or USVString) scriptURL` and first gets a Trusted Type compliant string for the sink "SharedWorker constructor"), so with no policy allowed the page cannot create the worker at all; `tests/web/quality.spec.mjs` records the `TypeError` in Chromium. Naming a policy would add the one thing the policy exists to forbid, a place where page script turns a string into code to load. So draft 5 drops the worker and its messages (`token`, `sign_out`, `stream_state`), and every tab follows 10.3.

**Relays are hints only.** A relayed `event` or `tick` carries a topic, an id and a number and nothing else, and makes a tab ask again under its own session (10.2). A same-origin page that forges one can make a tab redraw, and nothing more; the session token is never on the channel except in `offer`, under the rules above. While `handover` is `false` no tab listens to or sends on the channel at all, which also answers review R7's concern now that there is no worker to attach to.

### 4.5 Session calls

All **S1**.

| Call | Request | Answer | Errors |
|---|---|---|---|
| `GET /api/v1/session` | | `{ "wallet": "none"\|"locked"\|"files_behind"\|"unlocked", "signed_in": false, "handover": true\|false, "first_run_launched_at": null\|… }`, or with a valid session `{ "wallet": "unlocked"\|"files_behind", "signed_in": true, "kind": "setup"\|"files_behind"\|"normal", "session_no": 3, "fresh_until_at", "idle_sign_out_at", "started_at", "handover", "lock": null\|{ "state": "held_for_signing", "lobby_ids", "since_at" }, "idle_lock": null\|{ … } }` (`idle_lock`: 4.10 IL-6; without a session, `idle_lock` is `null` or `{ "state": "waiting", "kinds" }` only; `held_for_payment` is withdrawn, 4.10 IL-7). `handover` is `false` while the tunnel port is set (4.4). `first_run_launched_at` is when the program opened the browser, or printed the first-run code, at first run, so the interface can word a hijack (4.3); it is answered **whether or not a wallet exists by then**, in the same run and until 600 s after that moment, and is `null` otherwise (draft 5, gap 15). `ended` (draft 5, gap 11): `null`, or `{ "reason", "at" }` when the request carried a session token that ended during this run (10.2). `lock.lobby_ids`: every lobby whose round holds the lock (several lobbies, 14.4). Never returns a secret | |
| `POST /api/v1/session/start` | `{ "start_token": "…" }` or `{ "code": "ABCDE-FGHJK" }` | `200`, `{ "session": "<token>", "kind": "setup" }` | `wallet_exists` (no start token is accepted once a wallet exists), `token_used` (`params.used_at`), `bad_code`, `code_expired`, `too_many_attempts`, `rate_limited` |
| `POST /api/v1/session` | `{ "passphrase": "…" }` | `200`, `{ "session": "<token>", … the fields of GET }`. Unlocks the wallet if it was locked (the unlock order of 4.7); otherwise runs storage's **check**. When the unlock finds the files older than the wallet's last saved state (storage 6.3 step 4), the answer is still `200`, with a session of **kind `files_behind`**, `wallet: "files_behind"` and `params.cause`: `behind` or `possibly_old` (4.7). The wallet stays locked (the keys are dropped again, and the watcher runs, 1.0.0) | `wrong_passphrase`, `rate_limited` (`params.retry_after_s`), `no_wallet`, `passphrase_not_checked` (the derivation failed, for example out of memory; not counted as wrong, storage 8.4), `node_stopped` (`journal_corrupt` or `storage_failed` found at unlock; the wallet stays locked, 4.7) |
| `POST /api/v1/session/fresh` | `{ "passphrase": "…" }` | `{ "fresh_until_at": … }` | `wrong_passphrase`, `rate_limited` |
| `DELETE /api/v1/session` | | `204`, `Clear-Site-Data`. Signs this browser out; the wallet stays unlocked and keeps working | |
| `POST /api/v1/wallet/lock` | `{ "confirm": "lock_wallet" }`, and while anything needs watching also `"confirm_locked"`: `"watcher_only"` while a watcher will run, or `"nobody_watching"` when none will (the watcher off, no key store, and every Slice 1 build); and, **only when `watching.unlock_by` is not `null`** (something to take out, 1.0.0), `"confirm_unlock_by_height"`: the `watching.unlock_by.due_height` the warning showed (4.7). Slice 1 never sends it. **While a deadline-bound action is pending** (4.10 H3): refused as `deadline_pending_unwatched` until the Q11 notification exists; from then, also `confirm_deadline_amount_sat`, `confirm_deadline_height` and `confirm_deadline_items_digest`, the values of the first answer's `409 deadline_pending` (4.10 IL-7). The lock runs 4.10 IL-5's sequence. Fresh sign-in while anything needs watching | `202`, `{ "wallet": "locked" }`, or `{ "lock": { "state": "held_for_signing", "lobby_ids": [ … ] } }` while a ready check this program answered is within its attempts or partial signatures are out (4.7), and never `held_for_payment` (withdrawn 2026-12-11, 4.10 IL-7). From S1.5 every answer also carries `host_recovery_pending`: the ids of the hosted factories whose recovery is planned or running (15.6), `[]` when none; when it is not empty the interface says "Recovery runs only while the program is unlocked." Sessions end when the key is actually dropped, not before | `fresh_sign_in_needed`, `confirm_mismatch`, `hosting_lobby_open` (`params.lobby_ids`: every Open hosted lobby; cancel them first, 4.7), `deadline_pending` and `deadline_pending_unwatched` (`params.items`, `amount_sat`, `deadline_height`, `items_digest`, and `wake_from_height` for `deadline_pending`; 4.10 IL-7) |
| `POST /api/v1/session/revoke-all` | `{ "confirm": "revoke_all" }` | `204`. Every session ends, every code and start token is cancelled, the socket token is rotated. **The wallet stays unlocked and the storage key is kept.** Fresh sign-in | `fresh_sign_in_needed` |
| `POST /api/v1/wallet/start-as-restore` (S1) | `{ "confirm": "restore_new_keys", "passphrase": "…" }` (4.8, kind A), from a `files_behind` session or on the local socket | `202`, `{ "wallet": "restoring" }`. Storage's **start as restore** (storage 6.3 step 4, 8.2): the program starts on these files with a restore marker and a new epoch (`journal.md` 8.2), keeps the guard's epochs and any `.newer` watcher files, and goes on with the unlock order of 4.7 from step 4. The session becomes `normal`. Factories from the files are `restoring_unconfirmed` until their hosts or the chain show current data (12.6), and lost seats are listed (`restored_seats_lost`) | `wrong_passphrase`, `rate_limited`, `confirm_mismatch`, `not_files_behind` (the wallet is not in that state) |

### 4.6 The command line and the test harness

- A client that is not a browser sends `Authorization: Bearer <socket token>` **on the local socket only**; on the TCP port it is refused (`400 bearer_not_on_tcp`). With `Origin`: `403 forbidden_origin`. With a session header too: `400 two_credentials`.
- While the wallet is locked there is no socket token (4.2, storage 12.2): the socket answers `GET /api/v1/status`, `GET /api/v1/version` and `POST /api/v1/wallet/unlock` with `{ "passphrase" }` without one (3.2), under the limits of 4.3, and, while the wallet is `files_behind`, `POST /api/v1/wallet/start-as-restore` with the passphrase. So nothing on the socket unlocks a wallet without the passphrase. `POST /api/v1/wallet/unlock` answers `200 { "wallet": "unlocked" }`, or `409 files_behind` with `params.cause` when storage found the files older than the wallet's last saved state (4.7). The test harness unlocks headless members this way, with the passphrase from its own fixture files; the command line reads it from the terminal with echo off or from a file descriptor, never from an argument (storage 8.4).
- Bearer requests need no fresh sign-in (the token holder is the same operating-system user, 5.7). They still need every echo field of 4.8, and every call that carries the passphrase in its request (4.8, kind A) needs it on the socket too: for the words that is the cryptography (storage 9.1), and for spends it keeps one rule for every client.
- `POST /api/v1/first-run-codes` makes a first-run code while no wallet exists, over the local socket only and without a token (none exists yet, 3.2); `wallet_exists` otherwise; from a browser session, refused.
- The command line is for start-up and diagnostics (owner decision 11).

### 4.7 Lock, idle and what keeps running

Draft 2 had a locked wallet "stop acting": no watching, no answering an old state, no leaving alone, until someone typed the passphrase, and every restart (a crash, an update, a power cut) locked it (review N2). Storage removes most of that hazard in 1.0.0 (storage 8.7, E-D13): the unlocked program keeps a small sealed **watch-and-exit bundle** and an append-only **penalty file**, under a bundle key that the locked program can use without the passphrase, and a locked program runs a **watcher** over them. The watcher **cannot finish an exit** (storage 8.7.1; `spec/exit.md` 5.6): under the taproot channel format the member never holds a final signature on its own commitment, and no bundle ever holds one, so the last step of leaving a factory needs the passphrase. Draft 3 said the opposite in several places (review R1).

**Slice 1 builds no watcher** (review R11; storage 8.7). A locked Slice 1 wallet watches nothing: `watching.state = nobody_locked`, reason `no_bundle`, and the lock is confirmed like going offline, with `confirm_locked` alone (Slice 1 has no `unlock_by`). **Slice 1 has no operating-system key store requirement**: it makes no bundle key KB and no store record, so it runs the same on a headless server without a Secret Service or systemd credential; its attempts file uses the plain-checksum mode of storage 12.3, and the keyed mode starts once a bundle exists (1.0.0). Everything below about the watcher is 1.0.0; every status value exists from Slice 1 on (2.1).

So signing out, locking and stopping are three different things:

| | **Signing out** (idle, or the person) | **Locked** (after every start, or "Lock the wallet"), 1.0.0 with the watcher | **Stopped** (the program is not running) |
|---|---|---|---|
| Keys in memory | All (storage key, seed) | **Only the bundle key's subkeys** (storage 8.1). Not the passphrase, not the storage key, not the seed | None |
| Watches its factories and the funding of unresolved creations | Yes (the node) | **Yes** (the watcher, from the bundle's outpoints) | No |
| Answers an old state of the host's | Yes | **Yes**, with the fully signed penalties in the penalty file, never a new signature; the penalties a short file lacks are missing (storage 8.7.4 rule 7) | No |
| Leaves a factory alone by its dates | Yes, to the end | **Starts, but cannot finish**: publishes the **tree path only**, by `leave_by_locked`; the last step, the commitment, needs the passphrase **by `unlock_by`**; after block H_leaf the host can take that balance | No |
| Pays fees | Yes | Only the pre-signed fee children of the tree steps, at their fixed rates, and only if fee coins were set aside (storage 8.7.2 item B7) | No |
| Signs anything new: a round, a channel update, a new fee level, a move, the commitment | Yes, for lobbies already joined | **No** | No |
| Talks to the host or any Lightning peer; joins, readies, hosts, answers `hello` | Yes | **No** | No |
| Takes or makes payments | Yes (1.0.0) | **No** | No |
| Reads or writes the journal | Yes | No: what the watcher sees and does goes to its own sealed log, which the next unlock treats as untrusted (below) | No |
| The API | Everything, to a signed-in session | Over TCP: `GET /api/v1/status` (the locked shape below), `GET /api/v1/version`, `GET /api/v1/session`, `POST /api/v1/session` (which unlocks), and from a `files_behind` session its calls (below). On the local socket, without a token: `GET /api/v1/status`, `GET /api/v1/version`, `POST /api/v1/wallet/unlock`, and while `files_behind` `POST /api/v1/wallet/start-as-restore` (4.6). Every other call `423 wallet_locked` | Nothing |
| The browser | Needs the passphrase again | Needs the passphrase again, which unlocks | — |

What goes into the bundle and the penalty file is storage 8.7.2's list (items B1 to B10) and `spec/exit.md` 5.6's records. Not in either, and so stopped while locked: **moving to the next factory** (it needs new signatures), the **commitment** step of leaving, claiming payments, and the host's own duties (answering members, running a ready check, rebroadcasting a funding it signed, cancelling a lobby at its deadline). Whether a host's signed funding belongs in the bundle is `spec/exit.md` 9.4's (24.2 item 23). **The host's recovery of a factory** (15.6, S1.5, INTERIM) is stopped too: a locked program runs no engine, so nothing starts, sweeps or raises an item until the next unlock, from which it resumes; the lock's answer lists those factories (`host_recovery_pending`, 4.5). Nothing is lost by waiting, since nobody else can take a timed-out output except by publishing the next tree level, which keeps the coins in the tree.

**Idle sign-out** (Slice 1: 15 minutes without input, **default, owner to confirm**; 1.0.0 Settings: never, 15 minutes, 1 hour). Only requests with `X-Gazpacho-User: 1`, set only from handlers of the person's input events, refresh the timer; event-driven refreshes never do (review F9). Idle **signs the browser out**. Draft 6 added: "it never locks the wallet (D13, accepted by the review): a locked wallet takes no part in rounds, moves or payments, and cannot finish an exit, and a timer must not cause that unseen." **Superseded 2026-12-11 by the idle lock (4.10, B0-4):** the wallet also locks itself after N minutes without use. That lock does not fire while a signing round, hosting or a deadline-bound action holds it, and the screen says why (4.10 IL-4, IL-6). Idle sign-out stays, with its own setting.

**Locking the wallet** is a deliberate button in Settings, never in the strip. Its effects on lobbies are those of pause (11.3) first: it leaves every lobby where it has sent nothing in a round. The lock is then **held**, not refused, while either of these lasts, and sessions stay valid until the key is actually dropped, so the person still sees why:
- a ready check this program answered is still within its attempts, or partial signatures are out in an unresolved round: `lock.state = held_for_signing` in `GET /session` and in status, until that round ends. The lock is held from the answer, not only from the partial signatures (after review H2.5), because composite 12.2 runs a check already answered to its end, so a lock does not cost the other members an attempt;
- ~~(1.0.0) an incoming payment's secret has been released and the host has not yet removed the payment by an irrevocable update: `lock.state = held_for_payment`~~. **Withdrawn 2026-12-11 (4.10 IL-7, OD-37):** the lock is no longer held silently for such a payment. Until the Q11 notification exists, it is refused (`409 deadline_pending_unwatched`, which names the amount and the deadline). From then, it answers `409 deadline_pending` and locks only on a second confirmation. Either way it runs 4.10 IL-5's sequence (freeze, check, then drop or wait). New payments are still stopped, and incoming payments not yet fulfilled are failed back, before the keys drop. Outgoing payments do not hold it.

A lock while this program hosts an **Open** lobby answers `409 hosting_lobby_open` with every such lobby in `params.lobby_ids`: a locked host cannot answer its members or cancel at the deadline, so the person cancels the lobby first (**proposed**).

**Locking while anything needs watching** (`watching.state` other than `nothing_to_watch`) is treated like going offline (4.8, 20.2; review N2): it needs a fresh sign-in and `confirm_locked`. **Only when something is to take out**, that is when `watching.unlock_by` is not `null`, it also needs `confirm_unlock_by_height`, echoing `watching.unlock_by` (a date, 7.2, kind `unlock_by`) as the warning showed it (cross-spec review D4, D5). `unlock_by` is `spec/exit.md` 5.6's: the last height at which an unlock still lets the node finish leaving with every margin, the minimum over the factories that have something to take out and over incoming payments whose secret is released. Where nothing is to take out (every Slice 1 wallet, whose members are owed nothing) it is `null`, and the lock takes `confirm_locked` alone. The warning says exactly what locked still does (review R1):

> While locked, Gazpacho keeps watching your factories. If a factory's date comes, it publishes the first steps of leaving without you, but the last step needs your passphrase: unlock before block [unlock_by] (about [date]). After block [H_leaf] the host can take that balance. While locked it will not move you to the next factory, answer your host, take part in signing, or send or receive payments.

When the tip is already within `WARN_LEAD` of a factory's `leave_by` (`spec/exit.md` 5.6), the warning starts with the stronger sentence: "Leaving a factory alone starts while Gazpacho is locked, at block [leave_by_locked]. Its last step needs your passphrase before block [unlock_by]." With nothing to take out, the sentences naming [unlock_by] and [H_leaf] are left out.

When no watcher will run (Slice 1, the watcher off, no key store), the confirm string is `nobody_watching` and the warning is the one for going offline: "While locked, nobody watches your factories and nothing leaves in time. Unlock before block [unlock_by] (about [date])." With no `unlock_by` (every Slice 1 wallet), the second sentence is "Nothing of yours is inside them to take out; Gazpacho checks what happened when you unlock."

**The locked status.** `GET /api/v1/status` while locked answers this shape and nothing else. Any local process of the person's account can ask, so it holds no amounts, outpoints, addresses, host keys or lobby ids (storage 8.6 item 3). Nothing in it is read from a clear field on disk: no date is stored in the clear (storage 8.7.6); the watcher reads `leave_by_locked`, `unlock_by` and the next action from the opened bundle and serves them here.

```json
{
  "wallet": "locked",
  "network": { "id": "signet", "test_coins": true },
  "lock": { "since": "start", "since_at": 1794434000 },
  "watching": {
    "state": "watcher_locked",
    "reason": null,
    "headline": { "code": "unlock_before", "tier": "important" },
    "dates_hidden": false,
    "factories_watched": 2,
    "leave_by_locked": { "height": 333100, "at_estimate": 1796335200 },
    "unlock_by": { "height": 333130, "at_estimate": 1796353200 },
    "next_action": { "height": 333100, "at_estimate": 1796335200, "what": "publishes_tree_steps" },
    "health": "up_to_date",
    "last_check_height": 330437
  },
  "doing": { "code": "wallet_locked", "params": { "watcher": "watching" } },
  "connection": { "chain": { "state": "agree", "height": 330437 } },
  "interface": { "peer_check": "same_user_only" }
}
```

- `lock.since`: `start` (locked since the program started, a restart included), `lock` (the person locked it) or `idle` (the idle lock, 4.10; 2026-12-11).
- **Who sees the dates** (review R6). `factories_watched`, `leave_by_locked`, `unlock_by`, `next_action` and `last_check_height` are given only to a connection that passed the same-user check (3.4), to the local socket (whose peer is checked, 3.2), or to a session (a `files_behind` session, below). Where `interface.peer_check` is `unavailable` (macOS today), any local account could ask, so a connection without a session gets `dates_hidden: true` and none of those fields: only `wallet`, `network`, `lock`, `watching.state`, `watching.reason`, `watching.headline`, `doing` and `interface`. The page then says "Unlock to see the dates". The chain tip in `connection.chain` is public and stays.
- `watching.state` (11.2): `watcher_locked` whenever the watcher runs, also with the chain view in doubt, when its `reason` is `chain_in_doubt` (the watcher still acts on `spec/exit.md` 4.5's estimate, which advances with the clock; cross-spec review D6); `nobody_locked` when it does not run; `nothing_to_watch` when the bundle holds no factory and no unresolved creation.
- `watching.reason`: with `nobody_locked`, why nobody watches: `no_bundle` (no bundle was written: **every Slice 1 build**, whatever the key store, R11), `no_key_store` (this computer has no operating-system key store Gazpacho can use, so no bundle exists; storage 8.7.3), `watcher_off` (the person's choice, 1.0.0), `bundle_key_unavailable` (the key store exists but did not give the bundle key, for example before the person has logged in), `bundle_refused` (the bundle is older than one already seen, or damaged; storage 8.7.4 rule 7). With `watcher_locked`, what limits it, the first that applies: `penalty_file_short` (the penalty file is shorter than the count the key store holds, damaged, or of another `file_id`, so some answers to old states are missing; it is still used for what it holds, and the watcher keeps going; storage 8.7.4 rule 7), `bundle_kept_as_newer` (the last unlock found the journal behind and kept the newer bundle, which the watcher now runs from; storage 8.7.4 rule 4), `penalties_only` (a `version_mismatch` stop with no key store: the watcher answers the host's old states from the journal's penalties, and publishes no exit and knows no `unlock_by`; `journal.md` 5 step 7; 2026-12-18, built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers), `chain_in_doubt` (the chain view is in doubt; above), or `null`. A penalty file is never a reason for `nobody_locked`; only a refused **bundle** is.
- `next_action`: the next height at which the watcher acts, and what it does then: `publishes_tree_steps`, `funding_deadline_passes`, `unfinished_deadline_passes`, `unlock_by_passes`. Never "leaves": the watcher does not finish an exit.
- `doing.params.watcher`: `watching`; `publishing_tree_steps` (it has broadcast a tree step of a factory, draft 3's `leaving_alone`); `waiting_for_unlock` (every tree step is out and only the commitment is left, which needs the passphrase); `host_closed` (the host's own current commitment of the channel is confirmed, `spec/exit.md` class S4: the balance waits in the member's output, with no deadline, for the unlock); `answering_old_state` (it has broadcast a penalty); `paying_fee` (it has broadcast a fee child); `off`. Once anything has been broadcast it stays shown until the unlock has checked the watcher's log.
- **`watching.headline`**, a code and a tier, is what the locked page and the program's terminal say, from these fields only. It is `spec/exit.md` 5.6's table, first match wins, with the rows this API adds marked:

| Code | Case | Headline (interface wording) | Tier |
|---|---|---|---|
| `host_closed` (added; cross-spec review, section 4 step 6) | Every channel with something to take out was closed by the host's own current commitment (`spec/exit.md` class S4: H-a, L-b, or H17 at `host_force_by`), so its balance waits in the member's output with no deadline | "The host closed this channel. Your balance waits for you; unlock to collect it." With an incoming payment whose secret was released and which is not settled, it adds: "Unlock before block [unlock_by], or a payment you received may be lost." | `important`; `at_risk` with such a payment |
| `deadline_passed_while_locked` | H_leaf passed while locked, with something to take out | "Unlock. A factory's deadline passed while Gazpacho was locked; it will check what happened." | `at_risk` |
| `past_unlock_by` | The tip is past `unlock_by` | "Unlock at once. It may already be too late to leave a factory in time." | `at_risk` |
| `tree_step_late` | A tree step is past its `step_due` (no fee coin, a fee spike, or another party's child on its anchor; `spec/exit.md` review F6) | "Unlock now. Leaving a factory is behind and needs a higher fee, which Gazpacho can only pay once unlocked. Unlock before block [unlock_by] at the latest." (`unlock_by` from the steps still missing) | `at_risk` |
| `second_stage_after_breach` | A host second-stage payment transaction appeared after a breach | "Unlock before block [unlock_by]. The host published an old state and moved payments out of it; answering that needs your passphrase." | `at_risk` |
| `payment_secret_released` | An incoming payment's secret was released and the payment is not settled | "Unlock with your passphrase before block [unlock_by], or a payment you received may be lost. Gazpacho stays locked after a restart, and claims nothing until you unlock it." (the second sentence 2026-12-12, revlockb M2-2) | `at_risk` |
| `waiting_for_unlock` | Tree steps done, waiting for the unlock (`doing.params.watcher = waiting_for_unlock`) | "Unlock now. Only the last step of leaving a factory is left, and it needs your passphrase. After block [H_leaf] the host can take this balance." | `at_risk` |
| `publishing_tree_steps` | The watcher is publishing tree steps, on time | "Locked and leaving a factory alone. The tree steps go out without you; the last step needs your passphrase. Unlock before block [unlock_by]." | `at_risk` |
| `penalty_file_short` (added; storage R2-1) | `watching.reason = penalty_file_short` | "Unlock now. Some of Gazpacho's answers to your host's old states are missing from this computer." | `at_risk` |
| `penalties_only` (added 2026-12-18; reviews A and B of #319, L1) | `watching.reason = penalties_only` | "Go back to the version of Gazpacho you used before, now. This version only answers your host's old states: it leaves no factory and does not know your deadline." | `at_risk` |
| `old_state_answered` | A revoked host state appeared and the penalty went out | "Locked. The host published an old state and Gazpacho answered it. Unlock to see." | `at_risk` until seen |
| `files_behind` (added; review R3) | `wallet = files_behind` (below) | "These files are older than this wallet's last saved state. Unlock to choose: start them as a restore, with new keys, or stay locked so you can put the newer files back." | `at_risk` |
| `nobody_watching_at_risk` | `nobody_locked` and the program knows something is to take out (the person chose "maximum privacy", `spec/exit.md` W5) | "Locked. Nothing is watched. Unlock before block [leave_by_locked], or a factory balance is at risk." | `at_risk` |
| `nobody_watching_locked` (added; draft 4 called it `nobody_watching`, which is also an attention code, cross-spec review D16) | `nobody_locked` in 1.0.0 and the program cannot tell what is to take out (no key store, the bundle key unavailable, the bundle refused) | "Gazpacho is locked, and nobody watches your factories while it is locked. Unlock to watch them." | `important` |
| `unlock_before` | Something to take out; the tip is before `leave_by_locked`. Also (2026-12-29, `spec/exit.md` 6.6) a factory with no place in the bundle, whatever the tip: `unlock_by` is then at the latest its E | "Locked. Gazpacho is still watching. Unlock before block [leave_by_locked]; by block [unlock_by] at the very latest, if Gazpacho keeps running: leaving a factory alone needs your passphrase for its last step." | `important` |
| `nothing_needs_you` | Nothing to take out anywhere, which includes **every Slice 1 wallet** (members are owed nothing, `spec/exit.md` 5.1) | "Locked. Gazpacho is still watching. Nothing needs you now." With `nobody_locked` (every Slice 1 build): "Locked. Nothing needs you now. Nothing is watched while Gazpacho is locked." With `nothing_to_watch`: "Locked. Nothing needs watching." | — |

  `[leave_by_locked]` is the locked status's `leave_by_locked` (equal to `leave_by` while `spec/exit.md`'s M_locked is 0, as on signet; cross-spec review D15). Where `dates_hidden` is true, or no bundle is open, the bracketed heights are left out of the wording, never guessed. While `host_closed` holds for one factory and a later row for another, the later row's case is judged without the closed channel, whose balance has no deadline. In Slice 1, which has no channels, the reachable rows are `files_behind` and `nothing_needs_you`, the latter with `watching.state = nobody_locked`, reason `no_bundle`, which the page also shows; no Slice 1 string promises an exit or says anything is watched.

**Files older than the wallet's last saved state** (review R3; storage 6.3 step 4). When an unlock finds the journal **behind** its mark file, guard, bundle or penalty file, or **possibly old** (a guard or mark file missing or damaged while a key file exists), storage does not start the node. The answer to `POST /api/v1/session` is a session of kind `files_behind`; `wallet = files_behind`, with `params.cause` `behind` or `possibly_old`; the keys are dropped again and, in 1.0.0, the watcher runs (from the newer bundle where one was kept); status has the locked shape with `wallet: "files_behind"` and `files_behind: { "cause" }`, and `doing.code = files_behind` (11.2). A `files_behind` session may call only `GET /api/v1/status`, `GET /api/v1/events`, `GET` and `DELETE /api/v1/session`, and `POST /api/v1/wallet/start-as-restore`; anything else answers `403 not_files_behind_call`. The person chooses:
- **Start as a restore** (`POST /api/v1/wallet/start-as-restore`, kind A, `confirm: "restore_new_keys"`): `journal.md` 8.2's restore on these files, with a new epoch, so no key used after them can come back; the factories they hold come back `restoring_unconfirmed` (12.6).
- **Stay locked**: sign out, or close the page. Nothing on disk changes, so the person can put the newer files back (from their own copy) and unlock again.

The interface never says the wallet is fine while `files_behind` holds (section 22). A key file with **no journal** is not this case: storage always starts it as a restore by itself (storage 6.3 step 0), and status then shows `restoring`.

**Unlocking** (`POST /api/v1/session` or, on the socket, `POST /api/v1/wallet/unlock`) follows storage 8.2's order (`spec/exit.md` W1 and W3; review R2):
1. **The derivation and the key file**, while the watcher keeps running. A wrong passphrase (`401`), a derivation that fails (`passphrase_not_checked`) or a damaged key file changes nothing: the watcher never stopped.
2. **The watcher stops** and writes its last log entry. From here the node and the watcher never run at once.
3. **The journal and storage's start rule** (storage 6.3). Files behind or possibly old: the answer above. A corrupt journal or a storage failure: `503 node_stopped` (`journal_corrupt`, `storage_failed`), status `wallet = node_stopped` in the locked shape. A journal another version of Gazpacho wrote (`journal.md` 5 step 7; 2026-12-18; built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers): its own start state, status `wallet = node_stopped` with reason **`version_mismatch`** (also while the keys are dropped), every call `503 node_stopped` with that reason, never `journal_corrupt`, and an unlock refused with the same answer: this version changed nothing in the journal, the version used before opens it, and no restore is offered or started. The keys are dropped and the locked watcher runs, with its facts in status as for a locked wallet (`journal.md` 5 step 7 says exactly what it watches): a member with a key store, from the penalty file and the bundle (penalties, the bundle's exits and its `unlock_by`); a member with no key store, which is every release build today, from the penalties its journal's S3 records hold, read before the keys drop (penalties only: no exit, no `unlock_by`; `watcher_locked` with reason `penalties_only`, or `penalty_file_short` when an S3 was refused, or `nobody_locked` with `no_chain` when no chain server is configured); a host, nothing (no watcher at all, D-jstep1-11). Nothing else runs: no channel, payment or exit of the node, so the person must go back to the version used before promptly, before any `unlock_by` deadline (review A and B of #315, M3; its re-check 1, 2026-12-18). The program answers so until it is stopped. For a corrupt journal or a storage failure, the keys are dropped and the watcher runs again (1.0.0) before the answer.
4. **The node starts** from the journal, connected to nothing; then the **chain servers connect**.
5. **The watcher's log is merged** in one batch as **untrusted input** (storage 8.7.4 rule 6): a claim that something was broadcast or spent becomes a record, and an activity entry, only once the chain view confirms it; nothing in the log changes held, exposed, round or channel state by itself.
6. **If the chain shows the member's own leaf kickoff or leaf transaction confirmed**, with the channel output unspent and something to take out (`spec/exit.md` W3; the decision is taken from the chain, never from the log alone), that batch records the exit and freezes the channel, and the node completes, saves and broadcasts the **commitment first**, as soon as the leaf transaction is confirmed, before any host is contacted and **whatever the saved pause says** (pause never stops or delays an exit, `spec/exit.md` 5.4, 11.3).
7. **The saved pause** (7.5) is applied, before anything connects to a host (11.3).
8. **Dates that passed while locked** are recorded by height: a hosted lobby's deadline, a funding deadline, an unfinished deadline, sticky-code lifetimes (computed from their activity entries, 11.2). Each takes its effect as the rules say once the chain view is trusted, as at any start; a hosted lobby whose deadline passed is cancelled (`cancel` reason 1 or 2) when its members can next be reached.
9. **The hosts connect**, and a `reset` event is sent.

A failure after step 4 is the node's ordinary stop (`node_stopped`, 8.1): the node is rebuilt from the journal; while it cannot be, the keys are dropped and the watcher runs again, as at a lock.

**Stopping the program** stops the watcher too: nothing watches until it runs again. Every "keep the app open" sentence stays true in that sense; "open" now includes "running, even locked", and a locked program still needs the person by `unlock_by`.

- **Pause** can be set while signed out only by signing in; a locked wallet already signs and joins nothing.

### 4.8 Fresh sign-in and the echo

Draft 2 had one kind: a 5-minute window, opened by any passphrase entry including the sign-in, shared by every sensitive call. A person who signed in and stepped away left the words one click away (review N5). Now there are two kinds.

**Kind A, the passphrase in the request.** The call itself carries `"passphrase": "…"`. The program checks it (storage's **check**, or **words** for the words) under the one counter and slot of 4.3, then acts; nothing is left open afterwards. A wrong passphrase answers `401 wrong_passphrase`, counts as wrong, does nothing, and leaves the session as it was. Kind A is for every call that **spends**, **shows or reads the words**, or **cannot be undone**.

**Kind B, a fresh sign-in.** The passphrase typed in the last 5 minutes (`POST /api/v1/session/fresh`, the sign-in itself, or `create`/`restore`, 4.3). Without one the call answers `403 fresh_sign_in_needed` and the interface asks for the passphrase. Kind B is for **reversible changes of whom or what the program trusts or listens to**: each can be put back, and none spends or shows a secret. Kind A calls never use the window.

**Both kinds need an echo**: a request field repeating the amount, address, value or target the person was shown. A mismatch answers `409 confirm_mismatch` with both values in `params` and does nothing. An echo catches a client bug or a stale preview; it does not stop a hostile script in the page, which can read the preview and fill the echo (review N5). Against that the defences are the content-security policy and the no-HTML-sinks rule (5.4), and, for kind A, that the script would need the passphrase.

| Call | Release | Kind | Echo | Why |
|---|---|---|---|---|
| `POST /api/v1/host/lobbies` (open a hosted lobby) | S1 | A | `confirm_funding_sat`: the preview's `funding_at_target_sat`; and `draft_digest` | Sets aside the funding and is the consent to spend it when the start rule is met, the largest spend the program makes |
| `POST /api/v1/wallet/phrase/reveal`, `POST /api/v1/wallet/phrase/check` | S1 | A | `confirm: "show_words"` (reveal); `check_id` (check) | They open the words, which are sealed under a key from the passphrase (storage 9.1) |
| `POST /api/v1/wallet/create`, `POST /api/v1/wallet/restore` | S1 | Setup session (4.3) | `confirm: "create_wallet"`; the passphrase twice | They set the passphrase |
| `POST /api/v1/host/lobbies/{id}/start` | S1 | B | `confirm_funding_max_sat`: the lobby's `set_aside_sat` (the factory output; shown "plus the network fee", which is paid on top) | An early start of a spend already consented to at opening; the automatic start needs nothing (15.2) |
| `PUT /api/v1/pause` with `{ "on": false }` (resume) | S1 | B | `confirm: "resume"` | Turns joining and signing back on. Pausing needs neither |
| `PUT /api/v1/conditions` when it loosens any value | S1 | B | `confirm_loosens`: the list of loosened fields the preview returned (13.2) | Widens what the app signs without asking |
| `POST /api/v1/session/revoke-all` | S1 | B | `confirm: "revoke_all"` | Signs everyone out |
| `POST /api/v1/wallet/lock` while anything needs watching | S1 | B | `confirm_locked`; and `confirm_unlock_by_height` only when `watching.unlock_by` is not `null` (1.0.0; never in Slice 1; 4.7); and, once Q11 exists, `confirm_deadline_amount_sat`, `confirm_deadline_height` and `confirm_deadline_items_digest` while a deadline-bound action is pending (before Q11 it is refused; 4.10 IL-7) | Like going offline: the program then signs, moves and answers the host no more, and cannot finish an exit |
| `POST /api/v1/wallet/start-as-restore` | S1 | A | `confirm: "restore_new_keys"` | Starts files older than the wallet's last saved state as a restore, under a new epoch; cannot be undone (4.7) |
| `DELETE /api/v1/host/lobbies/{id}/seats/{seat}` | S1 (provisional) | B | `confirm_seat`: the seat id | Removes a member before the start (15.2) |
| `POST /api/v1/lobbies/{id}/join` and `PUT /api/v1/lobbies/{id}/ready` with `ready: true` while `member_signing` is `at_join`; `POST /api/v1/lobbies/ready`; `POST /api/v1/signing/unlock` (1.0.0) | S1 | A | `seen_current_digest`, per lobby | The passphrase opens the lobby's signing gate and makes its factory key, for the values readied for (14.3) |
| `PUT /api/v1/signing` with `member_signing: "auto"` | S1 | B | `confirm_member_signing: "auto"` | The only request that can result in mode A; it widens what the program signs without asking, in every lobby (review H1) |
| `POST /api/v1/wallet/passphrase` (change it) | 1.0.0 | A (the old passphrase) | The new passphrase twice | It is the key to every file |
| `POST /api/v1/wallet/send` | 1.0.0 | A | `confirm_amount_sat`, `confirm_address`, and the `review_id` | Spends coins |
| `POST /api/v1/wallet/transactions/{txid}/speed-up` | 1.0.0 | A | `confirm_fee_sat`, `review_id` | Spends coins |
| `POST /api/v1/payments` | 1.0.0 | A, **every payment** (D5) | `confirm_amount_sat`, `confirm_total_max_sat`, `review_id` | Spends channel balance |
| `POST /api/v1/factories/{id}/leave-alone` | 1.0.0 | A | `preview_id`, `confirm: "leave_alone"`, `confirm_amount_sat_estimate`, and `insist` while a signed close is held | Cannot be undone; kills a held close |
| `POST /api/v1/host/factories/{id}/force-path`, `…/force-close` | 1.0.0 | A | `preview_id`, `confirm_cost_sat` | Spends on chain |
| `POST /api/v1/host/factories/{id}/recover` (INTERIM) | S1.5 | A | `preview_id`, `confirm: "recover"`, `confirm_back_sat` | Cannot be undone, and ends the factory for every member (15.6) |
| `POST /api/v1/backup/export` | 1.0.0 | A | `confirm: "export_backup"` | The file holds the words' entropy and opens with the passphrase (12.6; storage 11) |
| `POST /api/v1/wallet/replace`, `/remove` | 1.0.0 | A | `confirm` strings | They replace or remove keys |
| `POST /api/v1/factories/{id}/move` with `decision: "move"` | 1.0.0 | B | `seen_current_digest` | Moves the balance into a new factory under new terms, the same consent as joining |
| `POST /api/v1/backup/import`, `/ask-host`; `PUT /api/v1/backup/host-copy` with `on: true` | 1.0.0 | B | `confirm` strings | They replace the record of every factory, or send it to a host (which can open it only with the words, storage 11) |
| `PATCH /api/v1/settings/wallet` `network`; `PATCH /api/v1/settings/application` `interface` and `tunnel_port` | 1.0.0 | B | The new value, twice (`network` and `confirm_network`) | They change what the program is |
| `PATCH /api/v1/settings/application` making `wallet_lock_after_idle_s` longer or `null` | Slice 2 (B0-4) | B | `confirm_wallet_lock_after_idle_s`: the new value | Keys stay in memory longer (4.10 IL-2). Shorter needs nothing |
| `POST`/`DELETE /api/v1/settings/connections/servers`, `PATCH` `chain.mode`, `POST`/`DELETE /api/v1/settings/connections/hosts` | 1.0.0 | B | `confirm_address` or the server's id | They change the chain view or the hosts the app talks to (threat model 2.4) |
| `POST /api/v1/settings/watching/offline`; `PATCH` `who_watches`; the watcher's "maximum privacy" switch (`watch_while_locked: false`) | 1.0.0 | B | `confirm: "nobody_watching"` when watching stops; for `watch_while_locked: false` while any factory has something to take out, also `confirm_leave_by_height`, the earliest `leave_by` it puts at risk (`spec/exit.md` W5; review R12) | Watching off hides an old-state publication |
| `PUT /api/v1/host/node`, `POST /api/v1/host/node/test`, `DELETE /api/v1/host/node` | 1.0.0 | B | `confirm_address` | Sends a node credential (15.5) |
| `PATCH /api/v1/host/setup` raising `max_per_factory_sat` or `max_total_sat`, or changing the host key | 1.0.0 | B | The new values | Raises what hosting may spend |
| Automatic joining: `finish-setup` with `find` other than `browse`, and any change to a standing instruction or its budget | 1.0.0 | B | `confirm_budget` | A standing instruction joins, and so signs, without asking |

**The passphrase in a request is never kept.** It is removed before the request digest is computed (7.4), wiped after its one derivation (storage 8.4), and a replay of a kind A request by its `request_id` answers the saved status with the object's current state, without running the derivation, because a replay does nothing new and its answer shows only what a `GET` would (7.4).

**Not in the table, on purpose.** `join` and `ready` (S1) need no fresh sign-in: they spend none of the member's coins in 1.0.0, and their echo is `seen_current_digest`, the exact terms the person reviewed (14.2). Whether a stolen session's ability to join is acceptable is **default, owner to confirm** (24.1 D4). Pausing, tightening conditions, leaving a lobby, cancelling one's own hosted lobby and signing out also need none: each only reduces what the program does. Under `member_signing: at_join` (the default), a `join` or `ready` with `ready: true` carries the passphrase, because it opens the gate (14.3). No request except `PUT /api/v1/signing` can result in mode A, and that request is kind B (review H1).

### 4.9 Rotation and revocation

| Event | Storage key | Socket token | Sessions | Codes and start tokens |
|---|---|---|---|---|
| Program start | Not in memory (locked; the watcher runs in 1.0.0, 4.7) | None until unlock (storage 12.2) | None survive | None survive; a start token and its redirect file only if no wallet exists |
| Unlock | In memory | New; file written | The unlocking session starts | Unchanged |
| Unlock that finds the files behind (4.7) | Dropped again | None | A `files_behind` session starts | Unchanged |
| `start-as-restore` | In memory | New; file written | The `files_behind` session becomes normal | Unchanged |
| `revoke-all` | **Kept** | New; file rewritten | All end; streams closed | All cancelled |
| Lock | Dropped when the key is actually dropped (after a held round or payment, 4.7) | Deleted | All end at that moment | Unchanged |
| Idle or sign-out | Kept | Unchanged | That one ends | Unchanged |
| A ninth sign-in | Kept | Unchanged | The session unused longest ends (4.2) | Unchanged |
| A failed words check (12.3) | Kept | Unchanged | That session ends | Unchanged |
| A start token presented | — | — | — | That token spent; its redirect file deleted. A wrong token: nothing changes (4.3) |
| Wallet created or restored | Unlocked | New; file written | The setup session becomes normal | Every start token and first-run code cancelled for good |
| The idle lock is due but held (4.10 IL-5 step 5) | Kept | Kept | All browser sessions end, reason `idle_lock_waiting` | Unchanged |
| The idle lock fires (4.10) | Dropped, as at a lock | Deleted | All end at that moment, reason `idle_lock` | Unchanged |

There is no call that returns the socket token or the passphrase.

### 4.10 The idle lock, and what holds it (B0-4, B0-13; 2026-12-11, fix round 1 2026-12-12)

**Status.** Spec only, not reviewed after fix round 1. SAFE lane: two reviews before any code.
- **Sources:** the owner's instruction of 2026-11-26 (`docs/SLICES.md`, "Right after Slice 1: the idle lock"); plan draft 5 B0-4 and B0-13 (register G37; A-H1, A-R2-H1, A-R3-L1, B-R3-M2, C-R3-M2); owner decisions OD-30 (N; its fallback is used here) and OD-37 (the lock waits; a manual lock needs a second confirmation).
- It **replaces D13's "idle never locks"** (4.7, 24.1). Idle **sign-out** (4.7) stays as it is, beside the idle lock.
- **Fix round 1** (reviews revlocka and revlockb of #233, both NACK):
  - the lock moment is a fixed sequence, freeze then check then drop (IL-5);
  - the locked wallet gets a sealed deadline list covering every kind of hold (IL-8; storage item B10);
  - a released payment holds the lock until its claim is settled or provably lost (IL-4 H3);
  - until the Q11 notification exists, no reminder is promised, and a manual lock with a deadline-bound action is refused (IL-7);
  - every Low and nit of both reviews is applied (listed in the PR).
- **Fix round 2** (revlockb round 2; revlocka L6): committed, unreleased payments are failed back when a wait starts (IL-5 step 3); the refusal text says to start Gazpacho **and unlock it**; refusals lift the freeze; H2's wait ends the browser sessions too.
- The decisions are IL-D1 to IL-D17, at the end of this section.

**IL-1. What it is.** When N seconds pass without use (IL-3), the program locks the wallet by itself, by the sequence of IL-5.
- **It is the lock the person can choose by hand** (4.7; storage 8.1, **drop**): the node stops, the bundle and the penalty file are checked current, every key except the KB subkeys is wiped, the socket token is deleted, every session ends with the reason `idle_lock` (10.2), and the watcher starts. `lock.since` in the locked status is `idle` (4.7).
- **It differs from the manual lock in three ways**, all because nobody is there to answer:
  1. It never asks for a confirmation. Instead, it **does not fire while anything in IL-4 holds**.
  2. It leaves no lobby (IL-D5). Seats stay joined, as after a restart, which also starts locked. A ready check that arrives while the wallet is locked goes unanswered, which is the locked-seat case of 11.4 (`lobby_starts_soon`, `unlock_to_take_part`).
  3. It writes the activity entry `wallet_locked` with `who_decided: the_app` and `rule.code: idle_lock` (19) before the keys are dropped.
- **Pause's payment effects do apply** (IL-5): new payments stop, and payments not yet fulfilled are failed back before the drop.

**IL-2. N, and the setting.**
- **The setting** is `wallet_lock_after_idle_s` (20.4): `300`, `900`, `3600`, or `null` (never). **Default `900`** (15 minutes, OD-30's fallback; IL-D1).
- **`null` is accepted only on signet, testnet and regtest.** On any other network it answers `400 bad_value`. The programs refuse that network today; this rule keeps OD-30's "no never on the main network" if that ever changes.
- **Loosening.** Making N longer, or choosing `null`, is kind B (4.8), with the echo `confirm_wallet_lock_after_idle_s` (the new value). Making N shorter needs nothing.
- **Saved.** The value is saved in the journal's settings record before the call answers (7.5, "Lock setting"), so **it survives a restart**. It is read at every unlock; a locked program runs no timer.
- **Until the 1.0.0 settings call,** the B0-4 build serves `GET` and `PATCH /api/v1/settings/application` for this one field. Any other field of 20.4 in a `PATCH` answers `501 not_in_this_release`.
- **The test option `--test-idle-lock-div D`** follows the same rules as the other `--test-*` options. It divides **every duration of this section** by D: N, the check period, the 5 s firing bound and `PREFREEZE_S` (revlocka L2). With D = 300, the default N is 3 s, the setting `300` gives 1 s, and the firing bound is about 17 ms. It never makes `null`.

**IL-3. What counts as use.** The timer restarts at:
- a request on a valid session that carries `X-Gazpacho-User: 1`, whichever session sends it. This is the same mark that refreshes idle sign-out (4.7, review F9), set only from handlers of the person's input events;
- a right passphrase in `POST /api/v1/session`, `POST /api/v1/session/fresh` or `POST /api/v1/wallet/unlock`, or in any kind A call (4.8);
- a request on the local socket that carries both the bearer token and `X-Gazpacho-User: 1`. **The command line sets the mark only when its standard input and standard output are both terminals** (revlockb L-3). A script, a cron job or the test harness therefore never counts as use, even when it calls the command line.

Nothing else restarts the timer:
- requests without the mark (polls, refreshes after events);
- the event stream and its keep-alives, or the relay messages between tabs;
- a wrong passphrase;
- the engines' own work: rounds, payments arriving, blocks, host messages, the watcher.

A request refused before the session check (section 5: `Host`, `Origin`, fetch metadata) never touches the timer.

**The clock.**
- There is **one timer per program**, not one per session.
- It runs on a clock that **counts the time the computer sleeps**: Linux `CLOCK_BOOTTIME`, macOS `mach_continuous_time`, Windows `GetTickCount64`. A computer that wakes after N therefore starts IL-5 at its first check. Changes to the wall clock do not move it.
- The program checks at least once a second, and starts IL-5 within 5 s of N.

*Why only the person's input.* A web page on another origin cannot send a request that passes section 5, so it cannot keep the wallet open. A process of the person's own account can, but while the wallet is unlocked such a process can read its memory anyway (storage 8.3, "not defended").

**IL-4. What holds it.** At N the lock is **due**. While it is due:
- if H2 holds, the lock just waits (`waiting`), with no freeze, because a host must keep routing. The browser sessions still end (IL-5);
- otherwise IL-5 runs. While any hold remains, the lock stays `waiting` (IL-6) and IL-5 runs again within 5 s of the last hold ending;
- use (IL-3) ends the due state and lifts the freeze. The timer then restarts from that use. **The end of a hold does not restart the timer.**

**H1. A signing round.** This is the `held_for_signing` condition of 4.7: a ready check this program answered is still within its attempts, or partial signatures are out in an unresolved round. While the lock is due, the program **answers no new ready check** (part of the freeze, IL-5 step 1), so the wait ends with the rounds already under way. Each round has its own deadlines (`signing_ends_by`), so the wait is bounded.

**H2. Hosting** (IL-D4). H2 holds while either of these lasts:
- an Open hosted lobby, which the manual lock refuses as `hosting_lobby_open`;
- a hosted factory with a host duty that has a date: going on chain for an incoming or outgoing payment (`payment.md` PM-13, `go_on_chain_by` at `M_host`), `host_force_by` (`exit.md` H17), or the spare sweep by `host_spare_by`.

The host's recovery of 15.6 does not hold it: nothing is lost by waiting (4.7). A locked host cannot carry out any of the duties above (4.7).

**H2 ends** when no hosted lobby is Open and no hosted factory has a duty left. A hosted factory has no duty left once it has ended (`exit_ended`, with every output it watches spent and buried B deep), or when its member has moved out. So a host with live factories stays unlocked for their life (IL-D4). While it waits, its browser sessions end (IL-5).

**H3. A deadline-bound action** (B0-13; OD-37). This is an action whose missed deadline lets another party take the person's funds, and which the locked watcher cannot carry out. **Each kind holds until its outcome is settled on chain or off it, never merely until its date** (revlocka M3, revlockb M-3): after the date, the race may still be won by the unlocked wallet's rebroadcasts and fee climbs (`exit.md` 5.4).

- **(a) The claim of a released payment.** This is an incoming payment whose secret this program released (the `release` record), and which the host has not removed by an irrevocable update.
  - Deadline: `go_on_chain_by(h)` (`exit.md` 4.4). Amount: the payment's `amount_sat`.
  - **It ends** at the first of these:
    - the payment is removed by an irrevocable update, so it is credited;
    - the output that carries the payment is spent by a transaction buried B deep, either M's claim (settled) or the host's timeout spend (provably lost);
    - under design 2, the channel output that carries it is paid out at E, and that payout is buried B deep. A channel output unspent at E pays the member everything, payments in flight included (`exit.md` 4.4).
  - Passing h does **not** end it.
- **(b) Answering a forced or started exit.** This is an exit in progress (`exit_started`, whatever started it, including the host forcing the member's path) whose next step needs the key and has a payment date:
  - the commitment (`exit.md` 6.3 step 5), where a payment claim needs it;
  - the claims of 6.3 step 6, before h.

  Deadline: that step's date (`go_on_chain_by(h)`). Amount: the member's outputs of that commitment, plus the claims. **It ends** when the step is buried B deep, or when the output it spends is spent by another transaction buried B deep.
- **(c) A penalty below the needed rate.** These are actions the locked watcher holds pre-signed but cannot complete at the **needed rate**, the rate the wallet's estimator would use for that action now (`exit.md` 5.4):
  - a confirmed revoked host commitment whose penalty is not buried, and whose highest held rung is below the needed rate;
  - a host second-stage output with no penalty held (`exit.md` 6.6).

  Deadline: `penalty_send_by` or `second_stage_unlock_by`. Amount: the output's value. **It ends** when that output is spent by a transaction buried B deep.

**Not holds:**
- a balance by itself (under design 2 the watcher publishes the payouts at E without an unlock, `exit.md` 6.6);
- a penalty whose held rungs cover the needed rate (B0-7);
- outgoing payments (they come back by timeout, and the host goes on chain for them, PM-13);
- payouts at E;
- anything in an INTERIM factory, which holds no balance (`exit.md` 4.5; `safety-rule.md` H17).

**Fail closed** (IL-D12). When the program cannot tell, it treats the item as holding, and reports it as its own kind, `chain_in_doubt` (IL-6). Two cases:
- the chain view is in doubt (11.2) while a payment is released or an exit is under way;
- no fee estimate exists for a case of (c).

This puts the moment of the lock partly in the hands of whoever can disturb the chain servers. The direction is deliberate, money before key exposure, and the screen says so.

Under B0-13b (OD-39), pre-signed claim fee levels would let (a) end for a claim whose highest level meets the needed rate. Until then, (a) holds until its outcome is settled.

**IL-5. The lock moment: freeze, check, then drop or wait** (revlocka M1, revlockb H-1; fix round 2: revlockb M2-1, L2-1, L2-3, L2-4, revlocka L6 and its nits). Both the idle lock and the manual lock fire only through this sequence. **Nothing may release a secret between the last check and the drop.**

1. **Freeze.** Under the channel engine's own serialisation (the same order its journal records follow):
   - it accepts no new incoming payment, and fails new adds back, including an add the host sends again after a reconnection;
   - it releases no new secret;
   - it offers no new outgoing payment;
   - the program answers no new ready check.

   A secret already released stays released, and it is sent again after a reconnection (`channel.md`, "A released secret is final"). That is not a new release: no new `release` record is written, and B10 is unchanged. **The freeze lasts as long as the lock is due** (IL-D11, revlockb L-6): new payments to a person who is away are failed back, so the hold ends with the items already pending.
2. **Check.** H1, H2 and H3 are evaluated from the journal's confirmed state, with the freeze in force. H2 cannot normally arise inside the freeze, because opening a hosted lobby is a request, and a request is use. It is checked anyway, so that the code does not depend on that reasoning. For a manual lock, this step also compares the H3 items with the confirmation (IL-7).
   - **A refused manual lock lifts the freeze at once**, whatever refused it: `deadline_pending`, `deadline_pending_unwatched`, `confirm_mismatch`, `hosting_lobby_open`, `fresh_sign_in_needed`, or a missing confirmation. Payments then flow as before the request (revlockb L2-1).
3. **Fail back what is not released** (revlockb M2-1, revlocka L6). Every committed incoming payment whose secret this program has not released is failed back, in one update, waiting at most `PREFREEZE_S` (60 s, `exit.md` 6.3 step 1). This runs whether or not anything holds. **While the lock waits**, every add that becomes committed is failed back in the same way, at once.
   - Why: such a payment is not deadline-bound, so failing it back costs only that payment. Kept unanswered through a wait that can last days, it would make the host go on chain by its `go_on_chain_by(h_out)` (`payment.md` PM-13, "The outgoing side"). That would force the member's tree path and close its channel.
   - **A host that does not take the fail-back** within `PREFREEZE_S` does not stop the lock (IL-D16). The payment's secret was never released, so it needs no claim. If the host later goes on chain for it, it forces the member's path, as it would whether the member were locked or not, and the payouts at E pay the member (`exit.md` 6.1, `host_forcing`). The cost is that forced exit, its fees for the host and the leaf, and the closed channel. No principal is lost.
4. **If nothing holds, drop.**
   - Check H1 to H3 again, in the same critical section of the engine that then stops it. The freeze guarantees the result is unchanged. The check is the guard: a change is a fault, which is logged, and then the wallet stays unlocked, the freeze stays, and the sequence runs again from step 2.
   - Then come 8.7.4 rule 3 (the bundle, B10 included, the penalty file and the store record are current), the activity entry, and the drop of storage 8.1.
5. **If anything holds, wait.** `idle_lock.state = waiting` (IL-6), and the freeze stays. **Every browser session ends**, with reason `idle_lock_waiting` (10.2; revlocka L4): an unattended tab must not keep its powers through a hold that can last hours. The node keeps running, and the socket token is kept, because only the person's own account can read it (5.7). Signing in again is use (IL-3). When the last hold ends, the sequence runs again from step 2.

**H2's wait** skips the freeze (IL-4), so a waiting host keeps routing. Its **browser sessions still end** with `idle_lock_waiting`, as in step 5 (revlockb L2-2). The host's engines keep running. When H2 ends (IL-4), the sequence runs from step 1.

**The manual lock through the same sequence.**
- Step 1 runs at the request.
- Step 2 compares the H3 items with the confirmation, and every refusal lifts the freeze.
- A `held_for_signing` wait keeps the freeze, and step 3 applies to it.
- After the round, step 2 runs again. If **any H3 item exists that the person did not confirm**, the wallet is **not** locked: the freeze lifts, the wallet stays unlocked, and the attention item `lock_not_done` (11.4) names the new item. Items that ended in between do not stop the lock.

**IL-6. The screen says why.** `GET /api/v1/session` (with a session) and the unlocked `GET /api/v1/status` carry `"idle_lock": null | { … }`, `null` only while no wallet is unlocked:

```json
"idle_lock": {
  "after_s": 900,
  "state": "waiting",
  "due_at": 1794435300,
  "waiting_for": [
    { "kind": "payment_claim", "payment_id": "pay_51", "factory_id": "fac_2d91", "amount_sat": 12000,
      "deadline": { "kind": "claim_on_chain_by", "due_height": 330512, "...": "7.2" } }
  ]
}
```

- **`state`** is `off` (N is `null`), `counting` or `waiting`.
- **`due_at`** is the last use plus N, so it is in the past while `waiting`.
- **`waiting_for`** is `[]` unless `waiting`. Its items come in this order:
  - `{ "kind": "payment_claim", "payment_id", "factory_id", "amount_sat", "deadline" }` (H3 a);
  - `{ "kind": "exit_step", "factory_id", "step", "amount_sat", "deadline" }` (H3 b);
  - `{ "kind": "fee_short", "factory_id", "amount_sat", "deadline", "needed_rate_sat_per_kvb", "held_rate_sat_per_kvb" }` (H3 c);
  - `{ "kind": "chain_in_doubt", "factory_id", "since_at" }` (fail closed, IL-4);
  - `{ "kind": "signing_round", "lobby_ids" }` (H1);
  - `{ "kind": "hosting", "lobby_ids", "factory_ids" }` (H2).

  `deadline` is a date (7.2): of the new kind `claim_on_chain_by` for (a), and of the step's own kind otherwise. After the date has passed, the item stays, with `deadline.state` showing it is past, until its outcome is settled (IL-4).
- **Without a session** (after IL-5 step 5 ended the sessions), `GET /api/v1/session` answers `idle_lock: { "state": "waiting", "kinds": [ … ] }`: the kinds only, with no amounts, ids or heights, like the locked status (4.7). The sign-in page says "Gazpacho has not locked itself yet, because something of yours needs it unlocked. Sign in to see what."
- **The attention item `idle_lock_waiting`** (11.4) is raised while `waiting`, and carries the first item. Its tier is `important`, or `act_now` once the earliest deadline is within `WAKE_LEAD` or past. The interface words it from the first item's kind, after "Gazpacho has not locked itself after 15 minutes without use, because":
  - `payment_claim`: "a payment of [amount] sat you received must be claimed on chain by block [deadline] (about [date]) if your host does not settle it."
  - `exit_step`: "leaving a factory needs a step only an unlocked Gazpacho can send, by block [deadline]. [amount] sat depend on it."
  - `fee_short`: "your host published an old state, and answering it needs a higher fee than Gazpacho holds ready, by block [deadline]. [amount] sat depend on it."
  - `chain_in_doubt`: "Gazpacho cannot yet trust what the chain servers say, and something of yours may need it."
  - `signing_round`: "a signing round is still running."
  - `hosting`: "you are hosting, and a locked host cannot answer its members."

  Each ends: "It locks itself as soon as that is done."
- The lock fires by IL-5. The sign-in page then says "Locked after 15 minutes without use" (`ended.reason = idle_lock`).

**IL-7. A manual lock with a deadline-bound action** (OD-37; A-R3-L1).

**Until the Q11 notification is built** (IL-D14), any H3 item makes the lock refuse. The coordinator's fix round chose this, following revlockb M-1 and M-2, so that a confirmation never rests on a reminder that does not exist.
- `POST /api/v1/wallet/lock` answers **`409 deadline_pending_unwatched`**, whatever it confirms, and the wallet stays unlocked. Its `params` are `items` (as in IL-6), `amount_sat` (their sum), `deadline_height` (the earliest deadline, `null` when no item has a known block: the interface then names no block and says to unlock as soon as possible) and `items_digest` (below).
- The interface says plainly that no reminder is possible: "Gazpacho cannot lock now. [The item's sentence of IL-6.] A locked Gazpacho cannot do this, and cannot remind you to unlock. Stay unlocked until it is done. If you stop Gazpacho, start it **and unlock it with your passphrase** before block [deadline]: a restarted Gazpacho is locked, and does nothing about this until you unlock it."
- The same answer applies whenever no watcher will run (IL-D7: the watcher off, no key store, no bundle), after Q11 too.

**Once Q11 is built,** the second confirmation of OD-37 applies:
- **The first request** answers `409 deadline_pending` with the same `params` plus `wake_from_height` (`deadline_height − WAKE_LEAD`). Nothing changes. The interface shows the item's sentence of IL-6, then: "If you lock now, unlock before block [deadline], or you may lose [amount] sat. Gazpacho will notify you on this computer from block [wake_from_height]."
- **The second request** adds `confirm_deadline_amount_sat`, `confirm_deadline_height` and `confirm_deadline_items_digest`. The digest is the SHA-256 of the RFC 8785 form of `items` (7.4's canonical form). The amount and the height alone could match a different set of items (revlockb nit). The request is still a fresh-sign-in call (4.8).
  - A mismatch answers `409 confirm_mismatch` with the new values, and nothing changes.
  - With all three right, IL-5 runs. Its step 2 must find no H3 item outside the confirmed set; otherwise the lock answers `confirm_mismatch` and lifts the freeze.
  - After a `held_for_signing` wait, IL-5's manual rule applies (`lock_not_done`).
  - The activity entry `wallet_locked` (`who_decided: you`, `params.how = manual_with_deadline`, the items, `amount_sat`, `deadline_height`) is saved before the keys drop.

**`held_for_payment` is withdrawn** (IL-D6). Draft 6 held a manual lock silently until the host removed the payment. The value is reserved and never sent.

**IL-8. The sealed deadline list, and the reminder** (revlocka M2, revlockb L-2, M-1).

**The source.** The locked wallet reads its deadlines from storage item **B10, the deadline list** (storage 8.7.2), sealed in the bundle like every other item. It holds one entry per H3 item that the watcher cannot derive alone:
- (a) per released, unremoved payment: the local payment number, h, the height `go_on_chain_by(h)`, and the channel's local number;
- (b) per key-needing exit step: the factory's local number, the step, and its date.

No amount, payment hash or secret is stored, so B10 stays safe under invariant T: it holds no transaction at all.

**When B10 is written.**
- An entry is written in the **same anchored batch** as the record that creates it (`release`; `exit_started`, or the step's record), under 8.7.4 rule 1: the bundle is rewritten before that batch is confirmed.
- An entry is removed in the batch that records its end (IL-4).
- A crash right after a release therefore restarts locked with the entry already sealed.

**What the watcher derives itself.** The watcher derives (c) from the penalty file (B6: the trigger txid and the send-by delta) and from the chain: `penalty_send_by` once the revoked commitment confirms; `second_stage_unlock_by` once a second-stage transaction without a held penalty confirms. It compares the top rung with its own fee estimate.

**The design-2 `unlock_by`** (`exit.md` 4.4, new) is the minimum over B10's deadlines and the derived (c) deadlines, or `null` when there are none. The locked status serves it as `watching.unlock_by`, and its headlines (4.7, `exit.md` 6.6) name it. The INTERIM `unlock_by` of `exit.md` 4.5 and B5 is not used for this.

**The reminder.**
- **Until Q11's sender exists, there is none, and nothing promises one.** The manual lock is refused (IL-7). A wallet that is locked with B10 entries can still arise: a restart, or a crash after a release, starts locked, and nobody confirmed that. For it, the locked headline names the deadline (`payment_secret_released`, or the item's row, 4.7). The program also writes a diagnostic line to its terminal and its log at `unlock_by − WAKE_LEAD`, and every 6 blocks after that. **That line is not called a reminder anywhere in the interface.**
- **From Q11** (register row 236: a desktop notification the program sends itself, with no browser tab needed and nothing leaving the computer), the same moments send the notification. Its text is per kind, and always without an amount, because a notification is seen by anyone at the screen: "Gazpacho needs your passphrase before block [unlock_by] (about [time]) to [claim a payment you received | finish leaving a factory | answer an old state your host published]."
- **`WAKE_LEAD`** = 36 blocks (**proposed**, about 6 hours). The test option `--test-wake-lead` sets it.
- **The test sink.** The test option `--test-notify-file` appends each line, diagnostic or notification, as `{ "at_height", "code": "unlock_needed", "kind", "unlock_by", "channel": "log"|"desktop" }`.

**IL-9. Constants.**

| Name | Value | Source |
|---|---|---|
| N default | 900 s | OD-30 fallback, **owner to confirm** (IL-D1) |
| N choices | 300, 900, 3600, `null` (test networks only) | IL-D1 |
| Check period; start of IL-5 | 1 s; within 5 s of N or of the last hold's end | IL-3, IL-4 |
| `PREFREEZE_S` | 60 s (`exit.md` 6.3 step 1) | IL-5 |
| `WAKE_LEAD`; repeat | 36 blocks; every 6 blocks | **proposed** (IL-D8) |

**IL-10. Tests.** Every test asserts outcomes: states, amounts, heights and txids, never only that a rule fired.

*T-B0-5* (program test, the real program with `--test-idle-lock-div 300`, so the default N is 3 s and the firing bound about 17 ms; no chain needed):
1. **Locks and wipes at N.** With no use after a sign-in, at N plus the bound:
   - `GET /api/v1/status` answers the locked shape, with `lock.since = idle`;
   - the old session token answers `423 wallet_locked` with `params.ended.reason = idle_lock`;
   - the socket token file is gone;
   - the unlock module reports no storage key held (the manual lock's own wipe check, reused);
   - the activity entry `wallet_locked` (`the_app`, `idle_lock`) is there after the next unlock.

   It is not locked at N − 100 ms.
2. **A request just before N resets the timer.** A marked request at N − 500 ms: still unlocked at N + 500 ms, and locked by (N − 500 ms) + N plus the bound.
3. **Unmarked traffic does not reset it.** None of these keeps the wallet from locking by N plus the bound: a status poll every 50 ms without the mark, an open event stream, a wrong passphrase, a bearer request without the mark, and the command line run with its standard input not a terminal.
4. **A lock during a round waits for it.** A ready check is answered at N − 100 ms, and the round's partial signatures are delayed past N (test hook on the host).
   - Just after N the wallet is unlocked, with `idle_lock.waiting_for = [{ kind: signing_round, lobby_ids: [that lobby] }]`, and the browser session has ended with `idle_lock_waiting`.
   - A second lobby's ready check arriving then is not answered.
   - The round completes: the factory's funding txid is the one the round signed, and the member's tree is held whole.
   - The lock fires within the bound of the round's end.
5. **The setting survives a restart.** `PATCH` to `3600` (with a fresh sign-in and the echo), stop, start, unlock:
   - `GET` answers `3600`, and `idle_lock.after_s = 3600` with `due_at` equal to the unlock plus 12 s (3600 / 300);
   - the wallet is unlocked at 11 s and locked by 12 s plus the bound.

   Then `PATCH` to `300` with no fresh sign-in: `due_at` is the last use plus 1 s, the wallet is unlocked before `due_at` and locked by `due_at` plus the bound (revlocka L2).

   Lengthening N without a fresh sign-in answers `fresh_sign_in_needed`; with a wrong echo, `confirm_mismatch`; shortening needs neither. `null` with the network set to anything but a test network answers `bad_value` (unit test of the settings check).
6. **Sleep counts** (unit test with an injected clock): boot time advancing past N with the monotonic clock still behind starts IL-5 at the next check.
7. **A payment at the lock tick** (revlocka M1, revlockb H-1; channel-engine simulator with a real engine). A test hook commits an incoming payment of X sat, and tries to fulfil it, at each of these moments:
   - the tick at which the lock becomes due;
   - between IL-5 steps 1 and 2;
   - between steps 2 and 3, and between steps 3 and 4;
   - during the fail-back update;
   - for the manual lock, during a `held_for_signing` wait;
   - during a wait held by another item, after the host's connection drops and comes back (revlockb L2-4).

   For each moment, the test asserts exactly one of two outcomes:
   - the wallet is still unlocked, with `waiting_for[0] = { payment_claim, amount_sat: X }` and its deadline;
   - the payment was failed back: there is no `release` record, X is not credited, and the host's fail-back is recorded.

   It is **never** locked with a released payment. For the manual lock, a payment released during the round wait ends in `lock_not_done`, still unlocked.

   **The reconnection moment** asserts three things more:
   - the host's add, sent again after the reconnection, is failed back, and its amount is not credited;
   - a secret released before the freeze is sent again, with no new `release` record and the B10 entry unchanged;
   - the wallet is still `waiting` with the same item.
8. **A payment committed just before the freeze is failed back promptly** (revlockb M2-1, revlocka L6). A payment of Z sat is committed (both commitments signed) but not fulfilled, 100 ms before N, while a signing round (H1) keeps the lock waiting. The test asserts that:
   - the fail-back of Z is recorded within `PREFREEZE_S` of the freeze, scaled by the divisor;
   - no `release` record exists for Z, and Z is not credited;
   - the wallet is `waiting` with only the round's item.
9. **A refused manual lock lifts the freeze** (revlockb L2-1). A manual lock refused as `deadline_pending_unwatched`, and separately one refused as `confirm_mismatch`, is followed by an incoming payment of W sat. W is fulfilled and credited, `idle_lock.state` is not `waiting`, and no fail-back is recorded.

*Unit tests* (simulator, the hold function and its ends):
- Each of H1, H2, H3 (a), (b) and (c) alone holds a due lock. The item it reports has the expected kind, amount and deadline.
- The hold ends only at the end condition of IL-4:
  - (a) is still held at h + 1 with the claim unconfirmed;
  - (a) ends when the claim is buried B deep, or when the host's timeout spend is;
  - (b) and (c) end when the protected output's spend is buried.
- Two fail-closed cases report `chain_in_doubt`: a released payment with the chain view in doubt, and a (c) case with no fee estimate.
- A penalty whose top rung meets the needed rate does not hold.
- B10 is written in the anchored batch of `release`, and removed in the batch that ends the item. A bundle read back after a simulated crash between the two holds the entry.

*R-B0-5* (regtest, needs `GZ_BITCOIN_BIN`; one host and two members). The payee member M holds a payment of X sat whose secret it released, and the host never removes it (host test hook: it withholds the update that removes it). M's idle timer passes N.
- **The lock does not fire.** At N + 1, after 10·N, and at the block before `go_on_chain_by(h)` (revlockb L-5), the test asserts:
  - M is unlocked;
  - `idle_lock.state = waiting`, with `waiting_for[0] = { kind: payment_claim, amount_sat: X, deadline.due_height: go_on_chain_by(h) }`. The test computes that height from h, B, A, n and M, independently of the program;
  - the attention item `idle_lock_waiting` is up;
  - a new incoming payment of Y sat sent meanwhile is failed back, and Y is not credited (the freeze);
  - **a second payment P2 of Z sat**, committed to M just before N but not fulfilled, is failed back within `PREFREEZE_S` of the freeze, with no `release` record for it. M's channel stays open past P2's `go_on_chain_by(h_out)`, and the host broadcasts no transaction of M's path for it: the test checks every block's transactions against the path's txids (revlockb M2-1).
- **The claim at the deadline.** At `go_on_chain_by(h)`, M publishes its claim. The test asserts:
  - the claim's txid, and that it confirms before h;
  - M's commitment's own output pays exactly its balance, and the claim pays X less the claim's fee, which equals the fee in the activity entry's saved copy;
  - the host's timeout spend at h fails `testmempoolaccept`, because its input is spent.
- **The lock fires next** (revlockb L-4). The hold ends when the claim is buried B deep, and the lock fires within the bound: `lock.since = idle`. Then the test unlocks, mines past the outputs' delays, lets the sweep run (`exit.md` 6.3 step 7), and asserts that M's payout script holds balance + X, less the fees recorded in the activity entries.

*R-B0-5, fee-spike variant* (B-R3-M2, C-R3-M2; needs B0-10's absolute fee cap). Before the deadline, the mempool floor is raised far above the default rate.
- **Within the cap.** M, unlocked, funds the claim's fee child from a wallet coin at the needed rate, within the absolute fee cap. The claim confirms before h, with its amount and txid asserted. The claim is still unconfirmed at h + 1 in one run, held there by the floor; the wallet is then still unlocked and still bumping. That is the "(a) ends at h" mutant's catch.
- **Above the cap.** The person is asked, and the question is asserted. No automatic spend is broadcast: the mempool is asserted to hold none of M's spends.
- **Nobody answers.** The hold lasts until the host's timeout spend is buried B deep, M's loss is exactly X, and only then does the lock fire (revlocka M3).

*R-B0-5, manual-lock variant* (A-R3-L1), with the same pending payment.
- **Before Q11.** `POST /api/v1/wallet/lock` answers `409 deadline_pending_unwatched`, with `amount_sat = X`, `deadline_height = go_on_chain_by(h)` and the items digest. It gives the same answer when it carries all the echoes. Status still says `unlocked`, and the node still answers. A web test of the warning asserts two things (revlockb M2-2): the text names no reminder, and it says to start Gazpacho **and unlock it with your passphrase** before the deadline block. A payment sent to M right after the refusal is credited, because the freeze was lifted (revlockb L2-1).
- **After Q11 (run when the sender lands):**
  - the first request answers `deadline_pending` with `wake_from_height`;
  - an echo of X − 1, or a wrong digest, answers `confirm_mismatch`, and the wallet stays unlocked;
  - with all three echoes right, the answer is `202` and the wallet locks;
  - the notify file is empty before `wake_from_height`, holds one `desktop` line with `unlock_by = deadline_height` at it, and a second line 6 blocks later. No line holds an amount;
  - after an unlock before the deadline, the claim's txid and amount are asserted as in the base test;
  - in a run never unlocked, the host's timeout spend confirms at h, and M's loss is exactly X, the amount confirmed. This shows what the confirmation costs; it is not a defence firing.

*R-B0-5, restart variant* (revlocka M2, revlockb L-5). M is killed right after its `release` batch is confirmed, then started again.
- It is locked (`lock.since = start`), with the headline `payment_secret_released`.
- The same-user locked status gives `watching.unlock_by.height = go_on_chain_by(h)`, read from B10.
- The notify file has a `log` line at `go_on_chain_by(h) − WAKE_LEAD` and none before it.
- After an unlock, the claim goes out by `go_on_chain_by(h)` and confirms before h, with its txid and amount asserted.

*R-B0-5, forcing variant* (revlocka L3; plan A-R3-L1's idle-locked forcing case). With the payment pending, the host publishes M's path. M stays unlocked:
- `waiting_for` holds the `payment_claim` item, and an `exit_step` item for the commitment that the claim needs;
- M completes the commitment and the claim;
- M receives exactly its balance plus X less the recorded fees;
- the lock fires only after both are buried.

*R-B0-5, unwatched variant.* With the watcher off, the lock answers `deadline_pending_unwatched` even after Q11, and the wallet stays unlocked.

*Mutants to list with the build* (the per-area list, by the numbers rule). Each must be killed by the named test:

| Mutant | Killed by |
|---|---|
| The H3 (a) check removed (the lock fires, and no claim goes out) | R-B0-5 |
| The final check of IL-5 step 4 removed, or the freeze removed | T-B0-5 item 7 |
| (a) ends at h | The fee-spike variant |
| The timer restarted by an unmarked request | T-B0-5 item 3 |
| The command line marking a command whose input is not a terminal | T-B0-5 item 3 |
| A hold's end restarting the timer | T-B0-5 item 4, on its bound |
| The B10 write moved after the batch | The restart variant |
| The manual lock not refused before Q11 | The manual-lock variant |
| Committed, unreleased payments kept unanswered through a wait (no fail-back at step 3) | T-B0-5 item 8; R-B0-5's P2 |
| The freeze kept after a refused manual lock | T-B0-5 item 9; the manual-lock variant |

**IL-11. Decisions** (also in the PR, with their D- ids).

| # | Kind | Decision | Revisit |
|---|---|---|---|
| IL-D1 | OPTIONS | N defaults to 15 min, with choices 5, 15, 60 min and never (test networks only). Trade-off: a shorter N keeps keys in memory for less time (A-H1, threat DV-2), but a locked member takes no rounds, moves or payments, and **cannot receive Lightning payments**. With 15 min, a person who walks away stops receiving | OD-30's answer |
| IL-D2 | DEVIATION | The idle lock reverses D13 ("idle never locks"). D13's reason, that a timer must not lock the wallet unseen, is met by IL-4's holds and IL-6's reasons | Never, while B0-4 stands |
| IL-D3 | OPTIONS | Use is only the person's marked requests and right passphrases. The command line marks a command only when its input and output are terminals, so scripts never count | If a host service needs scripted use counted |
| IL-D4 | OPTIONS | Hosting holds the idle lock (H2), with no freeze, so in practice a host with live factories never idle-locks. Other options: (b) idle-lock hosts too, which stops their members' payments and the host's own deadlines; (c) a host-only setting | Storage 8.6 item 8 (unattended unlock for hosts) |
| IL-D5 | OPTIONS | The idle lock leaves no lobby (unlike the manual lock's pause effects), because a timer should not give up seats the person chose. This is the same state as after a restart. The cost is that other members can lose a ready-check attempt (revlocka L5) | When the ready checks missed by locked seats (`unlock_to_take_part` items, and hosts' `member_refused` counts) show lobbies stalling |
| IL-D6 | DEVIATION | `held_for_payment` is withdrawn for the manual lock, and replaced by OD-37's named second confirmation (after Q11) or a refusal (before Q11) | OD-37's answer |
| IL-D7 | OPTIONS | With no watcher, a lock with a deadline-bound action is refused (fail closed), since nothing could remind the person or act | When a reminder works without the bundle |
| IL-D8 | UNCLEAR | Q11's desktop sender is not built. Until it is, a terminal and log line is written for diagnosis only, and it is never called a reminder. `WAKE_LEAD` = 36 blocks is proposed | When Q11's sender lands |
| IL-D9 | OPTIONS | The timer counts sleep (`CLOCK_BOOTTIME`), so a laptop woken after N locks at once (fail closed) | Never |
| IL-D10 | CRITICAL | The lock moment is freeze, check, then drop or wait, under the channel engine's serialisation, for both locks and after a round wait. Without it, a secret released between the check and the drop leaves a payment locked with no hold (revlocka M1, revlockb H-1) | If the payment engine gains its own lock-aware gate |
| IL-D11 | OPTIONS | While the lock is due, payments stay frozen: new incoming payments are failed back, so a hold cannot be extended by new payments while the person is away (revlockb L-6). Committed payments whose secret is not released are failed back when the wait starts, not kept (fix round 2, revlockb M2-1). Other option: keep receiving, which extends the hold and the keys' time in memory | OD-30's answer, or if missed payments matter more than key exposure |
| IL-D12 | OPTIONS | Fail closed toward the money: with the chain view in doubt, or no fee estimate, the lock waits, so whoever disturbs the chain servers can delay it. The screen shows `chain_in_doubt` (revlockb L-7) | If a bound on the wait is wanted (for example a notice after a day) |
| IL-D13 | OPTIONS | The locked wallet's deadlines come from a new sealed item, B10, written in the same anchored batch as `release` or `exit_started`, plus what the watcher derives for penalties. The design-2 `unlock_by` is their minimum. Other option: one design-2 field in B5, which cannot name each item's kind | When B0-13b adds pre-signed claim levels |
| IL-D14 | DEVIATION | Until Q11 exists, a manual lock with any H3 item is refused (`deadline_pending_unwatched`), instead of OD-37's second confirmation, which needs a working reminder. The coordinator chose this (revlockb M-1, M-2) | When Q11's sender lands, the confirmation path of IL-7 applies |
| IL-D15 | OPTIONS | While the idle lock waits, for any hold, H2 included (fix round 2, revlockb L2-2), browser sessions end (`idle_lock_waiting`). The node keeps running, and the socket token is kept (revlocka L4). Other option: keep the sessions, which leaves an unattended tab its kind B powers for hours | If the command line is ever exposed beyond the person's own account |
| IL-D16 | OPTIONS | A host that does not take the fail-back within `PREFREEZE_S` does not stop the lock (revlockb L2-3). The unreleased payment needs no claim. If the host goes on chain for it, it forces the member's path whether or not the member is locked, and the payouts at E pay the member. Cost: that forced exit, its fees and the closed channel; no principal. Other option: hold the lock until the host takes the fail-back or the payment's `go_on_chain_by(h_out)` passes, which keeps keys in memory without protecting any money | If hosts are seen to ignore fail-backs |
| IL-D17 | OPTIONS | The refusal text and the `payment_secret_released` headline tell the person to start Gazpacho **and unlock it** before the deadline, because every start is locked and a locked Gazpacho claims nothing (revlockb M2-2) | Never |

---

## 5. Browser security

The threat: a web page from anywhere, open in the same browser as the interface, tries to read from or act on this API; or another web server on loopback, which the person visits, tries to obtain a credential; or a hostile name, description or note written by a host or member tries to run as script inside the interface.

### 5.1 Host check, against DNS rebinding

Every request's `Host` header must be exactly one of:

| Socket | Allowed `Host` |
|---|---|
| TCP | `127.0.0.1:<port>`, `localhost:<port>`, `[::1]:<port>` |
| Local socket | `localhost` |

Anything else, a missing `Host`, or two `Host` headers: `421 Misdirected Request`, code `bad_host`, with no other content. This is checked before anything else, including static files. A page on `rebind.attacker.example` whose name has been pointed at `127.0.0.1` sends `Host: rebind.attacker.example:39735` and is refused. A page that addresses the IPv4 unspecified (all-zeros) address, which some systems route to loopback listeners, sends that literal as its `Host` and is refused the same way (test 23.2 item 2).

### 5.2 Origin and fetch metadata

- **Every request that is not `GET` or `HEAD` must carry `Origin`**, and it must equal `http://` followed by the request's `Host` value. `Origin: null`, another port, `https`, or a missing `Origin` on a session request: `403`, code `forbidden_origin`. Bearer requests (4.6) must carry no `Origin`.
- **`GET` and `HEAD`** with an `Origin` header follow the same rule.
- **`Sec-Fetch-Site`**, when present: API calls need `same-origin`; static files and `GET /` also accept `none` (the person typed the address). `same-site` is refused: other ports on `127.0.0.1` are "same site" to a browser (HTML origin; Fetch Metadata). `cross-site` is refused, with one exception below.
- **A refused page is a plain page, not a bare `403`** (review N15). `GET /` refused by fetch metadata answers `403` with a small static page, under the headers of 5.4, saying: "Open Gazpacho by typing its address yourself: http://127.0.0.1:<port>/". Refusing a link from another local page stays right: it stops a local page from opening the interface with a fragment of its choosing.
- **The first-run exception.** The redirect file of 4.3 is a `file:` page, whose origin is opaque, so the navigation it starts is expected to arrive with `Sec-Fetch-Site: cross-site` (Fetch Metadata, navigation). **While no wallet exists**, and only then, `GET /` also accepts `cross-site` when the request is a top-level navigation (`Sec-Fetch-Mode: navigate` and `Sec-Fetch-Dest: document`). The page it loads holds no data; a start token in its fragment works only if it is this program's unspent token, and a wrong one counts nothing (4.3, review R5), so a web page that navigates there with junk gains nothing and cancels nothing; framing is refused (5.4). Once a wallet exists the exception ends. Test 23.6 item T5 records what each browser actually sends.
- **`Sec-Fetch-Dest`** on `GET /api/v1/…`, when present, must be `empty` (a `fetch()` call). An `<img>`, `<script>` or `<iframe>` pointing at an API path is refused with `403`.
- These headers are absent in some browsers (older Safari among them). Nothing depends on them alone: `Cross-Origin-Resource-Policy` on every response (5.4) and the session header (5.3) hold without them.
- **The interface's requests use `fetch()` in its default mode** (`cors`), never an HTML form and never `mode: "same-origin"`. With `Referrer-Policy: same-origin` (5.4) the browser then always sends the interface's real origin (Fetch, "append a request `Origin` header"; review F17).

### 5.3 No CORS, and the CSRF defence

- **No CORS at all.** No response ever carries an `Access-Control-Allow-*` header, including `Access-Control-Allow-Private-Network`. `OPTIONS` is answered `405`, code `no_cors`. So a cross-origin request that needs a preflight never reaches a handler.
- **The session header.** Every API call except the four that need no session (4.4) carries `X-Gazpacho-Session`. A header outside the CORS-safelisted list (`Accept`, `Accept-Language`, `Content-Language`, `Content-Type` with three values, `Range`; Fetch) forces a preflight across origins, so a page on another origin, another loopback port included, cannot send it; and it cannot learn the value, which lives in storage of this origin only (4.4). Missing or unknown: `401`, `not_signed_in`.
- **JSON only.** A request with a body must have `Content-Type: application/json` (an optional `charset=utf-8` is allowed), except the backup import, which must be `application/octet-stream`. Both force a preflight across origins. `text/plain`, `application/x-www-form-urlencoded` and `multipart/form-data` (the types an HTML form can send without a preflight) are refused with `415`, code `bad_content_type`, before the body is read.
- **`GET` changes nothing**, anywhere in this API. Showing the 24 words is a `POST` for this reason too.
- **Local Network Access.** Browsers may also ask the person before a public page reaches loopback (Chrome's Local Network Access permission, `loopback-network`; Chrome LNA). Nothing here depends on it: a person can grant it, it does not apply between two loopback origins, and other browsers have different rules. The older Private Network Access preflights "were never enforced as a blocking requirement" (Chrome LNA) and are not used.

**Which wall applies to which caller.** Draft 1 said "four walls, each test removes one". That was stronger than the sources (review F22): several walls do not apply to some callers. The real table:

| Caller | `Host` check | `Origin` / fetch metadata | Content type | Session header | What stops it |
|---|---|---|---|---|---|
| A page on a public site, `GET` | Applies | `Sec-Fetch-Site: cross-site` refused; CORP blocks no-cors reads | Not applicable | Cannot send it without a refused preflight | Same-origin policy, CORP, the header |
| A page on a public site, unsafe method | Applies | Refused | Refused unless JSON, and JSON needs a refused preflight | As above | Each of the three |
| A page on another loopback port (same site) | Passes (its requests name this port) | `same-site` and its own origin refused | As above | As above; it cannot read the value (4.4) | `Origin`, fetch metadata, the header |
| A rebinding page | Refused | | | | `Host` |
| A process of another operating-system account | Not reached | | | | The same-user check (3.4), before any byte is read, where the system can tell; otherwise as the next row, with the passphrase as its barrier |
| A local process of the person's own account, not a browser | Passes (it writes any `Host`) | Passes (it writes any `Origin`, or none) | Passes | Needs the secret, which it cannot obtain from a browser any more | The session secret only. Not defended (5.7) |

### 5.4 Headers

**On every response**, static files, API answers and error answers (`404`, `405`, `421`, `403`, …) alike:

```
Cross-Origin-Resource-Policy: same-origin
X-Content-Type-Options: nosniff
Referrer-Policy: same-origin
```

and, on every response that is not one of the interface's pages:

```
Content-Security-Policy: default-src 'none'; frame-ancestors 'none'
```

CORP on static files also stops a cross-origin `<img>` or `<script>` from reading or fingerprinting them in browsers that send no fetch metadata (Fetch, "Cross-Origin-Resource-Policy").

**On the interface's pages** (`/`, `/index.html`), in addition:

```
Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self';
  img-src 'self'; font-src 'self'; connect-src 'self'; worker-src 'none'; manifest-src 'self';
  form-action 'none'; frame-ancestors 'none'; base-uri 'none';
  require-trusted-types-for 'script'; trusted-types 'none'
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
X-Frame-Options: DENY
Permissions-Policy: camera=(), microphone=(), geolocation=(), usb=(), serial=(), bluetooth=(), payment=(), clipboard-write=(self)
Cache-Control: no-store
```

- `Cache-Control: no-store` on the pages (draft 2 had `no-cache`; review N9), so that a page that showed the words is not kept for back and forward navigation in browsers that refuse such pages. Chrome may now keep a `no-store` page, but evicts it when a `fetch` from it returned `no-store`, which every API answer here does (Chrome bfcache no-store). The interface clears the words on `pagehide` regardless (12.7); neither is relied on alone.
- Draft 5 serves no worker script: the interface creates no worker (10.3, 4.4), and the policy says `worker-src 'none'`.

- `Referrer-Policy: same-origin` (draft 1 had `no-referrer`): no referrer leaves the origin, and same-origin requests keep their real `Origin` header (5.2).
- **No inline script and no inline style**, as the prototype already requires (`web/README.md`). No `unsafe-inline`, no `unsafe-eval`, no `data:` or `blob:` sources. QR codes are drawn as SVG elements built through the DOM. `worker-src 'none'`: no worker is created (10.3; draft 5, gap 8).
- **Trusted Types with no policy** makes `innerHTML` and similar sinks throw in browsers that support it. The prototype already inserts all text as text (`gz.util.h`). The interface must not depend on it.
- `camera=()` until QR scanning arrives (later reserved); turning it on is a change to this spec. **`clipboard-write=(self)`** (draft 5, gap 13; draft 4 had `clipboard-write=()`): the interface MAY offer one copy control, for an on-chain receiving address it got from `POST /api/v1/wallet/address` or `GET /api/v1/wallet`, and for nothing else in Slice 1; an invoice (1.0.0) is a further change to this spec. It MUST write with `navigator.clipboard.writeText` from that control's click handler only, MUST show the copied address in full beside the control so the person can compare it where they paste it, and MUST NOT offer a copy of the 24 words, any passphrase (the suggested one included, 12.9), a session token, a start token or a first-run code. Rationale: a Slice 1 host must receive coins, and an address typed by hand is easy to get wrong; selecting the text copies it anyway, so the control adds nothing the page could not already do. `clipboard-write` limits only Chromium's asynchronous Clipboard API (MDN Clipboard); Firefox and Safari need a click, which the rule asks for anyway. What keeps the words off the clipboard is unchanged: no copy control for anything secret, and the words marked `user-select: none` with their `copy` event cancelled (12.7). Errors: none; the program serves only the header.
- Every API response also: `Content-Type: application/json; charset=utf-8`, `Cache-Control: no-store`.
- **Static files** are compiled into the program. No file is read from disk at request time, so there is no path to traverse. Unknown paths answer `404`. A test build may serve from a folder (`--interface-dir`), refused in release builds.

### 5.5 No secrets in URLs or logs

| Rule | How it is enforced |
|---|---|
| Paths hold local identifiers only: local lobby and factory ids, payment and activity ids. None of them grants anything, and none is a rules fingerprint (7.3) | Review rule; a test checks that no path the interface requests holds 64 hex characters |
| A query string holds paging cursors, filters and sort orders only. A fragment holds nothing, except the first-run start token in the one address the program writes into its redirect file (4.3) | A query parameter named `token`, `code`, `phrase`, `words`, `seed`, `key`, `password`, `invoice`, `session` or `backup` is refused with `400`, code `secret_in_url`, and its value is not logged |
| The access log records time, method, the path **pattern** (`/api/v1/lobbies/{id}`), status, duration and session number | No headers, no bodies, no query values. A test searches every log written during a Slice 1 run for every secret the run made (23.3) |
| Error messages never quote the request | `message` is fixed text per code |
| The event stream carries topics and local identifiers only | Section 10 |
| Invitations hold an unlisted lobby's rules fingerprint, which is a capability (`messages.md` 6.1) | Fingerprints travel in bodies only (`fingerprint` fields), never in this API's URLs or events (review F16) |

### 5.6 Text written by other people

Hosts write lobby names, aliases, descriptions and notes; members may write display names. The API returns each such string as an object, never as a bare string:

```json
{ "text": "Tomato Garden, daily factory", "by": "host", "checked": false }
```

- `by` is `host`, `member`, `sender` (an invoice's note) or `you`. `checked` is always `false` for text: the program checks signatures, not meaning. The interface quotes it as text written by that party, never in the app's voice (critique, section 3).
- The program limits these strings to their protocol sizes, drops control characters other than newline, and drops every Unicode **format character** (general category Cf: the bidirectional embeddings, overrides and isolates, the directional marks, zero-width characters and the like), so a host alias cannot reorder the text or the numbers around it. Emoji joined by a zero-width joiner then show as separate pictures; that is accepted.
- The interface renders every `{ text, by }` inside an isolating element (`<bdi>`, or `unicode-bidi: isolate`), as text, and **never turns it into a link**.
- Host addresses (`host.address`) are not free text: the program validates them against the grammar of section 21 (a DNS name, an IPv4 or bracketed IPv6 literal, or an onion name, then `:` and a port) and drops a lobby or listing whose address does not match.

### 5.7 What this does not defend

| Not defended | Why |
|---|---|
| Another program running as the same user | It can read the token file, the key file and the journal directly. Operating-system accounts are the boundary |
| A browser extension with access to all sites | It runs inside the page. Users should not run such extensions with a wallet open |
| A page or a local process learning that Gazpacho is running | Refusals take time, and a `421` with no content, the answer of `GET /api/v1/version` and static files identify the program. Accepted: they show that Gazpacho runs, and which version, but no data of the person's |
| Another local web application the person visits, on another port | Same site to the browser, so `SameSite` would not stop it. It receives no Gazpacho credential (4.4), cannot read answers (CORP, same-origin policy) and cannot send the session header (5.3). It can see that the port answers, and, like any local process, deny sign-in (below) |
| **A program squatting the port** while Gazpacho is not running, serving a copy of the interface | Any user can bind a port above 1023 while it is free. The defences: the program says in its terminal when its port is taken (3.1); the words are typed into the interface only on two screens, the restore screen of a wallet that does not exist yet and the backup check right after the words were shown (12.7), and the interface says so on every screen that shows them ("Gazpacho asks for your words only when you restore, or right after showing them to you") |
| **Denial of sign-in and of connections by a local process** | Any local process of the person's own account, and of another account where the same-user check does not run (3.4), can send wrong passphrases continuously (raising the delay, 4.3) or wrong first-run codes, keep the per-second attempt slot busy, or hold the 32 connections open within their timeouts (3.1). Where the check runs, another account's connections are closed at accept, though they still take a connection slot for that moment. Accepted; the program says in its terminal that wrong passphrases arrive, and sign-in works again once the flood stops and the delay has passed |
| **A squatter's page asking for the passphrase** | A program squatting the port while Gazpacho is stopped is the same origin, so a browser's password manager fills the passphrase there as usual (review N4). The words defence (above) does not cover the passphrase. Against another account on a system with the same-user check, the squatter learns a passphrase it cannot use over the network, since its own account cannot connect to the real program; it could still try it against a copy of the files, which needs read access to the data folder. Against a program of the person's own account, nothing helps (first row). An optional sign-in phrase shown above the passphrase field is recorded for 1.0.0 (24.2 item 25) |
| **A squatter's service worker** (review L6) | A program squatting the port while Gazpacho is stopped serves its own pages without 5.4's `worker-src 'none'`. It can register a service worker for `http://127.0.0.1:<port>/`, which is a secure context, and the worker may keep answering after the real program is back. That would defeat the terminal warning above. **Not defended yet.** Test 23.6 item T14 checks whether each browser drops the registration when the real program answers the worker script's update check with `404` (it serves no worker script), and whether a `Clear-Site-Data: "storage"` on the first page answer after a start removes it. The defence is chosen from those results (24.2 item 43) |
| A shoulder-surfer reading the passphrase or a first-run code | The passphrase field is a password field; a code is one use and 10 minutes |
| An offline attack on a stolen, encrypted data folder | The passphrase's strength and the key derivation of `spec/storage-encryption.md` |
| A shoulder-surfer or screen recorder reading the 24 words while shown | The interface shows them only on request, with the passphrase typed for that request, with a warning to check that nobody watches and nothing records (12.7) |

**Other operating-system users on the same machine.** Where the same-user check runs (3.4; Linux in Slice 1, Windows in 1.0.0), their connections are refused before a byte is read: they get nothing, cannot deny sign-in, and cannot use a start token even if they saw one (test 23.2 items 31, 45). Where it does not run (macOS, and systems where the lookup is unavailable, which status reports), they get the passphrase page and nothing else without the passphrase, and cannot create or restore a wallet without the first-run token or code (test 23.2 item 37); the token reaches them on no command line (4.3).

---

## 6. Versioning

- Every call is under `/api/v1`. The `1` changes only for a change that breaks existing clients; then both versions are served for one release.
- `GET /api/v1/version` (**S1**; no session needed, no other data):

```json
{ "api": "1.0", "program": "0.1.0", "network": "signet", "run_id": "7c1e9a04" }
```

- `api` is `major.minor`. A minor step adds calls, fields, enumeration values or event topics. It never removes or renames them and never changes a field's meaning or unit.
- **Unknown values.** The interface is compiled into the same program, so in normal use the two always match. A client that meets an unknown enumeration value shows it as "unknown state" with a link to Activity, never as success, and never as one of the reassuring values (`fits`, `live`, `this_app`, `done`).
- **Unknown fields** in an answer are ignored by clients. **Unknown fields in a request** are refused (`400`, `unknown_field`, with `field`), so a client bug shows at once instead of being silently dropped.
- `run_id` changes at every program start. The interface reloads itself when it sees a new `run_id` with a different `program` version (an upgrade under it).

---

## 7. Conventions

### 7.1 Fields and units

From the prototype, extended.

| Suffix | Meaning |
|---|---|
| `_sat` | Whole satoshis |
| `_msat` | Millisatoshis. A value that can exceed 2^53 − 1 is sent as a **decimal string**; all other integers are JSON numbers |
| `_ppm` | Parts per million (the proportional Lightning fee: BOLT 7's `fee_proportional_millionths`) |
| `_sat_per_kvb` | On-chain fee rate in satoshis per 1,000 vbytes, as in `terms.md` (the owner's 0.1 sat/vB is `100`) |
| `_at` | Unix seconds. Calendar times derived from heights are estimates and are named `_at_estimate` |
| `_height` | Block height |
| `_blocks` | A length in blocks |
| `_ms`, `_s` | Durations |

- Names are `snake_case`. Enumerations are lowercase words with underscores.
- `null` means "not applicable now". A missing field in an answer is a client error to report, not a value.
- JSON numbers in requests must be integers within ±(2^53 − 1). Objects nested deeper than 16 levels, duplicate keys and invalid UTF-8 are refused (`bad_json`).

### 7.2 A date

Every date the interface shows comes as one shape, because every countdown must say what happens at zero (options map, "rules for any layout") and every factory date can say where it comes from (concept H, borrowed from C).

```json
{
  "kind": "start_leaving_by",
  "due_height": 334114,
  "blocks_left": 3677,
  "due_at_estimate": 1796640590,
  "at_zero": { "code": "starts_leaving_alone", "needs": ["app_running", "fee_coins"] },
  "source": "worked_out",
  "provenance": {
    "code": "leaf_timeout_less_burial_exit_margin",
    "inputs": { "end_height": 334180, "leaf_depth": 2, "burial": 3, "steps_missing": 5, "allowance": 6, "margins": 14 }
  },
  "state": "ok"
}
```

| Field | Values |
|---|---|
| `kind` | `open_app_by`, `unlock_by` (1.0.0: the last height at which an unlock still lets the node finish leaving, `spec/exit.md` 5.6; 4.7), `lobby_starts_by`, `ready_check_answer_by`, `signing_ends_by`, `funding_deadline`, `unfinished_deadline`, `move_window_opens`, `move_try`, `move_by`, `start_leaving_by`, `leave_step_due`, `factory_ends`, `payment_back_by`, `invoice_expires`, `listing_renew_by` (host), `host_fund_by` (host), `host_online_for_try` (host), `recover_step_due` (host, S1.5, INTERIM: the tip from which a step of the recovery can be accepted, 15.6), `claim_on_chain_by` (Slice 2: `go_on_chain_by(h)` of a released, unremoved incoming payment, `spec/exit.md` 4.4; 4.10 IL-6) |
| `at_zero.code` | What happens at zero: `nobody_answers_old_state`, `lobby_applies_start_rule`, `lobby_cancelled`, `round_abandoned`, `last_try_passes`, `next_date_takes_over`, `starts_leaving_alone`, `step_deadline_passes`, `factory_end_rule_applies`, `invoice_unpayable`, `listing_drops`, `lobby_cancelled_by_host_absence`, `recover_step_sent` (S1.5: the program sends the step if it is running unlocked) |
| `at_zero.needs` | What the outcome depends on: `app_running`, `fee_coins`, `host_answers`, `watcher` (later). Empty when nothing is needed |
| `source` | `signed_term` (the date follows from the host's signed terms) or `worked_out` (this program computed it) |
| `provenance.code` | `term_start_plus_life`, `term_window_before_end`, `leaf_timeout_less_burial_exit_margin` (`spec/exit.md` 4.4: the leaf's timeout H_leaf = E − 10·d, less the burial, the allowance for the missing steps and the margins; draft 3's `end_less_exit_less_margin`), `unlock_by_from_last_safe_confirm`, `revocation_window_less_margin`, `ack_height_plus_deadline`, `signing_budget_from_sent`, `invoice_expiry`, `payment_deadline` |
| `state` | `not_yet`, `ok`, `soon`, `urgent`, `passed` |

The example is signet's (`spec/exit.md` 4.3: B = 3, A = 6, M = 14): H_leaf = 334,180 − 10·2 = 334,160, and `leave_by` = 334,160 − (3 − 1) − 5·6 − 14 = 334,114, at tip 330,437.

`open_app_by` always includes a margin below the safe absence (critique H.3: "well within a day", never the whole window).

### 7.3 Identifiers

| Thing | Identifier | Example |
|---|---|---|
| Lobby | A **local opaque id**, `lob_` and 1 to 60 characters `[A-Za-z0-9_-]`, made by this program at first sight of the lobby. It is the `{id}` of every lobby path, the `lobby_id` of every field and event, and the `id` of the lobby object | `lob_7k2q` |
| Lobby rules fingerprint | `outer_digest`, 64 hex (`terms.md` section 6). Appears only in body fields named `fingerprint`, never in a path, a query string or an event. For an unlisted lobby it is a capability (`messages.md` 6.1) | `7f3a…c21e` |
| Factory | A local opaque id, `fac_…`, made when this program first saves the factory's round. The factory's object carries the fingerprint of the lobby it came from (`fingerprint`). One lobby makes at most one factory; a move goes to a new lobby with a new fingerprint | `fac_2d91` |
| Short fingerprint | First 4 and last 4 hex characters, for display. Never used to look anything up | `7f3a…c21e` |
| Seat (host view) | 16 hex, local to the host's program | |
| Host | `host_key`, 66 hex. Public, and the same for every lobby of that host | |
| Payment, invoice, activity entry, request id | Opaque, 1 to 64 characters `[A-Za-z0-9_-]`, local to this program | `pay_3`, `act_1182` |
| Transaction | txid, 64 hex. Public once broadcast | |

- Local ids of lobbies the member joined or hosts, and of every factory, are saved (7.5) and stay the same across restarts. A lobby that was only seen in a list gets its id for the run; after a restart it gets a new one when it is seen again, and an old id answers `404 not_found`.
- A local id never encodes the fingerprint (it is random), so a path or a log line reveals nothing about an unlisted lobby (review F16).

### 7.4 Requests that act

**`request_id`.** A call that sends something outward (join, ready, leave, open a lobby, start, cancel, pay, send coins, leave alone, move) takes a `request_id` chosen by the client, 16 to 64 characters `[A-Za-z0-9_-]` (the interface uses 128 random bits).

- **Bound to the request.** The program keys each id by itself and stores with it the method, the path (with its local ids filled in) and a **digest of the body**: SHA-256 of the body in the canonical form of **RFC 8785** (JSON Canonicalization Scheme; review N12): object members sorted by their names' UTF-16 code units, recursively; strings with only the control characters, `"` and `\` escaped, using `\b \t \n \f \r` where they apply and lowercase `\u00xx` otherwise, every other character as itself; numbers as ECMAScript writes them, which for this API's integers (7.1) is plain decimal; no white space. The `request_id` member is included. **The top-level `passphrase` member, where a call has one (4.8), is removed first** (a member of that name inside a nested object is not touched, and no call has one), so no digest of a passphrase is ever stored (a stored fast hash would be an offline oracle). The parser already refuses what RFC 8785 cannot encode (duplicate names, lone surrogates, numbers outside ±(2^53 − 1); 7.1). Every member name of this API is ASCII, for which ordering by UTF-16 code units is ordering by byte, so the program needs no UTF-16 sorting; only string **values** carry other characters, and they are written as themselves in UTF-8. Vector E15 of `tools/spec-vectors.py` (non-ASCII values, a `\u001f` control character, nested objects, the `passphrase` removed) gives the canonical bytes and the digest (review R10). The interface never needs to compute the digest. Request ids are unique across the whole API, not per path.
- **The same id, method, path and digest again** returns the first answer (status and body, with `"replayed": true` added) and does nothing new. A replay runs no key derivation (4.8).
- **A replay of a call that carries the passphrase** (review M4). The program MUST look the `request_id` up before it checks the body. A replay MAY therefore omit `passphrase`, since the digest already excludes it (above), and the interface need not keep the passphrase to retry after `node_busy`, `node_stopped` or a lost connection; it MUST NOT keep it. Such a replay MUST answer the saved status with the object's **current** state and `"replayed": true`, never the first answer's body, so that a signing gate that has closed since is not shown as open (14.3).
- **After a restart** only the answer's status and the acted-on object's local id were saved (7.5), not the body. A replay then answers the saved status with the object's **current** state and `"replayed": true` (review N12).
- **The same id with a different method, path or digest** answers `409`, code `request_id_reused`, with `params.first` naming the first call's method and path pattern, and does nothing. So a client bug that reuses an id for a second lobby can never be answered with the first lobby's result.
- **Saved across restarts.** For every outward call, the record of the id (7.5) is saved **in the same journal batch as the first save the action makes**, so it is durable before anything is sent (`DESIGN.md` section 4). A retry after a crash and restart then finds the id and answers from the saved status and the object's current state, or, if the outcome is still pending, with `202` and the current state of the object, `"replayed": true`. A call that failed before any save leaves no id; retrying it acts as a first call.
- **How long ids are kept:** until the object they act on has ended (lobby ended, payment settled or failed, factory ended) and 30 days have passed (**proposed**). After that the same id is a new call. Ids are small; compaction may drop them only under this rule.
  - **Deviation in Slice 1** (review of PR 75, M1). Ids of calls that name no object (pause, the signing setting, the node gate) are kept in a ring of the newest 32, not for 30 days. A replay of one that has left the ring acts as a new call, so each such call carries a version: `PUT /api/v1/pause` and `PUT /api/v1/signing` take `based_on_version`, and a stale resume or signing change answers `409 changed_elsewhere`. A pause never needs one: it only tightens, and a stale one is applied. The node gate's unlock (1.0.0) must get the same before it ships. Each lobby's ids are kept under the rule above, within a share of 64 per lobby (and 4 more for `leave` and a host's `cancel`); a call over its lobby's share answers `503 node_busy`.

**Review and preview ids** (1.0.0: `review_id`, `preview_id`; S1.5 for the recover preview, 15.6): made by a preview call, valid for 10 minutes (**proposed**), single-use, bound to the exact values the preview showed. Using one saves it as spent in the same batch as the action (7.5); a spent or expired id answers `409 review_expired` or `preview_expired`. The echo fields of 4.8 are compared with the values bound to the id.

**`based_on_version`.** A call that changes a stored object takes `based_on_version` (the object's `version` from the last read). If the object changed since, `409`, code `changed_elsewhere`. This protects against two browser tabs. Versions are saved with the object (7.5), so they survive a restart.

**Answers.** An action answers when the core has taken it and every save it asked for is confirmed (`DESIGN.md` section 4: save before send). It answers `202 Accepted` with the object's state when the outcome depends on other parties (`joining`, `starting`), and `200` when the outcome is already known. The final outcome arrives through the event stream.

**`view_pending`** (W12, review of #79). The body of an action's answer is the object it acted on, read from the program's view of the core. The core gives its result before that object reaches the view, in the same batch, so the program waits for it. If it has not come within 2 seconds, the answer is `503`, code `view_pending`, `params.request_id` the call's id: the action **was taken**, and a retry with the same `request_id` (and body) is answered from the replay table with the object as the view then holds it (`"replayed": true`). The program never answers `2xx` without the object.

### 7.5 What the program saves for this API

The API needs state that is not protocol bytes. Draft 1 left it without a home (review F11). It is saved **in the journal** (`journal.md`), under the journal's rules: one batch, all or nothing, confirmed before the answer and before anything it releases. It belongs to an area of its own, **0x000d (Local API)**, separate from the lobby, round and funding areas. Each row's **record type number** is in the table below and in `journal.md` 9.1, which assigns them (cross-spec review D13); every one is even, so a program that cannot interpret one refuses to start rather than skip it. The TLV field numbers inside each record are fixed with the engine's code tables (`journal.md` open point 3; Slice 1 input W3 now covers only those).

| What | Record type |
|---|---|
| Setup state | `0x000d0002` `setup_state` |
| Words checked | `0x000d0004` `words_checked` |
| Words-check attempts | `0x000d0006` `words_check_attempts` |
| Conditions | `0x000d0008` `conditions` |
| Conditions copied at joining (reserved, not written in S1) | `0x000d000a` `conditions_copy` |
| Pause | `0x000d000c` `pause` |
| Local ids | `0x000d000e` `local_ids` |
| Known hosts | `0x000d0010` `known_host` |
| Activity entries | `0x000d0012` `activity_entry` |
| Request ids | `0x000d0014` `request_id` |
| Set-aside funds (reserved, not written in S1) | `0x000d0016` `set_aside` |
| Sign-out setting (1.0.0) | `0x000d0018` `sign_out_setting` |
| Settings (1.0.0) | `0x000d001a` `settings` |
| Review and preview ids spent (1.0.0) | `0x000d001c` `review_id_spent` |
| Host-node setting (1.0.0) | `0x000d001e` `host_node` |
| User-added chain servers (1.0.0) | `0x000d0020` `chain_server_added` |
| Signing setting (draft 5) | `0x000d0024` `signing_setting` |
| While-closed reports (1.0.0) | `0x000d0022` `while_closed_report` | Nothing here is a key: the 24 words and the seed stay in the key file (`journal.md` section 10).

| What | Contents | Saved with, and before | Release |
|---|---|---|---|
| **Setup state** | `created_not_finished` or `ready`; the preset and the finding choice of `finish-setup` | Before `create` and `finish-setup` answer | S1 |
| **Words checked** | `checked_at`, or none | Before `phrase/check` answers `ok: true` | S1 |
| **Words-check attempts** | The time of each check made in the last 24 hours (12.3) | Before `check` compares the words, once the passphrase has opened them, so a restart never resets the limit | S1 |
| **Conditions** | The member's full conditions, `preset`, `version` | Before `PUT /conditions` answers; in the same batch as any `leave` it causes | S1 |
| **Conditions copied at joining** | For each joined lobby: the conditions, their `version` and `compare_with`, as they were at joining. **Reserved, not written in S1**: the copy is `slot_opened` field 20 (and 24, the version), in the slot's first batch, before `joined` | **In the same batch as the lobby's `joined` record** (`journal.md` section 9). The fit check at the ready check and at signing uses this copy, never today's conditions (13.2; test 23.1 item 2) | S1 |
| **Pause** | `on` or `off`, `since_at`, and the lobbies a pause is held for (`held_for_signing`; several since draft 5) | Before `PUT /pause` answers, and before any `leave` or `round_abort` the pause sends. A locked program cannot read it, and joins and signs nothing anyway (4.7); **at unlock**, a saved `on` is applied **before the node connects to any host** (4.7, step 7), so a restart never resumes joining or signing (11.3) | S1 |
| **Local ids** | For each lobby joined or hosted and each factory: local id, fingerprint | With the lobby's first record (`terms_received` or `lobby_opened`), and with the factory's first round record | S1 |
| **Known hosts** | Key, address, source (`built_in`, `added`, `invitation`), `added_at` | Before `discovery/query` answers, when the query adds a host | S1 |
| **Activity entries** | Id, time, kind, who decided, rule, params, and the **saved copy** (terms object, fit check, conditions as copied), never changed afterwards (section 19) | In the same batch as the record of the event it describes, where there is one (for a refusal, with the round's `round_ended` or the lobby's `leave`); otherwise alone, before the event is shown | S1 |
| **Request ids** | `request_id`, method, path, body digest, answer status, the local id of the object it acted on (for `POST /api/v1/lobbies/ready`, of every lobby listed, 14.2), `created_at` | In the same batch as the action's first save (7.4) | S1 |
| **Set-aside funds** | For each hosted lobby: the amount set aside and the echoed `confirm_funding_sat`. **Reserved, not written in S1**: the amount follows from the terms in `lobby_opened` (the funding engine's `gz_fund_set_aside_sat`); a release that changes how it is computed saves it here first | Before `POST /host/lobbies` answers; replaced by `funding_plan` when the attempt starts | 1.0.0 |
| **Signing setting** | `member_signing` and `host_funding` (14.3), with their `version`. Never a gate or a scoped secret: those live in memory only and close at every start (composite 12.2) | Before `PUT /api/v1/signing` answers | S1 |
| **Sign-out setting** | `sign_out_after_idle_s` (idle signs the browser out, 4.7; draft 4 called it `lock_after_idle_s`) | Before the settings call answers (1.0.0; Slice 1 uses the fixed default and saves nothing) | 1.0.0 |
| **Lock setting** (2026-12-11) | `wallet_lock_after_idle_s` (4.10 IL-2), in the `settings` record (`journal.md` 9.1, `0x000d001a`); its field number is taken at the build by the numbers rule | Before the `PATCH` answers. Absent: 900 | Slice 2 (B0-4) |
| **Settings** | Every field of section 20 that is not computed | Before the `PATCH` answers | 1.0.0 |
| **Review and preview ids spent** | Id, spent or expired | In the same batch as the action that uses it | 1.0.0; S1.5 for the recover preview (15.6) |
| **Host-node setting** | Kind, address, the two file paths, the pinned certificate digest (15.5) | Before `PUT /host/node` answers | 1.0.0 |
| **User-added chain servers** | Address, protocol, `added_at`; their operator is always "you" (20.3) | Before the call answers | 1.0.0 |
| **While-closed reports** | Id, heights checked, findings, `seen` | When the program starts after being closed | 1.0.0 |

Not saved: sessions, codes, start tokens, the socket token (4.2), the passphrase and the storage key, paging cursors (9), event sequence numbers (10). They end with the run. The attempts file, the watch-and-exit bundle and the penalty file are storage's (storage 12.3, 8.7), not journal records of this API; at unlock the watcher's log becomes activity entries only for what the chain confirms (4.7, step 5).

---

## 8. Errors

A failed call answers a non-2xx status with:

```json
{ "code": "conditions_not_met", "message": "This lobby does not fit your conditions.", "field": null, "params": { "failures": [ { "condition": "max_joining_fee_sat", "yours": 2000, "offered": 5000 } ] } }
```

- `code` is stable and listed. The interface chooses the words from `code` and `params`. `message` is fixed English for logs and for clients without their own wording.
- `field` names the request field at fault, as a JSON pointer (`/conditions/min_members`), or is `null`.
- `params` holds the numbers. A refusal always carries both numbers (the member's limit and the offered value).

### 8.1 General codes

| HTTP | Code | When |
|---|---|---|
| 400 | `bad_json` | Not valid JSON, duplicate keys, too deep, number out of range |
| 400 | `bad_value` | A field's value is outside its rules (`field` set) |
| 400 | `unknown_field` | A request field this version does not know |
| 400 | `missing_field` | |
| 400 | `secret_in_url` | Section 5.5 |
| 400 | `two_credentials`, `bearer_not_on_tcp`, `no_upgrade` | Sections 4.6, 3.1 |
| 401 | `not_signed_in` | No session header or token, or an unknown one. `params.ended`: `{ "reason", "at" }` when the token ended during this run, else `null` (10.2; draft 5, gap 11) |
| 401 | `wrong_passphrase` | Section 4.3. `params.retry_after_s` (at least 1) and `params.wrong_in_row` (draft 5, gap 12) |
| 423 | `wallet_locked` | The wallet is locked (4.7). `params.ended` as for `not_signed_in` when the request carried a token that ended in this run. While the wallet is locked this code wins over `401 not_signed_in` (review L7) |
| 403 | `other_user` | The connection belongs to another operating-system account (3.4). Fixed text; the connection is closed |
| 403 | `not_setup_call` | A setup session called something outside the first-run calls (4.3) |
| 403 | `not_files_behind_call` | A `files_behind` session called something outside its calls (4.7) |
| 409 | `files_behind` | On the local socket, `POST /api/v1/wallet/unlock` found the files older than the wallet's last saved state (4.7); `params.cause`: `behind`, `possibly_old` |
| 409 | `not_files_behind` | `start-as-restore` while the wallet is not `files_behind` (4.5) |
| 409 | `deadline_pending` | Once Q11 exists: a lock while a deadline-bound action is pending, without its second confirmation; nothing changed (4.10 IL-7) |
| 409 | `deadline_pending_unwatched` | A lock while a deadline-bound action is pending, before Q11 exists or with no watcher; refused whatever it confirms (4.10 IL-7, IL-D7, IL-D14) |
| 503 | `passphrase_not_checked` | The key derivation failed (the helper crashed or ran out of memory, storage 8.4). Not counted as a wrong passphrase; try again |
| 409 | `something_to_take_out` | "Maximum privacy" without `confirm_leave_by_height` while a factory has something to take out (20.2; `spec/exit.md` W5) |
| 409 | `token_used` | The start token was already presented (4.3); `params.used_at` |
| 409 | `hosting_lobby_open` | Lock refused while this program hosts an Open lobby (4.7); `params.lobby_ids`, every such lobby |
| 409 | `not_when_unlocked` | `POST /api/v1/signing/unlock` or `POST /api/v1/signing/lock` while `member_signing` is not `when_unlocked` (14.3; 1.0.0) |
| 400 | `weak_passphrase`, `passphrases_differ` | Storage 4.1's rules; `params.reason`: `too_short` (with `params.length` and `params.minimum`), `too_long`, `too_common`, `names_the_wallet`, `uses_the_words` |
| 403 | `forbidden_origin` | Section 5 |
| 403 | `fresh_sign_in_needed` | Section 4.8 |
| 409 | `confirm_mismatch` | An echo field (4.8) differs from what the program would do; `params` holds both values |
| 409 | `request_id_reused` | Section 7.4 |
| 409 | `review_expired`, `preview_expired` | Section 7.4 |
| 429 | `too_many_streams` | Section 10.3. The interface follows the events other tabs relay, and tries again only to take over (10.3) |
| 404 | `not_found` | Unknown path or identifier |
| 405 | `method_not_allowed`, `no_cors` | |
| 409 | `changed_elsewhere` | `based_on_version` is old |
| 409 | `paused` | The action would join or sign something new while paused |
| 409 | `signing_now` | Conditions, pause or the network cannot change during the seconds of signing |
| 409 | `chain_in_doubt` | The chain servers disagree, or fewer than two answer; the action needs a trusted chain view |
| 409 | `no_wallet`, `wallet_restoring` | The wallet does not exist yet, or is waiting for current data after a restore |
| 409 | `coins_unknown` | A host's open or start: the program cannot yet tell what coins the wallet holds, because its coin list is still being read or reading it keeps failing (`status.coins`, 11.2), or because no chain tip stands yet (a start waiting for a source, 20.3.1). Not a locked wallet (`no_wallet`) and not too few coins (`funds_short`). `params`: the coin list's `state`, `reason`, `params` and `attempts` |
| 411, 413, 415, 421, 431 | `length_required`, `too_large`, `bad_content_type`, `bad_host`, `headers_too_large` | Sections 3, 5 |
| 429 | `rate_limited` | `params.retry_after_s` |
| 501 | `not_in_this_release` | `params.release`: `1.1.0` (the wire label of Later-1.0, section 2; not a release) or `later` |
| 503 | `node_stopped` | The core stopped after a storage failure or a refused step, and is being rebuilt from storage (`DESIGN.md` section 4), or an unlock found the journal corrupt or storage failing (4.7, step 3; the wallet stays locked). `params.reason`: `storage_failed`, `storage_full`, `journal_corrupt`, `rebuilding`, `version_mismatch` (the journal was written by another version of Gazpacho: this version changed nothing in it, the version used before opens it, no restore is offered, and only the locked watcher runs meanwhile; `journal.md` 5 step 7, 2026-12-18); `stopping` while the program shuts down (contract-v2 section 4) |
| 503 | `node_busy` | An acting call had no outcome within 30 s: its save is not confirmed yet, and the command may still be alive. Retry with the same `request_id` (7.4): a retry while the first is pending is held for the same outcome (contract-v2 section 11) |
| 500 | `internal` | A bug. The log has a reference number; `params.ref` gives it |

Call-specific codes are listed with each call.

---

## 9. Pagination

Long lists (lobbies, activity, payments, on-chain transactions, auto-join history, host join requests, logs) are paged by cursor.

- Request: `?limit=50&cursor=<opaque>`. `limit` 1 to 200, default 50.
- Answer: `{ "items": [ … ], "next_cursor": "…" | null, "as_of": { "height": 330437, "at": 1794434400 } }`.
- Newest first unless the call says otherwise.
- A cursor names the last item returned, not a position, so items added meanwhile do not shift a page. A cursor stays valid for the program run; after a restart, `400`, code `cursor_expired`, and the client starts again.
- Filters and sort orders are query parameters listed with each call; a cursor is valid only with the same filters.

---

## 10. The event stream

### 10.1 A server-sent event stream, read with `fetch()`

`GET /api/v1/events` (**S1**) answers a stream in the server-sent events format (`text/event-stream`). The interface reads it with `fetch()` and the response body's `ReadableStream`, sending `X-Gazpacho-Session` like every other call. It does **not** use `EventSource`: `EventSource` cannot send request headers other than its own (its options hold only `withCredentials`; HTML SSE), so it could only be authenticated by a cookie or a secret in the URL, and both are refused here (4.4, 5.5).

| | This stream | WebSocket |
|---|---|---|
| Direction needed | Program to interface only. Every action is an ordinary request | Two-way; the second direction is unused |
| Security | An ordinary `GET` under every rule of section 5: session header, `Host`, `Origin`, fetch metadata | Not covered by the same-origin policy: any page can open one and must be refused by a separate `Origin` check (cross-site WebSocket hijacking) |
| Code in the C program | A response that stays open and writes lines | An upgrade handshake, frame parser, masking, ping and close: more parsing of untrusted input in C |
| Reconnects | Written in the interface, with the `Last-Event-ID` request header set by the interface; no automatic reconnect that could loop | Written by hand |
| Cost | One HTTP/1.1 connection per tab that holds a stream, at most two per session (10.3) | One connection |

WebSocket is not offered (3.1 refuses upgrades).

### 10.2 What an event says

As in the prototype: an event says **which area changed**, never the new content. The interface then asks for what it shows. One source of truth, and a missed event is harmless.

```
id: 7c1e9a04-1532
event: change
data: {"topic":"lobby","id":"lob_7k2q","seq":1532}

```

`id` is always a local id (7.3), never a rules fingerprint.

| Topic | `id` | Something changed in |
|---|---|---|
| `status` | | `GET /status`: the strip, attention, money |
| `session` | | This session was locked, revoked or ended; the event carries `reason` (below). The stream closes after it |
| `chain` | | The chain tip or the state of the chain servers |
| `lobby` | lobby | A lobby: members, readiness, stage, terms version, the member's own seat or round |
| `host_lobby` | lobby | A lobby this program hosts |
| `conditions` | | Conditions, presets, fit summary, automatic joining |
| `factory` | factory | A factory: state, funding, dates, exit, move |
| `payments` | | Payments or invoices |
| `wallet` | | On-chain coins and transactions, and wallet setup or restore progress |
| `activity` | | A new activity entry |
| `discovery` | query | The lobby list, the host list, or the state of a discovery query (21) |
| `settings` | | Any settings scope, backup times, server checks |
| `diagnostics` | | Diagnostic mode turned on or off, its writer's state, an export ready (20.5; 2026-12-08) |
| `exit_payout` | factory | An alert on a solo-tree payout of this factory: a hold began (`exit_payout_held`), the holder's pin rose above the amount the person confirmed, the hold ended (`exit_payout_hold_resolved`), or the person is asked (`exit_payout_ask`); `spec/exit.md` 6.4a step 3. Sent once per such event, never for a conflict one server alone reports (D-solo4-3), nor for the host's commitment the wallet lets confirm. 2026-12-20, [TENTATIVE, owner to confirm] |
| `hosting` | | Hosting overview, ladder, earnings, setup |
| `reset` | | Everything: draw again from nothing (after a restore, after the core was rebuilt from storage, or when the client is too far behind) |

**Why a session ended** (draft 5, gap 11). The `session` event alone carries one field more, `reason`, because after it the tab can ask nothing under that session:

```
event: change
data: {"topic":"session","seq":1540,"reason":"idle"}
```

`reason`: `signed_out` (`DELETE /session`, from this tab or another of the session), `revoked` (`revoke-all`), `idle` (4.7), `locked` (the wallet was locked), `idle_lock` (the wallet locked itself after N minutes without use, 4.10), `idle_lock_waiting` (the idle lock is due but held, and the sessions end while it waits, 4.10 IL-5), `words_check_failed` (12.3), `replaced` (a ninth sign-in ended the session unused longest, D19), `stopping` (the program is shutting down).
- The program MUST send the event, with `reason`, before it closes the stream.
- The program MUST keep, for the rest of the run, the SHA-256 of each ended session token with its `reason` and time (the last 64 at most; never the token). A request presenting such a token answers `401 not_signed_in` with `params.ended = { "reason", "at" }` (`423 wallet_locked` with the same `params.ended` while the wallet is locked, 8.1), and `GET /api/v1/session` with it answers `signed_in: false` and the same `ended`. A token unknown to this run (after a restart, or never valid) gets `ended: null`.
- A failed words check answers `{ "ok": false, "session_ended": true }` (12.3).
- The interface MUST word the sign-in screen by `reason` where it has one ("Signed out after 15 minutes without use", "Locked after 15 minutes without use" for `idle_lock`, "Gazpacho has not locked itself yet, because something of yours needs it unlocked. Sign in to see what" for `idle_lock_waiting`, "Signed out everywhere", "The backup check did not match, so you were signed out") and say only "This session ended" when it has none.
- Rationale: a reason is not a secret and the person can act only on what they understand. The digest of a dead 256-bit token reveals nothing and lets no one in.
- Example:

```
GET /api/v1/status                (X-Gazpacho-Session: <a token ended by idle>)
401 { "code": "not_signed_in", "message": "Not signed in.", "field": null, "params": { "ended": { "reason": "idle", "at": 1794435300 } } }
```

A request the interface makes **because an event arrived** never carries `X-Gazpacho-User` (4.7), so events never keep a session awake.

### 10.3 Order, reconnects, limits

- `seq` rises by one for every event in a run. The event `id` is `<run_id>-<seq>`.
- The program keeps the last 256 events. On reconnect with `Last-Event-ID`: if the run is the same and the events are still held, it replays them; otherwise it sends one `reset`.
- A comment line (`: keep-alive`) every 15 s, so a dead connection is noticed.
- Events of one topic and id are merged: at most one per 250 ms, the latest wins (a busy lobby changes counts many times a second).
- **A stream per tab, relayed beyond the cap** (draft 5, gap 8). Draft 4's shared worker cannot be created under 5.4's policy (4.4, "No worker"). This is the interface of PR 47, tested by `tests/web/tabs.spec.mjs` with three tabs, one closed and two crashed.
  - The interface MUST open the stream from each tab that holds a session, with `fetch()` (10.1).
  - A tab whose stream is open MUST, while `handover` is `true`, send `leader` on the channel of 4.4 when the stream opens, relay each event as `event` (`topic`, `id`, `seq`, nothing else) and each keep-alive comment as `tick`, and send `leader_gone` when it closes the stream, on `pagehide` (aborting the stream first), and when the stream fails and it starts reconnecting.
  - A tab answered `429 too_many_streams` MUST NOT reconnect on the usual schedule. It MUST follow the relayed `event` messages as if they were its own and show "following the app"; it MUST try to open its own stream (take over) when it receives `leader_gone`, or when 30 s pass with no relayed `event`, `tick` or `leader` (a tab that died without `pagehide`). A take-over answered `429` again is tried after 2 s, doubling up to 60 s, and only while one of those two conditions holds.
  - **Not following, said** (review M5). A tab whose take-over was answered `429`, with nothing relayed since, MUST show that live updates have stopped ("Not following the app: what you see may be old"), not "following". While it is in that state and `status.lobbies` is not empty, it SHOULD read `GET /api/v1/status` every 5 s (without `X-Gazpacho-User`, 4.7) until a stream or a relay returns. This covers two background tabs that the browser froze without `pagehide` while they still hold the session's two streams: without the rule, the visible tab would miss a ready check.
  - While `handover` is `false` (the tunnel port set, 3.3), tabs MUST NOT listen to or send on the channel. Each holds its own stream for its own session; a tab over the cap shows "Too many windows are following this app" and does not retry by itself.
  - There is no election: the program's caps (below) bound the streams, so two tabs of one session may both hold one.
  - The program's side is unchanged: the caps below, `429` before any event, nothing closed to make room.
  - Rationale: browsers allow about six HTTP/1.1 connections per host (the HTML SSE note), and with at most two streams per session four remain for the calls; the relay gives every further tab live updates without another connection. A tab gone without `pagehide` (a crash) stops sending `tick`, which the 30 s take-over catches; 30 s is twice the keep-alive interval.
  - Errors: `429 too_many_streams` (8.1).
  - Example, a third tab of one session:

```
GET /api/v1/events                (X-Gazpacho-Session: …)
429 { "code": "too_many_streams", "message": "Too many streams.", "field": null, "params": {} }
channel: { "type": "event", "topic": "lobby", "id": "lob_7k2q", "seq": 1533 }    relayed by another tab
channel: { "type": "tick", "tab": "9f2c41d0" }
channel: { "type": "leader_gone", "tab": "9f2c41d0" }                           that tab closed
GET /api/v1/events                (Last-Event-ID: 7c1e9a04-1533)
200 text/event-stream
```
- **Caps:** at most 2 streams per session and 8 in all. A stream over the cap is answered `429`, code `too_many_streams`, before any event; the interface follows the events another tab relays, and otherwise (no hand-over, or nothing relayed) shows "Too many windows are following this app" (above). Nothing is closed to make room, so no two streams can push each other out in a loop (review F10).
- **Reconnects** by the interface: after a network error or the end of the stream, again after 2 s, then 4, 8, up to 60 s; never after a `4xx` answer; after `401` it shows the sign-in field.
- Signing never waits for a slow stream. A stream whose unsent data passes 64 KiB is closed; its reconnect gets `reset`.

---

## 11. Status and the always-present strip

### 11.1 `GET /api/v1/status` (S1)

One call gives everything that is on every screen: the strip, the attention list, "my money" and the network marker. The interface calls it at start and on every `status` event (without `X-Gazpacho-User`, 4.7).

```json
{
  "version": 412,
  "network": { "id": "signet", "test_coins": true },
  "wallet": "ready",
  "pause": { "state": "off", "since_at": null, "lobby_ids": [] },
  "lock": null,
  "interface": { "peer_check": "same_user_only", "memory_locked": true },
  "diagnostics": { "on": true, "source": "build_default", "until": null, "state": "writing" },
  "doing": { "code": "in_lobby_waiting", "lobby_id": "lob_7k2q", "role": "joined", "params": { "ready": 38, "target": 50, "minimum": 30 }, "since_at": 1794434000 },
  "lobbies": [ { "lobby_id": "lob_7k2q", "role": "joined", "stage": "open", "code": "in_lobby_waiting", "since_at": 1794434000 }, { "lobby_id": "lob_4c08", "role": "hosted", "stage": "open", "code": null, "since_at": 1794431000 } ],
  "connection": {
    "chain": { "state": "agree", "height": 330437, "servers_agreeing": 2, "operators": 2, "since_at": 1794431000 },
    "host_links": [ { "host_key": "02…", "state": "connected", "last_heard_at": 1794434390 } ],
    "offline_by_choice": false
  },
  "watching": {
    "state": "this_app",
    "health": "up_to_date",
    "last_check_height": 330437,
    "last_check_at": 1794434280,
    "safe_absence_blocks": 2016,
    "open_by": { "...": "a date (7.2), kind open_app_by" },
    "unlock_by": { "...": "a date (7.2), kind unlock_by, or null" },
    "factories_watched": 1
  },
  "next_date": { "...": "a date (7.2)" },
  "auto_join": { "state": "off" },
  "hosting": null,
  "coins": null,
  "money": {
    "can_send_sat": 182400,
    "can_receive_sat": 317600,
    "take_out_alone": { "amount_sat_estimate": 181200, "fee_sat_estimate": 1200, "blocks": 864, "needs": ["app_running", "fee_coins"] },
    "on_chain_free_sat": 48000,
    "set_aside_sat": 0,
    "inside_factories_sat": 182400,
    "forming_sat": 0,
    "hosted_factories_sat": 0,
    "covered_sat": null,
    "as_of_height": 330437,
    "chain_view": "trusted"
  },
  "attention": [ ],
  "while_closed": null
}
```

The example shows a 1.0.0 member with a live channel. **In Slice 1**, which has no channels: `can_send_sat` and `can_receive_sat` are `0`, `take_out_alone` is `null`, `inside_factories_sat` is `0` for a member (members bring no coins in 1.0.0), and `while_closed` is `null` (11.5 is 1.0.0).

- `lock`: `null`, or `{ "state": "held_for_signing", "lobby_ids", "since_at" }` while a lock waits for rounds to end (every lobby whose round holds it, 14.4), or (1.0.0) `{ "state": "held_for_payment", "since_at" }` while it waits for an incoming payment whose secret was released (4.7). While the wallet is locked or `files_behind`, status has the locked shape of 4.7 instead of this one.
- `doing.role` (draft 5, gap 1): `joined` or `hosted` when `doing.lobby_id` is not `null`, else `null`. The interface reads `GET /lobbies/{id}` or `GET /host/lobbies/{id}` by it and never tries both.
- `lobbies` (draft 5, gap 1; **S1**): every lobby where this member has a seat that has not ended, every standby place (1.0.0), and every hosted lobby that has not ended. Each entry: `lobby_id`, `role`, `stage` (14.1), `since_at`, and `code`, the value `doing.code` would take if this lobby were the only one, among the lobby values only (`signing`, `signing_unfinished`, `awaiting_funding`, `ready_check`, `in_lobby_not_ready`, `in_lobby_not_counted`, `in_lobby_waiting`, `standing_by`, and the sticky outcome codes while they show), or `null` when none applies (a hosted Open lobby with nothing to do). Ordered as `doing.code`'s priority, then by the earliest date due, then oldest `since_at`. When a lobby value wins `doing`, `doing` names the first entry. Never `null`: an empty list is `[]`. The program MUST send a `status` event whenever an entry is added, removed or changes `code`.
- `watching.unlock_by`: the date the lock warning names and the lock echoes (4.7): `spec/exit.md` 5.6's `unlock_by` where something is to take out (1.0.0); otherwise `null`, and then the lock needs no `confirm_unlock_by_height` (cross-spec review D4). Always `null` in Slice 1.
- `interface.peer_check`: `same_user_only` or `unavailable` (3.4). `interface.memory_locked`: `false` when the system refused to keep keys out of swap (storage 8.3); the interface then shows storage 14's "Weak memory protection" line.

### 11.2 The strip's parts and their values

**`wallet`**

| Value | Meaning |
|---|---|
| `none` | No wallet yet: first run |
| `created_not_finished` | Keys made; setup not finished |
| `ready` | |
| `locked` | The wallet exists and its storage key is not in memory (after a start, or locked by the person). In 1.0.0 the watcher may be watching, publishing tree paths and answering old states from already-signed transactions; it never finishes an exit, and nothing new is signed, joined, paid or answered until the passphrase is typed (4.7). Slice 1 has no watcher |
| `files_behind` | An unlock found the files older than the wallet's last saved state, or possibly old (storage 6.3 step 4; `params.cause`). The keys are dropped again; nothing is started until the person starts the files as a restore or puts the newer files back (4.7). Never "your wallet is fine" |
| `restoring` | Restored; waiting for the host or the chain to show current data. Balances are not confirmed and nothing can be paid or received |
| `node_stopped` | The core stopped (storage failure, refused step, corrupt journal) and is being rebuilt, or cannot start. `doing` says which |

**`pause.state`**

| Value | Meaning |
|---|---|
| `off` | |
| `on` | Signs nothing new and joins nothing until resumed. It left the lobbies where it had sent nothing in a round (11.3). Dates still apply and watching goes on |
| `held_for_signing` | The person pressed Pause while this member's partial signatures were out in rounds that had not ended. It takes effect when the last of those rounds ends. `lobby_ids` names them (several lobbies, 14.4) |

**The chain view, normatively.** Every other part of the status follows from `connection.chain.state` by this table, and by nothing else. The values are mutually exclusive: exactly one holds at any time.

| `connection.chain.state` | Meaning | `money.chain_view` | `watching.state` (when something needs watching) | Signing, and treating anything as newly confirmed | `doing.code` it can give |
|---|---|---|---|---|---|
| `agree` | At least two servers of two different operators, at least one of them from the built-in list (20.3), agree on the tip and none of those is behind | `trusted` | `this_app` | Allowed | — |
| `lagging` | As `agree`, and some other server is behind by `params.blocks`. Only reported while two agreeing servers of two operators remain; otherwise the state is `one_source` | `trusted` | `this_app` | Allowed | — |
| `catching_up` | Servers are still loading after a start or a reconnect; the app has not yet compared two tips | `in_doubt` | `nobody_chain_in_doubt` | Not allowed | `chain_in_doubt` |
| `one_source` | Only one server, or only one operator, answers at the tip. The app cannot compare | `in_doubt` | `nobody_chain_in_doubt` | Not allowed | `chain_in_doubt` |
| `disagree` | Servers report different chains. `since_at` | `in_doubt` | `nobody_chain_in_doubt` | Not allowed | `chain_in_doubt` |
| `unreachable` | No server answers | `in_doubt` | `nobody_chain_in_doubt` | Not allowed | `chain_in_doubt` |
| `offline_by_choice` | The person chose to go offline (Settings, Watching; 1.0.0) | `in_doubt` | `nobody_offline`, which wins over `nobody_chain_in_doubt` | Not allowed | `chain_in_doubt` |

`watching.state` is `nothing_to_watch` only when this program has no factory in any state other than `ended` and `dead`, no hosted factory, and no unresolved round, an abandoned creation counted as unresolved while `still_watched` is true (16.1). Then it is `nothing_to_watch` whatever the chain state, because nothing needs watching; `money.chain_view` still follows the table.

**`watching.factories_incomplete`** (2026-12-26, job fact256; unlocked shape only, same visibility as `factories_watched`): present, and `true`, only while the program's list of factories is incomplete (16.1 "No factory dropped in silence"): memory gave a factory's record no place, a factory's record does not read, or more factories are watched than the watched listing shows. In the first two cases `factories_watched` may be short, and `watching.state` is never `nothing_to_watch`: the factory that is not held may be live. In the third every factory is held and `factories_watched` counts them all. The engines do not read this list, so what they watch is not changed by it; only what the person is told. The interface says the cause in plain words (`GET /factories` carries it), and asks for a restart only where a restart helps (no memory). Absent in every other case.

**`watching.factories_watched`** counts a factory until its watch ends (16.1 "When a factory stops being watched"): the node holds no watch duty for it, and its `exit_ended` is saved with a value that ends a watch or its funding state is past (`dead`, or `abandoned` without `still_watched`). It goes down then. While the node holds a duty for a factory this list does not have, or cannot name every duty it holds, `watching.state` is never `nothing_to_watch`.

**`watching.state` precedence, first match wins:** `nobody_locked`; `nobody_restoring`; `nothing_to_watch`; `nobody_offline`; then, while locked, `watcher_locked` (with `reason = chain_in_doubt` where the chain table gives `nobody_chain_in_doubt`: the watcher still acts on its clock-advanced estimate, cross-spec review D6); while unlocked, `nobody_chain_in_doubt` (the chain table), then `this_app`. While locked, "this program has no factory …" is judged from the bundle (4.7), since the journal cannot be read.

**`doing.code`**: what the app is doing and why. **Exactly one value; when several hold, the first in this table wins.** The order is normative (review F7): every value that means money or signatures are at risk, or that the person must keep the app open, comes before `paused`, so a pause never hides it. The others still appear where they belong (attention list, lobby, factory).

| Priority | Value | Meaning | Reachable in |
|---|---|---|---|
| 1 | `node_stopped` | See `wallet`; `params.reason` as in 8.1 | S1 |
| 1a | `files_behind` | See `wallet`; `params.cause`. Shown on the locked page with the headline `files_behind` (4.7) | S1 |
| 1b | `wallet_locked` | The wallet is locked: nothing new is signed, joined, paid or answered until the passphrase is typed, and no exit is finished. `params.watcher` says what the watcher does (`watching`, `publishing_tree_steps`, `waiting_for_unlock`, `host_closed`, `answering_old_state`, `paying_fee`, `off`; 4.7), `watching.state` whether anything is watched and `watching.headline` what to say. Shown on the locked page, whose status has only the locked shape | S1 |
| 2 | `no_wallet` | First run | S1 |
| 3 | `restoring` | Waiting for current data after a restore | S1 |
| 4 | `answering_old_state` | An old state was published and the app sent the answer; it is not confirmed yet | 1.0.0 |
| 5 | `signing` | Keep the app open; seconds. `params.of`, `params.done` (signatures). Also shown while `pause.state` is `held_for_signing` | S1 |
| 6 | `moving` | A move try is being signed | 1.0.0 |
| 7 | `signing_unfinished` | The app sent its signatures and no result came back. It treats both outcomes as possible and keeps watching until settled. `params.purpose`: `start` or `move`; `params.cancel_received` if the host sent `cancel` (14.1) | S1 (start) |
| 8 | `move_unfinished` | Same as `signing_unfinished`, for a move. Payments in the old factory are paused until it settles | 1.0.0 |
| 9 | `leaving_alone` | Step by step; the app must run until it ends | 1.0.0 |
| 10 | `left_behind` | The group moved on without this member; the app starts or has started leaving alone | 1.0.0 |
| 11 | `chain_in_doubt` | See the table above. Signing stopped | S1 |
| 12 | `awaiting_funding` | Signed; waiting for the host's funding to reach its confirmations. Not live yet | S1 |
| 13 | `paused` | | S1 |
| 14 | `ready_check` | The start rule was met; the ready check is under way | S1 |
| 15 | `in_lobby_not_ready` | Joined but not ready. `params.reasons`: `conditions_fail`, `blocked_member_present`, `user_choice`, `terms_moved_outside`, `not_unlocked` (the signing gate is closed, so the seat sent `unready` reason 3 and is out of the count; 14.3) | S1 |
| 16 | `in_lobby_not_counted` | Ready, but fewer than `counted_from` are ready, so this member will not be chosen yet | S1 |
| 17 | `in_lobby_waiting` | Ready, waiting for the start | S1 |
| 17a | `standing_by` | Waiting as an understudy (14.5): `params.position`, `params.of`, `params.answered_ready_check` | 1.0.0 |
| 18 | `looking_tell`, `looking_join` | Automatic joining is looking | 1.0.0 |
| 19 | `looking_nothing_fits` | Nothing listed fits; `params.excluded_most_by` with both numbers | 1.0.0 |
| 20 | `budget_used` | Automatic joining's budget is used up; waiting | 1.0.0 |
| 21 | `creation_dead` | Sticky (below). The funding can never exist: one of its inputs was spent elsewhere and buried. `params.cause` (1.0.0): `input_spent_elsewhere`, or `funding_replaced` (the host replaced its own funding transaction, `spec/exit.md` 6.7: "The host replaced its funding transaction. The tree you signed can never be used. Nothing was owed.") | S1 |
| 22 | `creation_abandoned` | Signatures went out, but the factory was not funded in time or the result never came. Records kept; nothing is owed. **Still watched**: `params.still_watched` (16.1); the interface never says it is over while that is `true`. **Sticky only once `still_watched` is `false`**; while it is `true` the code holds at this priority until the creation is `dead` or `live` (review N8) | S1 |
| 23 | `refused` | Sticky. Did not sign. Refused at the check, before any nonce or signature. Nothing was signed; nothing moved. `params.failures` with both numbers | S1 |
| 24 | `refused_by_host` | Sticky. The host refused this member's seat (seat state 7). Nothing was signed | S1 |
| 24a | `removed_by_host` | Sticky. The host removed this member's seat before the ready check (seat state 6; outcome `removed`). `params.reason`: the host's reason, as the host's words (`{ text, by: "host" }`; signed in 1.0.0, decision 16c; in Slice 1 the unsigned `lobby_status` reason, `params.signed: false`). Nothing was signed (draft 5, gap 5) | S1 |
| 25 | `lobby_cancelled` | Sticky. The lobby was cancelled **and this member had sent no partial signature in any attempt of it** (14.1). `params.reason`: `deadline_below_minimum`, `host_choice`, `host_could_not_fund` (cancel reason 5), `signing_budget_spent`. With a partial signature out, the code is `signing_unfinished` (7) or `creation_abandoned` instead, never this | S1 |
| 26 | `not_chosen` | Sticky. The lobby started without this member (its minimum, or the target cut). `params.reason`: `cut`, or `not_unlocked_in_time` (the seat was locked, out of the count, when the lobby started; 14.3), or `standby_not_needed` (1.0.0) | S1 |
| 27 | `idle_in_factory` | Live; nothing to do now | S1 |
| 28 | `idle_no_factory` | Not in a factory. "You cannot pay or receive until you are in a live one" | S1 |

**Several lobbies** (draft 5, gap 1). When two lobbies would give the same value, `doing` names the one with the earliest date due, then the oldest `since_at`; `doing.role` says whether it is joined or hosted, and `status.lobbies` gives every lobby's own value (11.1). The values above that concern a lobby apply to a hosted lobby too where its meaning fits (`signing`, `ready_check`, `awaiting_funding`).

**Sticky codes** (21 to 26, and 24a) report an outcome. Each is shown for **24 hours** from its activity entry, or until the member joins another lobby, whichever comes first (**proposed**), and only when nothing above it holds; then the next applicable value shows. **Exception:** `creation_abandoned` does not expire, and is not displaced by joining another lobby, while its `still_watched` is `true`, because the next value would otherwise be `idle_no_factory` ("Not in a factory") for a creation that can still go live (`safety-rule.md` C11; review N8). How long `still_watched` lasts when the funding never appears is 24.2 item 19. Their lifetime is computed from the saved activity entry, so it survives a restart. The outcome itself stays in the lobby object and in Activity for good.

**`connection.host_links[].state`**: `connected`, `connecting`, `not_answering` (with `last_heard_at`), `offline_by_choice`.

**`watching.state`** (who watches) and **`watching.health`**

| `state` | Meaning |
|---|---|
| `this_app` | This app, only while it runs, unlocked |
| `watcher_locked` | This app, **locked** (1.0.0): the watcher watches, publishes the tree path by `leave_by_locked` and answers the host's old states with already-signed transactions only. It **cannot finish an exit**: the last step needs an unlock by `unlock_by`. It does not move to the next factory, answer the host, sign or take payments (4.7). `reason`: `null`, `penalty_file_short`, `bundle_kept_as_newer`, `penalties_only` or `chain_in_doubt` (4.7). Only while the program runs. Draft 3 called it `locked_watcher` |
| `nobody_locked` | **Nobody is watching**: the wallet is locked and no watcher runs; `reason` says why (`no_bundle`, which every Slice 1 build reports; `no_key_store`; `watcher_off`; `bundle_key_unavailable`; `bundle_refused`; 4.7). Wins over every other value |
| `nobody_restoring` | **Nobody is watching the factories this wallet may have been in**: it was restored from its words and does not know them; they come back only from a backup (12.4, 12.6). While `wallet = restoring`. Wins over every value but `nobody_locked` |
| `nobody_offline` | **Nobody is watching**: offline by choice. The app cannot answer an old state, move, start leaving alone or receive. The safe absence keeps counting |
| `nobody_chain_in_doubt` | Nobody can watch: the chain view is in doubt (`catching_up`, `one_source`, `disagree` or `unreachable`; table above). Unlocked only; a locked watcher keeps `watcher_locked` with `reason = chain_in_doubt` |
| `nothing_to_watch` | No factory, no hosted factory and no unresolved round (rule above). Nothing needs watching |
| `own_machine` | later reserved: a second machine of the person's |
| `watcher` | later reserved: a watcher holding ready-made answers, never keys |

| `health` | Meaning |
|---|---|
| `up_to_date` | Last check at the tip |
| `behind` | Last check more than 6 blocks or 30 minutes ago while running (`params.minutes`) |
| `unreachable` | later reserved, for a separate watcher |
| `not_applicable` | With `nobody_*` and `nothing_to_watch`. `watcher_locked` uses `up_to_date` and `behind` like `this_app` |

**`auto_join.state`**: `off`, `looking_tell`, `looking_join`, `looking_nothing_fits`, `budget_used`, `in_lobby`, `paused`. With `params.listed`, `params.fit`, `params.budget`. 1.0.0; S1 always returns `off`.

**`hosting`**: `null` until this program has a lobby or factory of its own (decision 4: the strip shows hosting only then). Otherwise `{ "lobbies_open": 1, "factories": 2, "next_date": { a date } }`.

**`coins`** (S1, review of PR 88): the list of the wallet's coins: a host's, which funding uses, or a member's payout wallet once it is open (18). `null` while a member's is not open. Otherwise `{ "state", "reason", "params", "attempts", "change_mark" }`:

- `state`: `scanning` (not read yet, being asked again, or known to be behind the chain: a read is still to come), `complete`, or `incomplete` (published without some coins).
- `reason`: `null`; `tip` or `lookup` while `scanning` after a failure; `funding_plan_live` while `scanning` because a new block's read waits for a live funding plan; `coin_spent` while `scanning` because a coin was spent and what came of it is not read yet, or because a transaction of the wallet's own moved while the coins were read; `address_too_large` (more unspent outputs at one address than a chain server gives, for example dust sent to a known address), `address_refused` (the server refused that address three times in a row), `too_many_coins` (more than the 256 the list holds) or `too_many_addresses` (change handed out past the 4,096 addresses a scan reads) when `incomplete`.
- `params`: `chain` (0 receive, 1 change) and `index` of the address, and `error`, the chain port's answer (`unreachable`, `malformed`, `too_large`, `rejected`, `not_found`); `kept` for `too_many_coins`.
- `change_mark` (storage 10.4): `kept`; `reading` while a wide read of the change chain is pending (no `change.gzm`, a restore, or a read not finished): plans are refused until it is done; `not_opened` when `change.gzm` did not open and was read as missing; `no_history` when the chain server has no address history call or route, so the read cannot finish; `derivation_failed`, `history_refused` or `history_disagrees` while a read cannot settle for that reason; `too_many_addresses` when the read settled with change at the end of what a scan reads (4,096 addresses): coins past it are not listed; and beside it `refused` (present when the last plan or spend-back was refused by the change chain): `change_chain_full` (its change index would be within 20 of that end) or `spend_back_before_first_pass` (a spend-back while a wide read has made no pass yet: where the chain is used is not known).
- `attempts`: the scans so far. An unreachable server and a malformed answer are asked again every 15 s. A read that a transaction of the wallet's own overtook (18) is made again after one second, the wait doubling while it goes on; the first three in a row leave `attempts` at 0, for no server failed, and from the fourth on each counts, so the sixth raises `coins_incomplete`. While `scanning` before the first list, a host's open or start answers `coins_unknown` (8.1); later the last list serves. With `incomplete`, the coins that were read fund as usual (the list keeps the 256 largest of the coins it can use: confirmed, at or below the tip, change once buried). When they are not enough and an address was left out (`address_too_large`, `address_refused`), the answer is `coins_unknown`, not `funds_short`: that address's coins might cover it. With `too_many_coins` every coin left out is smaller than every coin kept, so `funds_short` is exact. The attention item `coins_incomplete` stays (11.4). An Esplora server past its per-address limit (electrs's `--utxos-limit`, 500 by default) answers HTTP 400; three in a row leave that address out as `address_refused`.

**`money`**

| Field | Meaning | Slice 1 |
|---|---|---|
| `can_send_sat` | Balance in channels of **live** factories only (sum over channels, decision 5) | `0` |
| `can_receive_sat` | Receiving room left, live factories only | `0` |
| `take_out_alone` | Estimate of what leaving alone would give now, its fee, its length, and what it needs (`app_running`, `fee_coins`). `null` when nothing of the member's is inside a live factory | `null` |
| `on_chain_free_sat` | On chain and free. `null` while the wallet does not know (18, `state`), never `0` for that | As the wallet |
| `set_aside_sat` | Owned and confirmed, and not free: held back for a lobby this program hosts (decision 6: one wallet, with an amount set aside), or change from a funding that is not deep enough to use yet (18, `waiting_sat`). `null` as above | As the wallet |
| `inside_factories_sat` | The member's balance in **live** factories | `0` |
| `forming_sat` | The member's balance in factories that are `awaiting_funding` (C11: not live, no paying or receiving). Never added to `can_send_sat` or `inside_factories_sat` | `0` |
| `hosted_factories_sat` | The host's own coins in factories it hosts, from broadcast of the funding on, until they come back. Never part of the member's figures | The funding amount |
| `covered_sat` | **Later-1.0 reserved**: the covered amount under limited coverage (decision 5). Always `null` in 1.0.0 | `null` |
| `as_of_height` | The chain height these figures are for | |
| `chain_view` | `trusted` or `in_doubt`, by the table above. When `in_doubt` the figures are the last trusted ones, and the interface must not say that money "has not moved" (critique, section 4) | |

### 11.3 Pause

`PUT /api/v1/pause` (**S1**), `{ "on": true }`, or `{ "on": false, "confirm": "resume", "based_on_version": 3 }`. Pausing needs no fresh sign-in; resuming needs one (4.8). A locked wallet already joins and signs nothing (4.7). **The pause has a version** (`pause.version` in 11.1, raised by every pause and resume): a resume MUST carry the `based_on_version` it was made against, and one that names another version answers `409 changed_elsewhere`, so a stale resume, or one replayed after its request id is no longer kept (7.4), never turns a later pause off. A pause on is never refused for its version: it only tightens, and is applied.

**What pausing does, by where this member stands in each lobby** (review F24, G9). "Sent nothing in a round" means no nonce and no partial signature for any round of that lobby.

| Member's position (`messages.md` section 6, `signing-round.md` section 7) | On pause |
|---|---|
| Joined or Ready, lobby Open | Leaves: `leave` with reason 2 ("user"). `you.outcome = left`, `reason: paused` |
| In a ready check (answered or not) | Leaves as above; a `ready` already sent is overtaken by the `leave` |
| Chosen (`start` role 1 received), no `round_propose` yet | Leaves as above. Nothing was sent in a round |
| Not chosen (`start` role 2) | Leaves as above |
| Checking a proposal, or Nonces sent, with no partial signature ever sent in the lobby | Sends `round_abort` for its items, then `leave` reason 2. The round becomes Aborted; nothing was signed (`aborted_before_signatures`) |
| Signed (any tier), Complete, or Unfinished: partial signatures are out | **Held**: `pause.state = held_for_signing` with this lobby, answer `202`. The round runs to its end, because stopping cannot call signatures back and would only make it Unfinished (`signing-round.md` section 7). The pause takes effect when the round reaches Live, Awaiting funding, Unfinished's end, Abandoned or Dead. Nothing new is signed in any other lobby meanwhile |
| Awaiting funding, Live, Abandoned | Unchanged. Watching goes on |

- **While on:** the app signs nothing new, joins nothing, readies for nothing; `join` and `ready` answer `409 paused`. Watching, answering an old state, moves already agreed, and leaving alone before an end date go on: those protect the member.
- **A hosted lobby while paused:** the host's program runs no ready check, by the start rule or by `start`; the lobby stays Open, and at its deadline it is cancelled (`cancel` reason 2, host's choice) if the pause is still on. A hosted round already under way runs to its end, like a member's held round.
- **Pause survives a restart.** It is saved before the answer and before any `leave` or `round_abort` it sends (7.5); **at unlock** (every restart starts locked) a saved `on` is applied before the node connects to any host (4.7, step 7).
- Answer: `{ "pause": {…}, "left_lobbies": ["lob_7k2q"], "aborted_lobbies": [], "held_lobbies": [] }`. `held_lobbies` (draft 4's `held_lobby`) lists every lobby whose round holds the pause; `pause.lobby_ids` the same while `pause.state` is `held_for_signing` (several lobbies, 14.4).

### 11.4 Attention

`attention` lists what needs the person, most important first: by tier, then oldest first. When more items are up than the list holds (64), the oldest of the lowest tier are left out, never a newer item of a higher or the same tier for an older one. Each item:

```json
{ "id": "att_88", "tier": "act_now", "code": "move_last_try", "due": { "...": "a date" }, "factory_id": "fac_2d91", "params": { } }
```

**Tiers** (concept H, rule 21 of the consent checklist):

| Tier | Rule |
|---|---|
| `at_risk` | Stays on every screen until fixed. No date needed |
| `act_now` | Only for an action with a date: `due` is never `null` |
| `important` | |
| `recommended` | |
| `heads_up` | Told once |
| `record` | Silent; in Activity. The app did the thing itself |

**Codes**

| Code | Tier | Params | Release |
|---|---|---|---|
| `chain_disagree` | at_risk | `since_at`, `servers` | S1 |
| `chain_one_source` | at_risk | `since_at` | S1 |
| `chain_unreachable` | at_risk | `since_at` | S1 |
| `chain_catching_up` | important | `since_at`. Becomes `chain_one_source` if it lasts more than 10 minutes (**proposed**) | S1 |
| `signing_unfinished` | at_risk | `lobby_id`, `purpose`, `sent_at`, `last_heard_at`, `checked_to_height`, `cancel_received` (`null` or `{ reason }`) | S1 |
| `node_stopped` | at_risk | `reason` | S1 |
| `idle_lock_waiting` | important; `act_now` once the earliest deadline is within `WAKE_LEAD` or past | The first `idle_lock.waiting_for` item, and `due` (its deadline, or `null` for a round or hosting): the idle lock is due but held (4.10 IL-6) | Slice 2 (B0-13) |
| `lock_not_done` | important until seen | `items`: a manual lock was not done, because a deadline-bound action the person had not confirmed appeared during its wait (4.10 IL-5). The wallet stays unlocked | Slice 2 (B0-13) |
| `nobody_watching` | at_risk | `safe_absence_blocks`. Raised alongside the locked headlines `nobody_watching_locked` and `nobody_watching_at_risk`, which are different codes (4.7; cross-spec review D16) | 1.0.0 |
| `no_live_tower` | at_risk while any channel's balance is above `UNPROTECTED_MAX`, important otherwise | `since_at`, `towers` (how many are set), `counting` (how many count, `watchtower.md` 7.2), `held` (true while the next update of such a channel is held, `exit.md` CH-20 (b)). No counting copy is live (`watchtower.md` 6). Cleared at the first status check that finds one live | 1.0.0 (tower build plan E4; tentative, 2026-12-07) |
| `tower_behind` | important | `tower_id`, `tip_height` (the tower's), `our_height`: the tower's signed tip is more than 2 blocks behind the wallet's, or not on its chain | 1.0.0 (E4) |
| `tower_lost_data` | important; at_risk when it was the only counting copy | `tower_id`, `since_at`: a `check` over a fresh challenge did not match the blob's bytes, or `blob_count` fell below what the tower acknowledged. Every blob of the session is resent; the tower does not count until it acknowledges them again | 1.0.0 (E4) |
| `watching_behind` | at_risk | `minutes` | 1.0.0 |
| `funding_reorganised` | at_risk | `factory_id` | 1.0.0 |
| `old_state_published` | at_risk | `factory_id`, `answer` (`sent`, `confirmed`, `buried`) | 1.0.0 |
| `branch_partly_on_chain` | important | `factory_id`: a neighbour left alone, so shared levels above this member are on chain. In 1.0.0 trees there are no timed steps, so nothing starts counting; the cheap rotation and the whole-factory close are gone once the root kickoff is buried (`spec/exit.md` 7.1) | 1.0.0 |
| `move_last_try` | act_now | `factory_id`, `due` | 1.0.0 |
| `leave_step_due` | act_now | `factory_id`, `due` | 1.0.0 |
| `open_app_by` | act_now | `due` (only when close) | 1.0.0 |
| `host_not_answering` | important | `host_key`, `since_at` | S1 |
| `payments_paused_by_host` | important | `factory_id`; no date (never `act_now`) | 1.0.0 |
| `factory_backup_missing`, `factory_backup_old` | important | `factory_id`, `last_at` | 1.0.0 |
| `words_not_checked` | important | `words_only_scan` while it exceeds the default scan (`spec/exit.md` 3.4) | S1 |
| `restored_factories_unknown` | important | Raised by a restore from the words (12.4): factories this wallet was in are neither known nor watched until a backup is imported. Cleared by an import (1.0.0); in Slice 1 it stays | S1 |
| `storage_nearly_full` | important | `used_bytes` (soft limit, `journal.md` section 7) | S1 |
| `restored_seats_lost` | important | `lobbies` | 1.0.0 |
| `terms_changed` | heads_up | `lobby_id`, `from_version`, `to_version` | S1 |
| `date_near` | heads_up | `due` | 1.0.0 |
| `refused_to_sign` | record | `lobby_id`, `activity_id` | S1 |
| `unlock_to_take_part` | important; never `act_now`, because no check waits for a locked seat (14.3) | `lobby_id`, `lobby_role`; `reason` is 1.0.0 (in Slice 1 the core does not say which, and the item has none): `restarted`, `values_changed` (the gate was opened for older values), `check_ended` (a new check after a Retry to Open), `setting_changed` (the first start after `PUT /api/v1/signing` to `at_join`), `signing_locked` (1.0.0, `when_unlocked`) | S1 |
| `lobby_starts_soon` | `heads_up`; `important` for a locked seat (`you.gate.state = closed`, 14.3) | `lobby_id`, `lobby_role`, `due` (a date, kind `lobby_starts_by`) | S1 |
| `member_refused` | important (host) | `lobby_id`, `lobby_role`, `count`: the seats refused since the lobby's last attempt (S1). `seat`, `activity_id`, `which`, `condition` (15.3) come with activity entries (1.0.0); the rule below says why | S1 |
| `lobby_left_out` | important | `lobby_id`, `lobby_role`: a lobby whose keys this start could not give (a locked seed, a signer away, an epoch this wallet cannot derive). Its saved state waits untouched and nothing is signed or sent for it; cleared at a start that can give the keys | S1 |
| `use_own_chain_server`, `choose_watching` | recommended | | 1.0.0 |
| `host_can_start` | important | `lobby_id` (host) | S1 |
| `host_funds_short` | important | `lobby_id`, `need_sat`, `have_sat` (host) | S1 |
| `coins_incomplete` | important | `status.coins`' `state`, `reason`, `params`, `attempts` (a host, or a member whose wallet is open): the coin list was not read after 3 attempts, or was published without an address it could not read (11.2) | S1 |
| `host_members_not_moved` | important | `factory_id`, `count`, `due` (host) | 1.0.0 |
| `host_listing_renew` | important | `lobby_id`, `due` (host) | 1.0.0 |
| `host_node_missing` | important | Only while hosting needs one (host) | 1.0.0 |
| `exit_needs_fee_coin` | important while `leave_by` is more than `WARN_LEAD` away, `at_risk` after | `factory_id`, `fee_sat_estimate`: the path would not confirm at the mempool floor with anchor-only children and there is no on-chain coin (`spec/exit.md` 6.5) | 1.0.0 |
| `payments_stopped_for_exit` | important | `factory_id`, `since_height`: `payments_stop_at` reached (`spec/exit.md` 4.4) | 1.0.0 |
| `exit_step_late` | at_risk | `factory_id`, `step`, `due`, `helps` (`add_fee_coin`, `keep_app_running`): a step not confirmed by its `step_due` | 1.0.0 |
| `exit_step_held_back` | at_risk | `factory_id`, `step`, `outbid_sat`: another party's child on the step's anchor that the member cannot out-pay (`spec/exit.md` 6.4 rule 5); saved leaf-pair factories only (a solo-tree factory raises `exit_payout_held`) | 1.0.0 |
| `exit_payout_held` | at_risk | Raised only for a conflict two servers report alike (`spec/exit.md` 6.4a step 3). `factory_id`, `payout_txid`, `contest` (`competitor`\|`occupant`), `since_height`, `held_until_sat_vb` (Z: about where the holder's highest pin sits), `end_now_sat` (Y, or `null` when ending now is above 25% of the member's output or fewer than two fee servers answered), `automatic_most_sat` (H): a solo-tree payout held at E by a live conflict; the wallet stops raising by itself and pushes again the child it holds, which spends at most the fee help preset's L (2026-12-20; until then min(o(r), 25%); `spec/exit.md` 6.4a step 3). Raised with an `exit_payout` event (10.2) and a diagnostics log line; its end leaves an activity entry `exit_payout_hold_resolved` with the same `factory_id`, `payout_txid` and `contest`, and one more `exit_payout` event; a pin raised above the person's amount raises it again. A sibling's child that gets the payout mined at the estimate raises nothing, unless two servers report it and it stays unmined for 2 blocks (`CLIMB`): then it is raised as a hold the person can end. Cleared when the payout confirms. Replaces `exit_step_held_back` for solo-tree factories | The solo tree's code (solo-4) |
| `exit_payout_ask` | important | `factory_id`, `payout_txid`, `fee_sat` (the automatic child refused), `reason` (`fee_cap`\|`fee_help_off`): the absolute fee cap refused a child within the preset's limit, or the fee help is Off and its one try has not confirmed after 3 blocks. The person may raise the cap, choose a preset, or wait. Cleared when the payout confirms. 2026-12-20, [TENTATIVE, owner to confirm] | The program's wiring of solo-4 |
| `exit_fee_budget_reached` | act_now | `factory_id`, `due` (the step's due), `budget_sat` | 1.0.0 |
| `exit_missed` | at_risk until seen | `factory_id`, `amount_lost_sat`: H_leaf + 1 passed without the commitment buried, and the host swept | 1.0.0 |
| `funding_double_spent` | at_risk until seen | `factory_id`, `amount_lost_sat`: a funding input of a live factory spent by another buried transaction; the tree is void (`ended_how = void_funding`) | 1.0.0 |
| `funding_unguarded` | at_risk | `factory_id`, `funding_txid`: a live factory whose funding the wallet has no room left to guard against a reorganisation (`spec/exit.md` C-9); payments in it are stopped, fail closed, until it ends | S2 |
| `host_recovery_unswept` | important | `funding_txid`, `amount_sat`: the host's recovery of a design-2 factory brought these coins to outputs that only the host's seed can spend and that have no date (its own commitments' delayed outputs, or its outputs on a member's commitment); no signer purpose moves them to the wallet yet. The item stays, with the sum as it changes, while such an output is unspent. Test builds only until the solo switch (`docs/design-2026-12/HOST-RECOVERY.md` part 2) | Slice 2 |
| `payout_due` | at_risk | `factory_id`, `end_height`: E is reached, the wallet is locked and holds no watch-and-exit bundle, so nothing publishes the payouts until the person unlocks (`spec/exit.md` 6.4, 6.6 W5). S4, 2026-12-08 | Slice 2 |
| `close_offered` | important until answered | `factory_id`, `why` (`before_end_of_life` or `locked`), `check_id`: the host asks to close the factory with everyone; the person approves (16.5) or declines. Expires with the check (`close.md` 4) | The cooperative close piece |
| `close_unfinished` | important until resolved | `factory_id`, `amount_sat`: a close this member signed got no result by the unfinished deadline; payments stay paused; offers leaving now (16.3) or waiting, which costs nothing under design 2 (`close.md` 7.1) | The cooperative close piece |
| `paid_at_end_date` | important until seen | `factory_id`, `amount_sat`, `ended_how` (`paid_at_end_date`, `distribution_paid` or `mixed`): the factory ended by its payouts at E and the amounts are buried (`spec/exit.md` 6.4). S4, 2026-12-08 | Slice 2 |
| `forced_by_host` | important until seen | `factory_id`, `amount_sat`: the host closed the member's channel with its own current commitment before E (`spec/exit.md` H6, path H-1); the balance waits in the member's output. S4, 2026-12-08 | Slice 2 |
| `restored_commitment_choice` | at_risk | `factory_id`, `due` (`host_force_by`): a restored member whose host has not closed (`spec/exit.md` 5.7) | 1.0.0 |
| `unexplained_spend` | at_risk | `factory_id`, `txid`: a watched output spent in a way only the member's key allows (`spec/exit.md` class S8); payments stopped | 1.0.0 |
| `funding_unwatched` | important | `lobby_id`, `lobby_role` and `host_key` while the lobby is held (none once it has ended): a creation the wallet acknowledged whose factory it cannot follow to see it become live (refused, past its table, another acknowledgement of the same funding outpoint, no depth or proposal to follow it from, a seat of earlier keys). A spend of its inputs is still watched. Cleared when the creation is live or dead, when it is followed after all, or, abandoned, when its lobby is dropped under the watch budget (`watch_dropped` then says it). One item per creation: its id is made from the round, never from the lobby's fingerprint | S1 |
| `watch_dropped` | important | One item for every lobby dropped: `count`, the lobbies dropped; `recent`, the newest three, each `{ "lobby_id", "host_key" }` (each while known); and `lobby_id`, `lobby_role`, `host_key` of the newest; `attempts` comes with 1.0.0: the wallet stopped following an unfinished lobby to make room in its watch budget and left it (`leave` reason 1). Nothing is owed in it, and anything it pays reaches the wallet (`spec/safety-rule.md` C7; `spec/exit.md` 10.2 wording). No later event clears it, and a start raises it again from the journal (the factory's `funding_status` "dropped" and the lobby's `watch_dropped` record), so a restart never hides it; the person clears it (`DELETE /api/v1/attention/{id}`, 1.0.0, which takes this code). It tells of drops, not of the lobbies' state now: it still names a lobby the person has since joined again | 1.0.0 |
| `watch_budget_full` | important | `lobby_id`, `lobby_role`, `host_key`, `which` (`host`: 6 lobbies of this host; `all`: 24 in all, or no place left for a design-2 channel, D-b9b3-6 and `docs/notes/d2-open.md` 6.3; `attempts`: this lobby's 17th attempt; `abandoned`: an earlier attempt of this lobby is abandoned, so the wallet takes part in no further one): a proposal refused with reason 129 (`spec/safety-rule.md` C7). Raised once per lobby | 1.0.0 |
| `payout_scripts_claimed` | important | `count`, `limit`: other seats sent the wallet's payout scripts first (`lobby_status` reason 130) so often that it retired R of them (`spec/exit.md` 3.4); it readies in no new lobby until a higher address is used on chain or the person clears the count (`POST /api/v1/payout-indexes/clear`, 14.2). Wording: "Gazpacho set aside <count> addresses that other people claimed. Clear this to join new factories. If you ever restore from your 24 words alone, scan at least <scan> addresses." | 1.0.0 |
| `host_fault_payout_script` | important | `lobby_id`, `host_key`: the host claimed another seat had sent a payout script only it had seen; the wallet left the lobby and avoids this host (`spec/exit.md` 3.4) | 1.0.0 |
| `funded_not_live` | important | `lobby_id`, `lobby_role`, `host_key`, `funding_txid`, `why` (`not_held`: the wallet does not hold the whole signed tree and payouts; `left`: the seat was closed first; `late`: the late time checks failed): an attempt was funded but is not live for this member; nothing is credited in it (`spec/safety-rule.md` section 2, C11) | 1.0.0 |
| `gate_failed` | at_risk | `factory_id`: a factory that holds a balance no longer passes the zero-balance gate; payments stopped, nothing owed is given up, and the wallet leaves by its held path (`spec/safety-rule.md` 12) | 1.0.0 |
| `exit_not_started` | at_risk | `factory_id`: a factory is past its end date and its exit has not started, because the wallet completed several attempts of its lobby and cannot tell yet which one was funded, or holds no plan for that one. Nothing is given up by waiting: the payouts do not expire. Withdrawn when the exit starts or nothing is left to exit (`docs/notes/d2-open.md` 6.5) | 1.0.0 |
| `restored_channel_at_risk` | at_risk | `factory_id`: the member's wallet came back from a backup, so what it knows of a channel may be old (`channel.md` 12.3, `exit.md` 6.7). The channel is stopped and the host is asked to close it. Withdrawn once the spend of the channel output is buried, or the factory's exit is over. In code 2026-12-31 | 1.0.0 |
| `channel_not_usable` | important | `factory_id`, `why`: a channel of a factory that is live carries no payment. `restored`: this host came back from a backup and stopped it; `other_side`: the other side stopped it with `close_request` (`channel.md` 12.3); `unguarded`: no room to follow its funding (`exit.md` C-9); `no_address`: the host drew no free payment address; `not_bound`: the signer does not hold its tree, tried again at every block. Nothing owed is given up. Withdrawn when the reason is gone. In code 2026-12-31 | 1.0.0 |
| `lobby_two_live` | important | `lobby_id`, `lobby_role`, `factory_ids` (both): two attempts of one lobby are both live; both are followed for exit (`spec/safety-rule.md` C11) | 1.0.0 |
| `host_sweep_below_floor` | important | `factory_id`, `count` (the outpoints held), `fee_rate_sat_per_kvb` (the rate they were refused at): every server refused two sweeps containing them for their fee (`spec/exit.md` 6.8). Cleared by a release, the recover preview and confirm (15.6), which is the only way out; no rate rises by itself (host, INTERIM) | S1.5 |
| `host_recovery_held` | important | `factory_id`, `members`, `count`: outputs the recovery will not sweep because a member below is owed. In Slice 1.5 this item is the whole response (host, INTERIM) | S1.5 |
| `host_recovery_unplanned` | at_risk | `factory_id`, `reason` (`bad_tree`, `bad_signature`, `payout_tree`): a hosted factory went live without a recovery plan, which the check before funding should make impossible (`spec/exit.md` 6.8). Durable: raised again at every start until the factory ends (host, INTERIM) | S1.5 |

**Draft 5 rules for these items.**
- Every item with a `lobby_id` MUST also carry `lobby_role`, `joined` or `hosted` (gap 1).
- **`lobby_starts_soon`** (gap 6). The program MUST raise it once per lobby with a seat or hosted, when the lobby's `start_rule.deadline` is less than `STARTS_SOON` away (15 minutes, **proposed**, D23) with at least the minimum ready, or when the ready seats, locked seats not counted (14.3), are one short of the target; and MUST clear it when the ready check starts or the lobby ends. Rationale: a locked seat takes part only if the person readies with the passphrase before the check, and the next-date chip alone announces nothing. Example: `{ "id": "att_91", "tier": "important", "code": "lobby_starts_soon", "due": { "kind": "lobby_starts_by", "due_at_estimate": 1794435000, "...": "7.2" }, "lobby_id": "lob_7k2q", "lobby_role": "joined", "params": {} }`.
- **`unlock_to_take_part`** (gap 2, after review H2). This is composite 12.2's notice "unlock to take part". It is raised while a seat is locked (its gate closed after the person had readied, so it sent `unready` reason 3). It is cleared by a `ready` with the passphrase (14.2), by a change to `auto`, or when the seat or the lobby ends.
- **`member_refused`** (gap 4). Raised on the host's side when seats become `refused` (15.3); cleared at the lobby's next attempt (a refusal is shown until then, decision K21) or when the lobby ends. **In Slice 1 there is one item per lobby, with `count`, not one per seat.** Every attention item the core raises for a lobby has one id, `att_` and the lobby's local id, and an item per seat would need ids the core does not have; `activity_id` has nothing to name before activity entries (P6b); and each refused seat's values are already in the hosted lobby's `seats[].refusal` (15.3), which the interface opens from the item. Per-seat items with `seat`, `activity_id`, `which` and `condition` come with activity entries.
- **`lobby_left_out`** (the core's H1). Raised for each lobby, joined or hosted, whose keys a start could not give. The person should see it, but it is not urgent: nothing is at risk while the lobby waits, and nothing can be done for it but unlocking or restarting with the keys (`important`, decision K35).

`DELETE /api/v1/attention/{id}` (1.0.0) dismisses a `heads_up` or `recommended` item, and `watch_dropped`, whose cause never ends. Other items clear only when their cause does; dismissing them answers `409`, code `cannot_dismiss`.

### 11.5 While the app was closed

`GET /api/v1/while-closed/{id}` (1.0.0) and `POST /api/v1/while-closed/{id}/seen`. In Slice 1, `status.while_closed` is `null`; in 1.0.0 it is `{ "id": "wc_19", "seen": false }` or `null`.

```json
{
  "id": "wc_19",
  "closed_at": 1794394800, "opened_at": 1794427200,
  "beyond_safe_absence": false,
  "checked": "all",
  "checked_from_height": 330383, "checked_to_height": 330437,
  "found": [],
  "dates_passed": [],
  "could_not": ["receive", "watch"],
  "verdict": "nothing_found"
}
```

The facts are **separate fields**, because several can hold at once (review F7):

| Field | Values |
|---|---|
| `found` | The items found (old state published, funding reorganised, a date passed with its outcome, …), each `{ "code", "factory_id", "at_height" }`. Empty when none |
| `checked` | `all` (every block from `checked_from_height` to the tip was checked with a trusted chain view), `partly` (some, because the chain view went into doubt; `checked_to_height` says how far), `not_yet` (the chain view is in doubt now; nothing checked yet) |
| `beyond_safe_absence` | `true` when the app was closed longer than the safe absence |
| `dates_passed` | Dates of 7.2 that passed while closed |

`verdict` is only the headline, computed from those fields by this **precedence**, first match wins:

1. `found`, when `found` is not empty;
2. `could_not_check`, when `checked` is `partly` or `not_yet`;
3. `beyond_safe_absence`, when that field is `true`;
4. `nothing_found` otherwise. The interface then says "Nothing appears to have gone wrong while you were away", with what was checked (critique H.3).

The interface shows every field that holds, not only the headline: a `found` report that was also only partly checked says both. Never "nothing is lost".

---

## 12. First run, wallet keys, backup and restore

The 24 words may appear in the interface (owner decision 12, 2026-11-12, "follow typical rules for key handling for wallets"), under the rules of 12.7, which every call in this section obeys. Creating, checking and restoring are done in the interface in Slice 1 (owner decision 11).

### 12.1 Setup state

`GET /api/v1/wallet/setup` (**S1**)

```json
{ "state": "none", "network": "signet", "networks": [ { "id": "signet", "available": true }, { "id": "testnet4", "available": false, "reason": "one_operator" }, { "id": "mainnet", "available": false, "reason": "switched_off_in_release" } ], "words": 24 }
```

`state`: `none`, `created_not_finished`, `ready`, `restoring`. There is no role question (decision 4): setup never asks "member or host?". The state is saved (7.5).

**The state's course** (draft 5, gap 9). `none`, then `created_not_finished` after `create`, then `ready` after `finish-setup`. After `restore`: `restoring` while `GET /api/v1/wallet/restore` says `scanning_chain` or `waiting_for_host`; then `created_not_finished` if `finish-setup` has not been made, or `ready` if it has.
- The program MUST accept `finish-setup` while `restoring` (choosing a preset needs no chain view), save it (7.5) and answer `{ "state": "restoring" }`; it MUST NOT answer `no_wallet` there. A restore never skips the preset: the conditions are not in the words.
- The program MUST send a `wallet` event at each change of `state`.
- The interface MUST lead `created_not_finished` to the preset step and `ready` to Home, whichever way the wallet was made.
- Rationale: draft 4 listed `restoring` and said nothing of what follows, so the interface had to handle every order.
- Errors: none new.
- Example, a restore whose scan has ended before the person chose a preset:

```
GET /api/v1/wallet/restore    200 { "state": "done", "on_chain_found_sat": 48000, "factories": "need_backup", "lost_seats": [] }
GET /api/v1/wallet/setup      200 { "state": "created_not_finished", "network": "signet", "networks": [ … ], "words": 24 }
POST /api/v1/wallet/finish-setup   { "preset": "everyday", "find": "browse" }
200 { "state": "ready" }
```

### 12.2 Making keys

`POST /api/v1/wallet/create` (**S1**), `{ "confirm": "create_wallet", "passphrase": "…", "confirm_passphrase": "…" }`, with the setup session of 4.3. The passphrase becomes the wallet passphrase: the program sets up the encrypted storage with it (storage **set up**, 8.2), so every file is encrypted from the first write (owner decision 13). Its rules are storage 4.1's (4.2 above: NFC, at least 15 code points, at most 1,024 bytes, the blocklist, not the wallet's name or "gazpacho", not three or more of the wallet's own words in order; no composition rules). The interface normalises to NFC before sending and the program normalises again. A refusal answers `weak_passphrase` with `params.reason` and the counts (8.1), or `passphrases_differ`; the interface uses storage 14's wording ("This passphrase is too short (12 of 15 characters).") and offers "Suggest one" (storage 14), whose six words come from `POST /api/v1/wallet/passphrase/suggest` (12.9), never from the page. The words check of storage 4.1 runs against the words just made, before they are shown. The answer comes when the derivation and both files are written (about a second, 4).

```json
{ "words": ["…", "… 24 words"], "shown_until": "this_answer" }
```

- The program writes the key file and then the journal before answering (storage 7, step 4: the words are shown only after both exist), then wipes its own copies (12.7).
- **Sent once.** A second `create` answers `409 wallet_exists`, without words. Calls that carry the words take no `request_id`: an id store would have to keep the answer or a digest of the words (7.4), and neither may be kept. After a lost answer the person uses `reveal`, with the passphrase.
- After the answer the session is `normal` and its fresh-sign-in window starts (4.3, "The setup session").
- Errors: `wallet_exists`, `weak_passphrase`, `passphrases_differ`, `not_setup_session`, `rate_limited` (4.3).
- The interface says that the passphrase cannot be recovered: without it the files cannot be opened, and only the 24 words restore the wallet (12.4).

### 12.3 The 24 words

| Call | Release | Request | Answer | Notes |
|---|---|---|---|---|
| `POST /api/v1/wallet/phrase/reveal` | S1 | `{ "confirm": "show_words", "passphrase": "…" }` | `{ "words": [ … ] }` | **The passphrase in the request** (4.8, kind A). It runs storage's **words** operation: one derivation opens the words, which are sent and wiped (storage 9.2). No window covers it, the sign-in included |
| `POST /api/v1/wallet/phrase/check-start` | S1 | `{}` | `{ "check_id": "…", "positions": [3, 14, 22], "checks_left_today": 2, "expires_at" }` | A session only. The program chooses 3 positions at random and opens nothing: the positions are not secret, and starting a check costs nothing. A `check_id` lasts 10 minutes; a new `check-start` replaces any unused one |
| `POST /api/v1/wallet/phrase/check` | S1 | `{ "check_id", "passphrase": "…", "words": ["…", "…", "…"] }` | `{ "ok": true, "checked_at": … }` or `{ "ok": false, "session_ended": true }` (draft 5, gap 11) | **The passphrase in the request** (kind A), carried by the call that compares, so the words are open only for the length of this one call (storage 9.2 step 3). **One answer per `check_id`**, which is then spent |
| `POST /api/v1/wallet/finish-setup` | S1 | `{ "preset": "everyday", "find": "browse" }` | `{ "state": "ready" }` | `preset`: `cautious`, `everyday`, `wide` (section 13.2). `find`: `browse`, `tell_me`, `join_for_me` (the last two set automatic joining, 1.0.0, with a fresh sign-in, 4.8; S1 accepts `browse` only). Errors: `no_wallet` |

**The backup check is not an oracle** (review F2). Draft 1 answered which positions were wrong, without a fresh sign-in and without a limit, which recovered the words in a few thousand guesses. Now:
- The answer says only `ok: true` or `ok: false` for the three words together, **never which position was wrong**. The interface says "One or more words did not match. Look at your written words again."
- A check carries the passphrase, so a session left open cannot make one (draft 2 asked for a fresh sign-in at `check-start`; storage 9.1 makes the passphrase a property of the cryptography instead).
- **The order inside `check`**: the passphrase limits of 4.3; then the daily limit below (refused before any derivation); then the derivation. A wrong passphrase answers `401 wrong_passphrase`, counts against the passphrase, **not** against the daily checks, and leaves the `check_id` usable. A right one saves the attempt (7.5) before the words are compared.
- **At most 3 checks in any 24 hours per wallet**, saved in the journal (7.5) so a restart does not reset them; a fourth answers `429 rate_limited` with `params.retry_after_s`.
- A failed check **ends the session** (4.9), and its answer says so (`session_ended: true`; the `session` event's `reason` is `words_check_failed`, 10.2): the next check needs the passphrase again.
- The positions are new for every check, so answers from different checks cannot be combined about one position.
- With these limits a guesser learns one bit per check about three random positions, three times a day: nothing usable against 2,048 choices per word.

Test 23.2 item 35: no sequence of calls without the passphrase returns any information about any word, and no sequence of calls with it returns which position failed.

Words not yet written down raise `words_not_checked` (important). The interface may skip checking; the item stays until a check succeeds.

### 12.4 Restore from the words

`POST /api/v1/wallet/restore` (**S1**), `{ "words": ["…", "… 24 words"], "passphrase": "…", "confirm_passphrase": "…" }`, with the setup session of 4.3. The passphrase is new: it encrypts the restored wallet's files and need not be the old one. It follows storage 4.1's rules as at creation (12.2), and the session becomes `normal` when the call succeeds (4.3).

- Allowed only when no wallet exists (`setup.state = none`). Over an existing wallet: `POST /api/v1/wallet/replace` (1.0.0, `{ "confirm": "replace_wallet", "passphrase" }`, 4.8 kind A).
- Brings back keys and on-chain coins. Factories need a backup (12.6; 1.0.0). Answer `202`, `{ "state": "restoring" }`; the program writes the key file, marks the start as a restore (`journal.md` section 8.2: a new epoch), and scans the chain for the wallet's coins.
- `GET /api/v1/wallet/restore` (**S1**): `{ "state": "scanning_chain"\|"waiting_for_host"\|"done", "on_chain_found_sat": 48000, "factories": "need_backup"\|"restored"\|"none", "lost_seats": [ { "lobby_id", "name" } ] }`. While `scanning_chain` the wallet is `restoring` (11.2), `watching.state` is `nobody_restoring`, and nothing can be paid, joined or hosted (`wallet_restoring`). A restore from the words knows no factory, so attention `restored_factories_unknown` (11.4) stays until a backup is imported (1.0.0): the interface must never say that nothing needs watching because none is known.
- Errors: `bad_words` (`params.position` of the first word that is not in the word list, or `params.reason = "checksum"`: these describe what the person typed, not a stored secret), `wallet_exists`.

### 12.5 Backup state

`GET /api/v1/backup` (1.0.0; **S1 returns the `words` part only**)

```json
{
  "words": { "checked_at": 1793620800, "checks_left_today": 3 },
  "host_copy": { "on": true, "last_sent_at": 1794434520, "readable_by_host": false },
  "file": { "last_saved_at": null, "older_than_state": true, "factories_not_covered": ["fac_2d91"] },
  "guard": { "present": true }
}
```

`PUT /api/v1/backup/host-copy` (1.0.0), `{ "on": true, "confirm": "send_to_host" }`, fresh sign-in. Peer storage is not in Slice 1 (`messages.md` section 9).

### 12.6 Export and import

| Call | Release | Request | Answer |
|---|---|---|---|
| `POST /api/v1/backup/export` | 1.0.0 | `{ "confirm": "export_backup", "passphrase": "…" }` (4.8, kind A) | `200`, `Content-Type: application/octet-stream`, `Content-Disposition: attachment; filename="gazpacho-signet-<date>.gzb"`: storage 11's profile 1 export, the journal's entries, the guard and the words' entropy, sealed, opening with the passphrase or the 24 words, at the key file's derivation cost or higher. Never a decrypted copy: the journal holds the held signed transactions, the history and every host's network address, and a downloads folder is often synchronised to a cloud service (review F15) |
| `POST /api/v1/backup/import` | 1.0.0 | Body: the file, `application/octet-stream`, at most 16 MiB | `{ "restore_id": "…", "stale": "no"\|"yes"\|"unknown", "lost_seats": [ { "lobby_id", "name" } ] }`. Fresh sign-in. The program checks the guard (`journal.md` section 8.3), imports the journal, restarts its core under a new epoch, and sends `reset` |
| `POST /api/v1/backup/ask-host` | 1.0.0 | `{ "host_key", "confirm": "ask_host" }` | `202`; the host's copy, when it arrives, is imported as above. Fresh sign-in |
| `GET /api/v1/backup/restore` | 1.0.0 | | `{ "state": "waiting_for_host"\|"waiting_for_chain"\|"done", "factories": [ { "id", "state": "restoring_unconfirmed"\|"current" } ] }` |

**What protects an exported file** (review N16). Once the file has left the program, no attempt limit applies: its only protection is the passphrase and the export's own key derivation (storage 3.3, 11). And a later passphrase change does not re-protect exports already made: they still open with the old passphrase (storage 4.7). The export button says both, in storage 14's words: "This file opens with your passphrase or your 24 words. Keep it as safely as your words: anyone who guesses your passphrase can use it." and "Changing your passphrase later does not change files you have already exported." The host's copy is storage 11's profile 2, which opens only with the words.

**A restored wallet never publishes from the backup** (`DESIGN.md` section 6). While waiting, every factory from the backup has state `restoring_unconfirmed` (section 16), its balance is not confirmed, and payments and leaving alone are refused with `wallet_restoring`. What the app may do if the host never answers is not decided **(open; critique question 15)**.

### 12.7 Rules for the 24 words

These hold for every call and screen that carries the words: `create`, `reveal`, `check` and `restore`. Each rule has a test (23.3).

**Where they may travel**
- **Over loopback only**, which is all this program serves (3.1), on the TCP socket to the interface and on the local socket to the command line.
- **Only in the bodies** of those four calls' requests or answers. Never in a path, a query string, a header, a cookie, an event, an error message, an activity entry, a log line or the `request_id` store (7.4; those calls take no id).
- Answers carrying them: `Cache-Control: no-store`, so no browser or proxy cache keeps them (5.4; test 23.3 item 4).

**When they are shown**
- At creation, in the `create` answer, once; and after that only by `reveal`, which carries the passphrase and the person's explicit request (12.3).
- The interface shows them only on their own screen, with a warning to make sure nobody is watching and nothing is recording the screen. Draft 2 hid them after 2 minutes; writing 24 words by hand and checking them takes most people longer, and a timer that hides them mid-writing pushes people towards a screenshot (review N9). Now (D9):
  - **shown until the person presses Done**;
  - **hidden** (the text nodes removed, the screen's variable kept) when the tab is hidden (`visibilitychange` to `hidden`), and shown again by "Show again" on the same screen, without a new request, while the screen is open;
  - **cleared** (the variable's array overwritten and released, below) on Done, on `pagehide`, on `freeze` where the browser has it (web.dev: Chromium only), when the screen closes, on sign-out and on lock, and at a **ceiling of 10 minutes** after they arrived (**proposed**). After that, showing them again is a new `reveal` with the passphrase.

**How the interface handles them**
- **Never kept in page storage**: not in `sessionStorage`, `localStorage`, IndexedDB, the cache API, a cookie, the history state, the page title or a URL. Only in text nodes while shown and in one variable of the screen that shows or collects them.
- **Cleared from the page after use**, at the moments above: the text nodes are removed, input fields emptied, and the variable's array overwritten and released. JavaScript cannot guarantee that a string is erased from memory; the interface drops every reference so it can be collected, and does nothing that would copy it further. The same clearing applies to the typed words of the check and restore screens on `pagehide` and `freeze`.
- **No clipboard copy of the words**: no copy control for the words or anything secret (draft 5 allows one, for an on-chain receiving address only, 5.4), and `user-select: none` on the shown words. Those two are what keep the words off the clipboard. `clipboard-write` in the permissions policy (5.4; `(self)` since draft 5, for that address control) limits only Chromium's asynchronous Clipboard API; Firefox and Safari do not act on the header (MDN Clipboard), and no browser lets it govern the person's own selection and copy (review N9). A person who selects the words with the keyboard or the developer tools can still copy them; the screen says to write them by hand. Writing them down by hand is the backup.
- **Word fields** (check and restore): one field per word, `autocomplete="off"`, `autocorrect="off"`, `autocapitalize="off"`, `spellcheck="false"` (a browser's enhanced spell-check service can send field text to a server), no browser password-manager hints, and an in-page list of matching words from the BIP 39 list instead of the browser's suggestions.
- **Asked for in two places only**: the restore screen, when no wallet exists, and the backup check, right after the words were shown or from the backup screen. Every screen that shows or asks for them says so (the defence against a fake interface on the port, 5.7).
- No word ever appears in an error the interface reports to anyone or anything, in a crash report, or in the console.

**How the program handles them**
- The words, the entropy and the seed derived from them are held in buffers that are **wiped** (with a wipe the compiler cannot remove, such as `explicit_bzero` or `SecureZeroMemory`) as soon as the call is answered: the request body, the parsed JSON values, the answer buffer after it is sent, and the key derivation's work space.
- Where the operating system allows, those buffers are locked out of swap (`mlock`, `VirtualLock`) while in use (**proposed**; best effort).
- They are never written anywhere but the key file (`wallet-keys.md` section 8), and never logged (test 23.3 item 1 searches every log, event and answer for them).
- Attempt limits: the backup check, 12.3; passphrase and codes, 4.3.

**The wallet passphrase** follows the same rules as the words, except that it is never shown: only in the bodies of the session, create, restore, unlock, change calls and the calls of 4.8 kind A; never logged, stored, cached, kept in page storage or put in a digest (7.4); its fields are password fields (`type="password"`, `autocomplete="new-password"` when set and `"current-password"` when typed, so a password manager can fill it: **default, owner to confirm**, 24.1 D14); normalised to NFC before sending (storage 4.1); the field is cleared as soon as the request is sent; wiped by the program after use (storage 8.4). No call answers with it.

**Password managers** (D14, with review N4's guidance). Settings, Application and the help on the passphrase screen say: a browser's own password manager offers a saved password only on the exact address it was saved for, port included, so it will not fill Gazpacho's passphrase into a page on another port (to be confirmed per browser, test 23.6 item T8). A separate password manager may match by domain only and ignore the port: set it to match the exact host and port (Bitwarden, for example, documents port matching only for its "Host" option, and says its Android clients "cannot currently match URIs based on port or path"; Bitwarden matching). No manager can tell a program squatting Gazpacho's own port while Gazpacho is stopped from Gazpacho itself (5.7).

**What these rules do not stop**, as for every software wallet: a browser extension with access to all sites, malware running as the same user, and a camera or a screen recorder pointed at the screen while the words are shown (5.7). Nor these copies, which outlive the page's own clearing (review N9):
- the `fetch()` response body and the strings `JSON.parse` made from it, which the page cannot overwrite;
- the values of input elements, held by the browser's renderer as strings;
- the developer tools, when open, which keep every response body;
- a page kept for back and forward navigation (reduced by `no-store` on the pages, 5.4, and the clearing on `pagehide`);
- crash reports and memory dumps of the browser, which can contain its heap;
- a browser's own session restore after a crash, for typed words (HTML asks that `autocomplete="off"` values be reset "when reactivating a document", which does not settle crash restore; test 23.6 item T7).

### 12.8 Removing the wallet

`POST /api/v1/wallet/remove` (1.0.0), `{ "confirm": "remove_wallet", "passphrase" }` (4.8, kind A). Refused with `409`, code `funds_inside`, while any factory holds a balance or a creation round is unresolved, unless `{ "confirm": "remove_wallet_with_funds_inside" }`; the answer then lists what would be lost without the words and a backup.

### 12.9 A suggested passphrase (draft 5, gap 3)

Storage 14 has the interface say "Gazpacho has made a passphrase for you", and the owner wants six generated words offered first. Draft 4 had no call, so the interface made the words itself from its own copy of the list. Draft 5 has the program make them.

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `POST /api/v1/wallet/passphrase/suggest` | S1 | `{}`, from a setup session (4.3) or a normal session | `200`, `{ "words": ["…", "… 6 words"], "separator": " ", "list": "eff_large", "bits": 77 }` | `rate_limited` (`params.retry_after_s`), `not_signed_in`, `wallet_locked` |

**The program MUST:**
1. Draw each of the six words independently and uniformly from the EFF large word list of 7,776 words that it holds (`ports/storage/crypto/sc_wordlist.c`), with the operating system's random source, the one storage uses for salts and keys; never a seeded or time-based generator. Six words give 6 × log2(7,776) ≈ 77.5 bits; `bits` is the whole number below it.
2. Check the passphrase the words make (joined by one space, U+0020, lowercase) against storage 4.1's rules (length, the blocklist, the wallet's name, "gazpacho") and draw again until it passes, so that `create`, `restore` and the passphrase change never refuse a suggestion. The one rule it cannot check is "not three or more of the wallet's own words in order", before `create` has made the words; if that ever fires, `create` answers `weak_passphrase` with `reason: "uses_the_words"` and the interface asks for another suggestion.
3. Never save, log or put in an event the words or any digest of them, and wipe its copy once the answer is written (12.7's rules for the 24 words apply). It keeps no record of what it suggested, so it cannot tell later whether the person used a suggestion.
4. Run no key derivation and touch no attempt counter (4.3). It SHOULD answer at most 20 calls a minute per session (**proposed**), then `429 rate_limited`.
5. Take no `request_id`: the call sends nothing outward, and a stored answer would be a stored passphrase (7.4).

**The interface MUST:**
1. Take a suggested passphrase only from this call, and never make one in the page (draft 4's interface did, from `web/js/eff.js`; that is withdrawn).
2. Show the six words, ask the person to type them once to confirm they wrote them down, and send what was typed as `passphrase` and `confirm_passphrase` of `create` or `restore` (or the passphrase change, 1.0.0); "Suggest another" calls again.
3. Treat the words as a passphrase: no copy control (5.4), never in page storage, the title or a URL, cleared on `pagehide` and after the request (12.7).

It MAY go on offering the person's own passphrase (at least 15 characters, typed twice), as draft 4's screens do.

**Rationale.** One random source and one list, both the program's, and storage 4.1's checks run where the rules live ("the program decides; the screens show", section 1). The page's random source would do; what the page cannot do without a second copy of the blocklist is check what it made. The words cross loopback once, as the passphrase does anyway in `create`.

**Example.**

```
POST /api/v1/wallet/passphrase/suggest      (X-Gazpacho-Session: <setup session>)
{}
200 { "words": ["…", "…", "…", "…", "…", "…"], "separator": " ", "list": "eff_large", "bits": 77 }
```

---

## 13. Conditions and terms

Two sides of one comparison (options map, scopes 1 and 2). They are never editable in the same place: conditions are written here; terms are read-only everywhere except where a host writes its own (section 15).

### 13.1 `GET /api/v1/conditions` (S1)

```json
{
  "version": 7,
  "preset": "everyday",
  "conditions": {
    "profiles": ["safety", "standard"],
    "min_members": 20,
    "min_channel_sat": 200000,
    "max_joining_fee_sat": 2000,
    "max_fee_base_msat": 2000,
    "max_fee_ppm": 1000,
    "max_receiving_room_fee_ppm": null,
    "min_life_blocks": 1008,
    "max_life_blocks": 6480,
    "max_channel_feerate": null,
    "max_exit_blocks": 1008,
    "min_tree_feerate": 100,
    "planning_feerate": 10000,
    "max_exit_cost_sat": null,
    "require_host_reserve": false,
    "min_confirmations": 3,
    "payment_sizes_sat": { "min": 100, "max": 200000 },
    "max_move_fee_sat": null,
    "seat_cost": "none",
    "compare_with": "whole_range",
    "host_min_factories_funded": 0,
    "host_proof_required": false,
    "hosts_trusted": [],
    "hosts_avoided": [],
    "people_blocked": [],
    "appear_as": "temporary_name",
    "move_to_next": "by_itself_if_fits"
  },
  "limits": { "min_members": [2, 512], "min_confirmations": [2, 100], "max_exit_blocks": [144, 4320] },
  "presets": [ { "id": "cautious", "conditions": { "…": "every number it sets" } }, { "id": "everyday", "…": "…" }, { "id": "wide", "…": "…" } ],
  "fit_summary": { "listed": 14, "fit": 3, "fits_only_now": 1, "excluded_most_by": { "condition": "max_joining_fee_sat", "yours": 2000, "lobbies_excluded": 6 } },
  "copied_into": [ { "lobby_id": "lob_7k2q", "copied_at": 1794427320, "version": 6 } ],
  "editable": true
}
```

- **Presets** (concept H: `cautious`, `everyday`, `wide`) are starting sets for the member's conditions. "Profile" means only the host's lobby type (`safety`, `standard`, `starter`, `circle`). Changing any number makes `preset` `custom`. The numbers behind each preset are **(open; critique question 13)**; the program is their one source.
- `compare_with`: `whole_range` (default, decision 1) or `current_value` (the looser choice: ready while the current value fits; un-ready when it moves outside).
- `editable` is `true` in S1. A change is refused with `signing_now` only when it would leave a lobby whose round is on (its start held, or its partial signatures out), and the answer names those lobbies; every other change, also while some lobby signs, is saved at once (review of #77). So the interface never greys the form out; it shows the refusal and the lobbies when one comes.
- Fields marked Later-1.0 (`max_receiving_room_fee_ppm`) or open (`max_move_fee_sat`, `seat_cost`, `host_proof_required`) are present and `null` or default. S1 compares `profiles`, `min_members`, `min_channel_sat`, `max_joining_fee_sat`, `max_fee_base_msat`, `max_fee_ppm`, `min_life_blocks`, `max_life_blocks`, `max_exit_blocks` and `min_confirmations`: the terms Slice 1's record carries (`terms.md` section 3).
- `min_tree_feerate` (sat/kvB, default 100), `planning_feerate` (sat/kvB, default 10,000) and `max_exit_cost_sat` (default `null`, none) are `terms.md` section 9's `min_tree_feerate`, `planning_feerate` and `max_exit_cost` (S3, 2026-12-08; register row 193): a lobby whose R (term 32) is below `max(100, min_tree_feerate)`, or whose worst-case exit cost without a pin at `planning_feerate` exceeds `max_exit_cost_sat`, is `does_not_fit`, with that condition named in its `fit.rows`. Slice 2.
- `require_host_reserve` (boolean, default `false`; anything else is `bad_value`; 2026-12-29, OD-16 (b)): `terms.md` section 9's setting. On, a join declares the host reserve C_leaf at `planning_feerate` and the seat keeps that value; a lobby where it passes half of the channel, or whose terms build no design-2 tree, is `does_not_fit`, with the row's `term` `host_reserve_sat`, `yours` the reserve, `offered` the most it may be (0: these factories cannot keep one) and `plain` the reason in the person's words. Turning it off is a loosening (`loosens` names `require_host_reserve`); so is lowering `planning_feerate` while it is on (`max_exit_cost_sat`'s name). Both reach later joins only, and neither reaches a lobby the app opened before the change and has not joined yet: its copy of the conditions stands, and where the setting is on in both, the join declares the larger amount (the higher of the two rates; rev450a L1). Turning it on, or raising the rate, does reach such a lobby. **It is told to the host**, unlike every other condition: the `join` carries the amount (D-sparedoc-11), and the interface says so beside the setting and on the join screen.
- `max_channel_feerate` (sat per 1,000 vB, 100 to 1,000,000, default `null`; decision C463, tentative): the highest commitment fee rate the member accepts from the host's `update_fee` on its channel (`channel.md` 6.2 CN-15). `null` means the member's `max_tree_feerate` (its cap on term 32) is the ceiling. **With neither set, the member's app opens no channel (fail closed)**: there is no hidden default. Raising it, or removing it so that a higher or no ceiling is in force, is a loosening (13.2). It is never sent to the host.
- `people_blocked`, `hosts_trusted`, `hosts_avoided`, `appear_as`: 1.0.0. `appear_as`: `temporary_name`, `nostr_key` (later reserved), `free_text` (later reserved).
- The routing limit is **not** here; it is in Settings, Wallet (critique question 12).

**The signing setting is not a condition** (after review H2). Draft 5 as first written kept a per-lobby default mode here. The core has one node-wide setting instead, `member_signing`, read and changed with `GET`/`PUT /api/v1/signing` (14.3). Conditions say what the app may sign; the setting says when it may sign without asking again.

### 13.2 Preview and save

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `POST /api/v1/conditions/preview` | S1 | `{ "conditions": {…} }` | `{ "fit_summary", "would_leave": [ { "lobby_id", "failures" } ], "loosens": ["max_joining_fee_sat"], "problems": [ { "field", "code" } ] }`. Changes nothing. `loosens` lists every field whose new value lets the app sign something the current conditions would refuse (a higher maximum, a lower minimum, a wider list, `compare_with` changed to `current_value`), computed by the program. The interface calls it as the person types (the live "why" line) | `bad_value` |
| `PUT /api/v1/conditions` | S1 | `{ "conditions": {…}, "based_on_version": 7, "preset": "custom", "confirm_loosens": ["max_joining_fee_sat"] }` | The new `GET` answer, plus `left_lobbies` | `changed_elsewhere`, `bad_value`, `signing_now`, `below_floor` (`min_confirmations` under the app's floor), `fresh_sign_in_needed` and `confirm_mismatch` (below) |

**Loosening needs the person, freshly** (4.8). When the program's own comparison finds that the new conditions loosen any value, the call needs a fresh sign-in, and `confirm_loosens` must list exactly the loosened fields (`confirm_mismatch` otherwise). Tightening, or a change that loosens nothing, needs neither; `confirm_loosens` is then `[]` or absent.

**The copying rule** (accepted by the owner for Slice 1, 2026-11-12: limits stay editable; tightening leaves a joined lobby that no longer fits, loosening affects only future joins): conditions are copied into a lobby at the moment of joining. The copy is saved in the same journal batch as the `joined` record (7.5), so after a restart the ready check and the signing check compare against the copy, not against conditions loosened since. Tightening them later makes the app leave a joined lobby that no longer fits, before it starts, and say so (`left_lobbies`). Loosening them applies to future joins only. Values are checked again at the ready check, against the real tree at signing (C8), and at each move.

### 13.3 The terms object (the host's, sealed)

Every place that shows a lobby's or factory's terms returns this shape. It is built from the two signed records of `terms.md` and never edited.

```json
{
  "fingerprint": "7f3a…(64 hex)",
  "fingerprint_short": "7f3a…c21e",
  "host": { "key": "02…", "alias": { "text": "Tomato Garden", "by": "host", "checked": false } },
  "signatures_checked": true,
  "outer": {
    "chain": "signet",
    "profile": "standard",
    "target": 50, "minimum": 30, "deadline_at": 1794441600, "on_shortfall": "cancel",
    "ready_window_ms": 60000, "signing_budget_ms": 600000, "step_timeout_ms": 60000,
    "lifetime_blocks": 4752, "winddown_blocks": 432, "claim_delay_blocks": null,
    "channel_sat": 500000,
    "tree_feerate_sat_per_kvb": 100,
    "switches": { "names": false, "chat": false, "rule_requests": false },
    "shape": [ { "max_members": 4, "interior": [], "leaf": "one_member" }, { "max_members": 16, "interior": [4], "leaf": "one_member" } ],
    "description": { "text": "…", "by": "host", "checked": false }
  },
  "ranges": {
    "joining_fee_sat": { "min": 500, "max": 1500 },
    "fee_base_msat": { "min": 1000, "max": 1000 },
    "fee_ppm": { "min": 300, "max": 800 }
  },
  "current": { "version": 3, "digest": "…", "values": { "joining_fee_sat": 1000, "fee_base_msat": 1000, "fee_ppm": 500 } },
  "frozen": null,
  "derived": {
    "exit_blocks": 864,
    "depth": 2,
    "funding_at_minimum_sat": 22500000,
    "funding_at_target_sat": 37500000
  },
  "reserved": { "receiving_room_fee_ppm": null, "joining_fee_chain_share": null, "newcomer_seats_pct": null, "invitation_only": null }
}
```

- `frozen`: `null` before the ready check; then `{ "version", "digest", "at", "check_id" }`. After it, `current` equals the frozen values and nothing moves (`terms.md` section 8).
- A range whose `min` equals its `max` is a fixed value; the interface shows it without "may move".
- `derived` is computed by the program from the terms (`terms.md` section 4.2), never by the interface.
- `reserved` names the record types `terms.md` reserves (70, 72, 36, 38). An offer that carries any of them is refused by a program built to `terms.md` draft 2, so they are `null` until `terms.md` makes a type valid. Invitation-only lobbies (type 38) are part of 1.0.0 by owner decision 10, so `invitation_only` is expected to become a real term in 1.0.0, when `terms.md` and the invitation messages define it (24.2 item 8).
- `GET /api/v1/lobbies/{id}/terms/sealed` (1.0.0) returns the four signed byte strings as hex, for "Read the sealed terms" and for anyone who wants to check the signatures elsewhere. They are public records, not secrets.

### 13.4 The fit check

Returned with every lobby and every saved copy.

```json
{
  "class": "fits",
  "compared_with": "whole_range",
  "conditions_version": 7,
  "rows": [
    { "term": "profile", "offered": "standard", "yours": ["safety", "standard"], "result": "fits" },
    { "term": "members", "offered": { "minimum": 30, "target": 50 }, "yours": 20, "result": "fits" },
    { "term": "joining_fee_sat", "offered": { "min": 500, "max": 1500, "now": 1000 }, "yours": 2000, "result": "fits" },
    { "term": "life_blocks", "offered": 4752, "yours": { "min": 1008, "max": 6480 }, "result": "fits" }
  ],
  "counted_from": 30
}
```

| Field | Values |
|---|---|
| `class` | `fits`, `fits_only_now`, `does_not_fit` (`terms.md` section 9). `fits_only_now` is listed with the lobbies that do not fit and is not counted in `fit_summary.fit` (decision 6) |
| `rows[].result` | `fits`, `fits_now_only` (the current value fits; the range does not), `fails`, `not_compared` (a Later-1.0 or open term absent from these terms) |
| `rows[].term` | `profile`, `members` (compared with the signed **minimum**, critique question 5), `channel_sat`, `joining_fee_sat`, `fee` (base and proportion together), `life_blocks`, `exit_blocks`, `confirmations`, `payment_sizes`, `host_record`, `host_avoided`, `people_blocked`, `move_fee`, `seat_cost`, `receiving_room_fee` (Later-1.0); `min_host_rate_sat_per_kvb` (`terms.md` 9, the join rule): the host pre-pays exits at `offered`, under the network's minimum `yours`. It is alone in `rows`, always `fails`, and no condition of the person's changes it, so the interface does not call it one of theirs; `claim_delay_blocks` (`terms.md` 9, the claim delay): the host signed `offered` blocks, outside the bound `yours` (`offered` below it: the network's floor; above it: the ceiling; `yours` 0: the network has none yet). As the row before, it is alone, always `fails` and not one of theirs |
| `counted_from` | The number of ready members from which this member is counted: the larger of the lobby's minimum and the member's own |

---

## 14. Lobbies

### 14.1 The lobby object

`GET /api/v1/lobbies` returns rows; `GET /api/v1/lobbies/{id}` the full object.

```json
{
  "id": "lob_7k2q",
  "fingerprint": "7f3a…(64 hex)",
  "name": { "text": "Tomato Garden, daily factory", "by": "host", "checked": false },
  "host": { "key": "02…", "alias": { "text": "Tomato Garden", "by": "host", "checked": false }, "address": "tomato.example:9735", "record": null },
  "source": "direct_query",
  "listed": true,
  "stage": "open",
  "terms": { "...": "13.3" },
  "fit": { "...": "13.4" },
  "start_rule": { "target": 50, "minimum": 30, "deadline": { "...": "a date, kind lobby_starts_by" }, "on_shortfall": "cancel" },
  "counts": { "joined": 38, "ready": 38 },
  "you": {
    "seat": "ready",
    "ready_for_version": 3,
    "counted": true,
    "conditions_copied_at": 1794427320,
    "appear_as": { "text": "Lemon-39", "by": "you", "checked": false },
    "standby": null,
    "gate": { "kind": "per_lobby", "state": "open", "opened_for_digest": "…", "since_at": 1794427320 },
    "outcome": null
  },
  "round": null,
  "funding": null,
  "factory_id": null,
  "members": null,
  "terms_change": null,
  "accountability": { "...": "14.6" }
}
```

| Field | Values |
|---|---|
| `id`, `fingerprint` | The local id (7.3), used in paths; the rules fingerprint, in this body only |
| `host.address` | Validated against section 21's grammar before the lobby is kept (5.6) |
| `source` | `direct_query`, `invitation` (1.0.0), `nostr` (1.0.0), `beacon` (later reserved), `typed_address` |
| `stage` | `open`, `ready_check`, `signing`, `funding`, `active`, `cancelled`, `failed`, `unknown` (`messages.md` section 6, lobby states 0 to 7) |
| `you.seat` | `none`, `joining` (sent, no answer yet), `joined_not_ready`, `ready`, `chosen`, `not_chosen`, `left`, `removed`, `refused_by_host` (`messages.md` seat states 0 to 7, plus `joining`) |
| `you.counted` | `false` while fewer than `fit.counted_from` are ready |
| `you.standby` | Understudies (owner decision 16e: **1.0.0**; 14.5): `null`, or `{ "position": 2, "of": 4, "since_at", "answered_ready_check": false, "swapped_in_at": null }` while this member waits as an understudy. `you.seat` is then `joined_not_ready` or `ready` as for any seat, and `you.counted` is `false`. The program answers `null` in Slice 1 and until the protocol has the swap and receipt messages (`messages.md` section 9; standby joins exist, 6.3) |
| `you.gate` | The signing gate this seat uses (14.3; composite 12.2): `{ "kind", "state", "opened_for_digest", "since_at" }`. `kind`: `none` (`auto`, always open), `node` (`when_unlocked`, 1.0.0), `per_lobby` (`at_join`). `state`: `open` or `closed`. `opened_for_digest`: for `per_lobby`, the current values digest the person readied for; the gate signs nothing under other values. `null` when `you.seat` is `none` |
| `accountability` | What this member can know of the host's choices in this lobby (14.6). `null` for a lobby only seen in a list |
| `you.outcome` | `null`, or an object below |
| `round` | `null`, or the member's creation round below |
| `funding` | `null`, or `{ "txid", "state", "confirmations", "needed", "deadline": { a date, kind funding_deadline }, "amount_sat" }` |
| `members` | `null` when the host shows no names (always in Slice 1); otherwise `[ { "seat", "name": { text }, "ready", "you", "blocked" } ]` (1.0.0) |
| `terms_change` | `null`, or `{ "from_version", "to_version", "at", "changes": [ { "term", "from", "to" } ], "effect": "still_fits"\|"unreadied"\|"left" }` |
| `exit_cost` | (S3, 2026-12-08; `spec/exit.md` 5.10; Slice 2.) `null` for a lobby whose terms build no design-2 tree; otherwise `{ "capacity_sat", "exit_fee_rate", "host_prepaid_sat", "planning_feerate", "depth", "at_end_date_sat", "at_end_date_pinned_sat", "leave_alone_sat", "leave_alone_pinned_sat", "commitment_included": false, "coin_for_end_date": "enough"\|"short"\|"none" }`: the capacity, R in sat/kvB, what the host prepays on the deepest path, r, the deepest d, then C_E and C_leave without and with the worst pin. Shown on the join screen before the person joins, with the sentence of `spec/exit.md` 5.10. `coin_for_end_date` says whether the wallet holds a coin of at least C_E, as `fee_cover` (16.3) does: without one, C_E's case waits for calm fees (fix round 1, revd2sb L6). T1-4 at R = 100 and r = 10,000 sat/kvB: 5,100, 23,100, 10,626 and 46,626 sat **OD-16 (b), 2026-12-16 (display only):** in a lobby's own object (not a list row) it also carries `end_date_own_leaf_sat` (C_leaf, `terms.md` 4.2a: what the member pays from its own payout to be paid at E when the host left its own leaf), `end_date_own_leaf_pinned_sat` (its worst pin), `end_date_shared_sat` (C_factory: if it alone pushes the shared levels; the largest over every member position of the tree the builder makes at `shared_members`, the lobby's `target`), `leave_now_sat` and `leave_now_pinned_sat` (leaving alone, without and with `exit.md` 5.10's worst pin on every tree step: the bumps of the costliest path's tree steps, each 0 where the anchor-only child reaches the rate, plus `channel.md` 6.4's C_commit(r, 0) + C_sweep(r) at `commit_feerate` R), `receiving_room_sat` (`channel_sat`) and `receiving_room_with_reserve_sat` (`channel_sat` − C_leaf, at least 0), `host_reserve_sat` and `host_reserve_required` (2026-12-29: the reserve this seat's `join` declared or, before joining, the one it would declare; `0` and `false` with the setting off; both `null` in a factory whose lobby is gone; with one, `receiving_room_with_reserve_sat` is the room it leaves), `host_reserve_after_join` (2027-01-01: `true` when the setting is on and this seat's `join` was sent without it: the seat has no reserve, and only leaving and joining again declares one; the fourth sentence of `plain` then says so, and names leaving and joining again only while the lobby is `open`), `fee_paid_from`: `"member"`, `fees_can_change`: `true`, `by_rate`: `[ { "feerate", "end_date_own_leaf_sat", "end_date_own_leaf_pinned_sat", "end_date_shared_sat", "leave_now_sat", "leave_now_pinned_sat" } ]` at 1,000, 10,000 and 50,000 sat/kvB, `now`: the same object at the current fee estimate, or `null` with `now_missing`: `"no_fee_estimate"`, and `plain`: sentences in the person's words with the figures. T1-4 at 10,000 sat/kvB: 2,337 (pinned 11,680), 2,337, 15,306 (pinned 51,306), room 100,000 and 97,663; at 1 / 10 / 50 sat/vB C_leaf 0 / 2,337 / 11,737 and leaving alone 137 / 15,306 / 78,186. A member's live factory (16.1) carries the same object |

**`you.outcome`**: what happened to this member in this lobby. Each value is distinct because the wording differs (section 22).

**How the outcome is decided** (review F3). From the member's **own saved round state** (`journal.md` records `round_started`, `exposure`, `round_ended`; `signing-round.md` section 7), never from a host's message:

1. If the member saved an `exposure` record, that is sent a partial signature, **in any attempt of this lobby**, the outcome is the state of that round: `signing_unfinished` while it is Unfinished, then `abandoned`, `dead`, `funded_not_live` or `started`. A `cancel` or `round_abort` from the host changes nothing (`messages.md` 6.10: "A `cancel` does not undo partial signatures already sent"; `signing-round.md` section 7: a `round_abort` to a member in Signed or Unfinished "changes nothing"). It is shown only as `cancel_received: { "reason" }` on the outcome, for information.
2. Otherwise, the first that applies of: `refused_at_check`, `aborted_before_signatures`, `refused_by_host`, `removed`, `left`, `cancelled`, `not_unlocked_in_time`, `not_chosen`.

So `cancelled` (and `doing.code = lobby_cancelled`) can only be reached by a member that never sent a partial signature in the lobby. Test 23.1 item 12.

| `code` | Meaning | "Nothing was signed"? |
|---|---|---|
| `refused_at_check` | The app refused before any nonce or signature. `failures` with both numbers; `which`: `conditions`, `safety_check`, `fingerprint_differs`, `values_differ_from_frozen` | Yes |
| `aborted_before_signatures` | The round stopped after nonces but before any partial signature (`signing-round.md`: Aborted). `reason` from `messages.md` 7.9 | Yes |
| `refused_by_host` | The host refused this member's seat (seat state 7). `reason` from `lobby_status` | Yes |
| `not_chosen` | Ready, but the start went ahead without this member | Yes |
| `not_unlocked_in_time` | The lobby started while this seat's gate was closed: it had sent `unready` reason 3 (locked) and was out of the count (14.3). `params.since_at`: when the seat became locked. Decided when the member's lobby records the start, or the lobby going on, without this seat, from the last `unready` it sent; saved as the outcome's activity entry in that same batch (7.5), so a restart keeps it (review L5) | Yes |
| `cancelled` | The lobby was cancelled **and no partial signature was ever sent in it**. `reason`: `deadline_below_minimum`, `host_choice`, `host_could_not_fund` (cancel reason 5: the host's wallet could not fund it by the deadline), `signing_budget_spent`. `not_your_doing: true` unless the member's own leave caused it | Yes |
| `left` | The member left before sending anything in a round. `reason`: `user`, `paused`, `conditions_tightened`, `host_fault_seen` (with `activity_id` for the evidence) | Yes |
| `removed` | The host removed this seat before the ready check | Yes |
| `signing_unfinished` | Partial signatures went out; no result came back. Both outcomes stay possible. `cancel_received` if the host sent `cancel` | **No** |
| `abandoned` | Unfinished or unfunded past its deadline, or Active or Unfinished when its seat was lost at a restore from the words (`messages.md` 6.4 BD2). Records kept; the member owes and is owed nothing. **`still_watched: true`** while the member follows the lobby (`safety-rule.md` C7) and the funding could still appear: an abandoned creation becomes live if its funding is buried later, its seat is still open and the time checks pass again (`safety-rule.md` C11; `signing-round.md` section 7). **`still_watched: false`** once the wallet stopped following the lobby under its watch budget (`watch_dropped`): a funding is then no longer looked for, and nothing would be credited in it. The interface never says it is over while `still_watched` is `true` | **No** |
| `dead` | Funding input 0 was spent elsewhere and buried (`safety-rule.md` C4(d)); the factory can never exist. `still_watched: false` | **No** |
| `funded_not_live` | The attempt's own funding is buried, but it is not live for this member: the member does not hold the whole signed tree and payouts, it had left the lobby first, or the late time checks failed (`safety-rule.md` section 2, C11). Nothing is credited in it, ever; anything it pays reaches the wallet's receive chain. `still_watched: false`; attention `funded_not_live` | **No** |
| `started` | Signed and complete; see `funding` and `factory_id` | **No** |

A member who leaves (or pauses) after sending partial signatures keeps the round's outcome (`signing_unfinished` and onwards), never `left` (`messages.md` 6.6).

**`round`** (the member's creation round, `signing-round.md` section 7):

```json
{ "state": "signed", "attempt": 1, "signatures": { "done": 11, "of": 17 }, "sent_at": 1794434404, "last_heard_at": 1794434404, "checked_to_height": 330449, "unfinished_deadline": { "...": "a date" }, "checks": [ { "check": "fingerprint_same", "ok": true }, { "check": "frozen_values_inside_limits", "ok": true }, { "check": "tree_inside_conditions", "ok": true, "params": { "members": 50 } }, { "check": "safety_checks", "ok": true } ] }
```

`state`: `checking`, `nonces_sent`, `signed`, `complete`, `awaiting_funding`, `live`, `aborted`, `unfinished`, `abandoned`, `dead`, `funded_not_live`. These are exactly the member states of `signing-round.md` section 7, so the interface can show the signing checklist (concept H, borrowed from E) from the program's own checks.

### 14.2 Calls

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `GET /api/v1/lobbies` | S1 | `?show=fits\|all\|mine&sort=fit\|start\|joining_fee\|channel&cursor&limit`. `mine` (draft 5): the lobbies where this member has a seat that has not ended, or an understudy's place | Page of rows: `id`, `fingerprint`, `name`, `host`, `source`, `stage`, `fit` (below), `counts`, `start_rule`, `terms.outer.channel_sat`, `terms.ranges.joining_fee_sat`, `derived.exit_blocks`, `you.seat`, `you.gate.state`. Includes every lobby the program knows and every lobby the member is in; not the program's own hosted lobbies (section 15) | |
| `GET /api/v1/lobbies/{id}` | S1 | | The lobby object | `not_found` |
| `POST /api/v1/lobbies/{id}/join` | S1 | `{ "request_id", "seen_current_digest": "…", "ready": true, "passphrase": "…" }`. `passphrase` is required when `ready` is `true` and `member_signing` is `at_join` (kind A, 4.8: it opens this lobby's gate for these values, 14.3), and refused otherwise (`bad_value`). The join takes no mode (review H1) | `202`, the lobby object with `you.seat = "joining"` and `you.gate` | `not_open`, `host_rate_too_low` (the join rule, `terms.md` 9; `params`: `minimum_sat_per_kvb`, `offered_sat_per_kvb`; checked with `conditions_not_met`, before it), `claim_delay_out_of_bounds` (the claim delay, `terms.md` 9; `params`: `bound_blocks`, `offered_blocks`; checked in the same place), `conditions_not_met` (with failures), `fits_only_now` (the member did not choose the looser comparison), `terms_changed` (the digest the person reviewed is no longer current: show the change, then ask again), `lobby_limit_reached` (`params.role`, `params.limit`, `params.lobby_ids`; 14.4), `own_lobby` (14.4), `paused`, `chain_in_doubt`, `needs_invitation`, `host_unreachable`, `lobby_full`, `host_avoided`, `wallet_restoring`, `wrong_passphrase`, `rate_limited`, `missing_field` (`/passphrase`), `bad_value` (`/passphrase` where none is wanted), `closed_seat_followed` (the wallet still follows a seat of this lobby it left, was removed from, or lost at a restore from the words: an attempt of it is unresolved, or Abandoned, not yet Dead and not archived by a drop under the watch budget; `spec/exit.md` 3.4; the person may stop following it, `stop-following` below), `payout_scripts_claimed` (11.4). Draft 4's `already_in_lobby` is withdrawn (owner decision 16b) |
| `PUT /api/v1/lobbies/{id}/ready` | S1 | `{ "request_id", "ready": true\|false, "seen_current_digest", "passphrase" }`. `passphrase` as for `join`: required for `ready: true` under `at_join`, every time, because the gate is bound to the values readied for (14.3); never for `ready: false` | `202`, the lobby object | `not_joined`, `conditions_not_met`, `terms_changed`, `too_late` (a round is under way), `paused` (for `true`), `wrong_passphrase`, `rate_limited`, `missing_field`, `bad_value` |
| `POST /api/v1/lobbies/ready` | S1 | `{ "request_id", "passphrase": "…", "lobbies": [ { "lobby_id", "seen_current_digest" } ] }`, 1 to `max_joined` entries (kind A; review M3) | `200`, `{ "results": [ … ] }`, one per lobby in order: `{ "lobby_id", "status": 202, "lobby": { … } }` or `{ "lobby_id", "status": 409, "error": { "code", "params" } }`. The per-lobby checks first, then one passphrase check, then the ready of `PUT …/ready` for each lobby that passed (order and replays: below) | For the whole call: `wrong_passphrase`, `rate_limited`, `missing_field`, `bad_value`. Per lobby: the codes of `PUT …/ready` |
| `POST /api/v1/payout-indexes/clear` | 1.0.0 | `{ "request_id" }` | `200`, `{ "cleared": 16, "payout_high": 412, "words_only_scan": 512 }`: the count of outstanding retired payout indexes is cleared; `payout_high` is saved in the guard and in record `payout_claims_cleared` first; `words_only_scan` is the index up to which a restore from the 24 words alone must scan (`payout_high` + 20 + 2P + R + 2S, `spec/exit.md` 3.4). The interface shows that number and asks the person to note it; from then on every reminder to keep the words or make an export (`words_not_checked`, the export screen) shows the current `words_only_scan` while it exceeds the default | `nothing_to_clear` |
| `POST /api/v1/lobbies/{id}/stop-following` | 1.0.0 | `{ "request_id" }` | `202`, the lobby object: the wallet stops following a lobby whose seat is closed and none of whose creations is in progress, as a watch-budget drop (`spec/safety-rule.md` C7, "Stopping by hand"), with the notice `watch_dropped`; the person can then join it again | `not_followed`, `seat_open`, `in_progress` |
| `POST /api/v1/lobbies/{id}/leave` | S1 | `{ "request_id" }` | `202`, the lobby object. Always allowed (`safety-rule.md` C7): with partial signatures out, the member sends `leave` (reason 2) and closes its seat, so it takes part in no further attempt; the rounds it signed keep their outcome (`signing_unfinished` and onwards) and stay followed within the watch budget until resolved, and a creation of it funded later is `funded_not_live`, never live. The answer then carries `round`, and the interface says so before the person confirms | `not_joined` |
| `PUT /api/v1/lobbies/{id}/members/{seat}/blocked` | 1.0.0 | `{ "blocked": true }` | The member row | `names_off`, `not_joined` |
| `POST /api/v1/invitations` | 1.0.0 | `{ "text": "<the link or QR text>" }` | `{ "lobby_id" }`; the lobby is fetched and appears in the list | `bad_invitation`, `wrong_network` |
| `GET /api/v1/lobbies/{id}/terms/sealed` | 1.0.0 | | 13.3 | |
| `POST /api/v1/lobbies/{id}/rule-request` | later reserved | | | |
| `GET /api/v1/lobbies/{id}/chat` | later reserved | | | |

**Joining is consent; the gate says when the program may act on it** (after review H2). `seen_current_digest` must be the `terms.current.digest` the person reviewed. Under `auto`, the app then signs without asking when the lobby starts. Under `at_join` (the default), it signs only if the person readied with the passphrase for the current values, and only under those values; a terms change while Open needs the ready again, with the passphrase. In every case, if anything at signing differs from what was reviewed (fingerprint, values outside the frozen ones, the tree against the conditions, any safety check), it refuses before sending anything. `seen_current_digest` is the echo (4.8).

**Order of checks** (review L4). For a `join` or `ready` that carries the passphrase, the program first runs every check that needs no passphrase: 5.1 to 5.3, the session, `unknown_field`, `not_open`, `not_joined`, `own_lobby`, `lobby_limit_reached`, `paused`, `chain_in_doubt`, `wallet_restoring`, `terms_changed`, `conditions_not_met` and `fits_only_now`. Only then does it check the passphrase under 4.3's counter. A refused call spends no derivation and counts nothing.

**`POST /api/v1/lobbies/ready`** (confirmation C3).
- **Order.** The checks that need no passphrase run first for every listed lobby. A lobby that fails them gets its error in `results` and is not readied. If no lobby passes, the call answers `200` with those results and runs no derivation. Otherwise the passphrase is checked once: a wrong one readies none and answers `401 wrong_passphrase`. Then each lobby that passed is readied in turn.
- **Request id.** One `request_id` covers the call. Its record (7.5) is saved in the same batch as the first lobby's save and names every lobby listed.
- **Replay** (7.4). A replay answers the whole `results` list, each entry with that lobby's current state and `"replayed": true`, and does nothing new. A replay needs no passphrase.

**A lobby row's `fit`** (draft 5, gap 10). In `GET /api/v1/lobbies` a row's `fit` is `{ "class", "counted_from", "rows" }`, where `rows` holds only the rows of 13.4 whose `result` is `fails` or `fits_now_only`, in 13.4's row shape, so a list can say which limit excludes a lobby with both numbers without fetching each lobby. The program MUST send `rows: []` for a lobby that fits; the full fit check stays in `GET /api/v1/lobbies/{id}`. Example row fragment: `"fit": { "class": "does_not_fit", "counted_from": 30, "rows": [ { "term": "joining_fee_sat", "offered": { "min": 500, "max": 5000, "now": 5000 }, "yours": 2000, "result": "fails" } ] }`.

### 14.3 Signing gates and modes (owner decision 16d; composite node 12.2)

**The core is the source of truth.** The program implements decision 16d as the composite node's signing gates (`docs/notes/composite-node.md` 12.2 on main; PR 44, "the lobby in the composite"). This section exposes those gates and nothing the core does not have. Draft 5 as first written had per-lobby modes A, B and C of its own. The review (H2) found six contradictions with 12.2, so those modes are withdrawn: `sign_mode`, `PUT …/sign-mode`, `POST …/unlock`, `host_sign_mode`, `sign_auth`, `waiting_for_passphrase`, `doing.code = passphrase_needed`, and D21's 10 minutes.

**The setting.** There is one node-wide setting, `member_signing` (`gz_member_signing_t` in `core/gazpacho/include/gazpacho/node.h`):

| `member_signing` | Core value | Gate the seat uses | What the person does | Owner's letter |
|---|---|---|---|---|
| `at_join` (**the default**, confirmed by the owner) | AT_JOIN | that lobby's **per-lobby gate** | gives the passphrase with their ready in that lobby | **C** |
| `auto` | AUTO | none: always open | nothing after joining | **A** |
| `when_unlocked` (1.0.0 in the API) | WHEN_UNLOCKED | the **node-wide gate**, opened by "unlock signing" and closed by "lock signing", by sign-out and at every start | unlocks signing for a session | none |
| none | none | none | gives the passphrase when the lobby fills | **B**: no core counterpart (below) |

**The gates** (composite 12.2; the program MUST behave so, and the API reports it):
1. **The per-lobby gate (`at_join`).** Only the person's own ready in that lobby, given with the passphrase, opens it: `join` or `PUT …/ready` with `ready: true`, or `POST /api/v1/lobbies/ready`. The gate records what it was opened for: the lobby's scope and the current values digest the person readied for (`you.gate.opened_for_digest`). Opening it derives that lobby's **factory key** and hands only that key to the key port, as a scoped secret for that scope and digest. The key hook gives no keys to a round under other values. The gate closes when that check's last attempt ends (the lobby leaves Signing for Funding, Open or its end; understudy attempts under the same check keep it open), when the seat ends, at every start, and on "lock signing". When it closes, the key port wipes the scoped secret (`forget`).
2. **The person must ready again**, with the passphrase, for a new ready check after a Retry to Open (composite 12.2, **proposed**, owner to confirm). A terms change while Open also needs a new ready, because the gate is bound to the old digest (review H2.2).
3. **A closed gate takes the seat out of the count** (composite R5). When the gate is closed and the seat is Ready, the member's lobby sends `unready` with reason 3, "locked" (`messages.md` 6.5, identical to PR 44's section). It sends it at once and again whenever a `ready_check` arrives, and sends `ready` again when the gate opens. So a host never runs a check that locked seats would make fail, and no check waits for a passphrase. These `unready` and `ready` pairs do not count against the host's change limit (one pair per check window).
4. **A check already answered runs to its end.** Closing a gate after the answer does not withdraw the answer: the key hook still returns that round's keys until the round ends. So a wallet lock is held from the answer (4.7, `held_for_signing`), and a sign-out changes nothing for that round.
5. **The node-wide gate (`when_unlocked`, 1.0.0 in the API).** It is opened by `POST /api/v1/signing/unlock` (kind A). It is closed by `POST /api/v1/signing/lock`, at every start, and by what composite 12.2 calls "the API's sign-out" (**1.0.0, proposed**; confirmation C5): the end of any session for any reason of 10.2 (`signed_out`, `revoked`, `idle`, `locked`, `words_check_failed`, `stopping`), except `replaced`, where a ninth sign-in ends the session unused longest and the person has just typed the passphrase. The shapes are fixed now; Slice 1 answers `501 not_in_this_release`.
6. **After a restart** every per-lobby gate is closed and every scoped secret is gone, so Ready seats become locked by rule 3 until the person readies again. A round with partial signatures out is held for signing and needs no new secret.

**The API.**

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `GET /api/v1/signing` | S1 | | `{ "member_signing": "at_join", "pending": null, "available": ["at_join", "auto"], "node_gate": null, "host_funding": "auto", "version": 2 }`. `member_signing` is the value in force; `pending` is a saved value that takes effect at the next start, or `null`. `node_gate` is `open` or `closed` under `when_unlocked`, else `null`. `host_funding` is composite 12.1's setting (15.2) | |
| `PUT /api/v1/signing` | S1 for `at_join` and `auto`; 1.0.0 for `when_unlocked` and `host_funding: "confirm"` | `{ "based_on_version", "member_signing", "confirm_member_signing" }`. To `auto`: kind B, with `confirm_member_signing: "auto"` (review H1). To `at_join`: nothing more, since it narrows | `200`, the object above, with `takes_effect: "next_start"` and the new value in `pending` (confirmation C1). The core reads `member_signing` only when the node is made, and `node.h` has no setter, so the change takes effect at the program's next start. Until then `member_signing` reports the value in force. At that start every gate is closed anyway (rule 6), so under `at_join` Ready seats become locked by rule 3. Switching while running needs a core change (24.2 item 46) | `fresh_sign_in_needed`, `confirm_mismatch`, `changed_elsewhere`, `not_in_this_release` (`params.release = "1.0.0"`), `bad_value` |
| `POST /api/v1/signing/unlock`, `POST /api/v1/signing/lock` | 1.0.0 | `{ "passphrase" }` for unlock (kind A); `{}` for lock | The object above | `wrong_passphrase`, `rate_limited`, `not_when_unlocked` |

**The program MUST:**
1. Save `member_signing` (7.5) and copy it into the core's configuration at start; a change made while running applies at the next start (`takes_effect: "next_start"`). Never save a gate or a scoped secret.
2. Require the passphrase on every `ready: true` under `at_join` (in `join`, `PUT …/ready` or `POST /lobbies/ready`). Check it under 4.3's counter after every other check (14.2, "Order of checks"), and open the gate for exactly that request's `seen_current_digest`.
3. Accept a change to `auto` only through `PUT /api/v1/signing`, with a fresh sign-in and the echo (review H1). No other request results in mode A.
4. Report `you.gate` (14.1) and the host's `locked` seats (15.3) as the core holds them, and raise `unlock_to_take_part` (11.4) for a seat locked by rule 3.
5. Give `you.outcome.code = not_unlocked_in_time` (14.1) when the lobby starts while this seat is locked.

**The interface MUST:**
1. In Slice 1, offer `at_join` (the default) and `auto`, the latter only through `PUT /api/v1/signing` behind the fresh sign-in. It MUST NOT offer B or a per-lobby choice, which are 1.0.0 and pending the owner (24.2 item 36).
2. Under `at_join`, put the passphrase field in the join form (when joining ready), in every ready control, in "Mark ready in all" (14.4) and in `PUT /api/v1/signing`'s fresh sign-in. It MUST clear each such field as soon as the request is sent, as for every passphrase field (12.7), and MUST NOT keep the passphrase for a retry (7.4: a replay may omit it).
3. After `PUT /api/v1/signing`, say: "Saved. This takes effect the next time Gazpacho starts; until then it keeps signing as it does now." While `pending` is not `null`, Settings MUST show both values.
4. Show a locked seat as "Not taking part until you mark ready again: your app told the host this seat is locked", with "Mark ready", which asks for the passphrase.
5. **Say what the gate protects, in the words the person reads** (review M1), not only in this section.
   - For `at_join`, on the join and ready screens and in Settings: "Gazpacho asks for your passphrase when you mark ready in a lobby. Only then does it make that lobby's signing key, and only for the terms you readied for; it forgets the key when that check ends. While Gazpacho is unlocked it still holds your wallet's seed, so this stops signing you did not mean, not someone who controls this computer."
   - For `auto`: "Gazpacho signs in every lobby you are ready in, by itself, whenever it is unlocked."
   - These are rows of section 22, so the contract test (23.4) covers them.

**What `at_join` protects, and what it does not** (this replaces draft 5's caveat).
- It protects the **factory key**. Before the person readies with the passphrase, the key port does not hold that lobby's factory key. A proposal under other values gets no key. The key is wiped when the check ends (composite 12.2: "the scoped factory secret is real key protection").
- It does **not** protect the **seed**. While the wallet is unlocked, storage holds the seed (`spec/storage-encryption.md` 8.2 and 9), from which any key can be derived. So malware, or a compromised program, on an unlocked machine can sign whatever the setting says.
- It does not cover the contribution key either: the transport needs that key at every handshake (composite 12.2).

**Mode B** has no core counterpart. The nearest is `at_join` with the person joining **not** ready and readying (with the passphrase) when the lobby is about to start; `lobby_starts_soon` (11.4) already tells them when. The smallest core change B would need is for P4.3: a per-seat flag, "ask when full", set at join. Under it the member's lobby raises a notice when the lobby is one ready seat short of its target or near its deadline, and otherwise behaves exactly as `at_join`, so no check ever waits for a passphrase and rule 3 still holds. This is recorded as 24.2 item 36. Nothing in this API depends on it.

**The host.** The core has no signing gate on the host's side: the host's program signs its rounds and its funding as the host of the lobby it opened with the passphrase (15.2). Host funding is AUTO by default, with CONFIRM as a setting (composite 12.1; `host_funding` above). CONFIRM's confirmation call is 1.0.0 in the API.

**Rationale.** One rule per point, the core's, so that the interface never shows a state the program does not hold. The review's scenario for H2 was a member told it would sign an attempt for which the key hook returns nothing.

**Errors.** `wrong_passphrase`, `rate_limited`, `missing_field` and `bad_value` on a passphrase-bearing ready. `fresh_sign_in_needed`, `confirm_mismatch`, `changed_elsewhere` and `not_in_this_release` on `PUT /api/v1/signing`.

**Example.** The host changed a value while Open. Under `at_join` the gate was bound to the old digest, so it is closed until the person readies again:

```
GET /api/v1/lobbies/lob_7k2q → "you": { "seat": "joined_not_ready", "gate": { "kind": "per_lobby", "state": "closed",
                                "opened_for_digest": null, "since_at": 1794434100 }, "...": "14.1" }
PUT /api/v1/lobbies/lob_7k2q/ready
{ "request_id": "Jq4mT9cV2xE7nR0aW5zK", "ready": true, "seen_current_digest": "…", "passphrase": "…" }
202 { "id": "lob_7k2q", "you": { "seat": "ready", "gate": { "kind": "per_lobby", "state": "open",
      "opened_for_digest": "…", "since_at": 1794434160 }, "...": "14.1" }, "...": "14.1" }
```

Changing to mode A without a fresh sign-in:

```
PUT /api/v1/signing   { "based_on_version": 2, "member_signing": "auto", "confirm_member_signing": "auto" }
403 { "code": "fresh_sign_in_needed", "message": "Type your passphrase again.", "field": null, "params": {} }
```

And after a fresh sign-in:

```
PUT /api/v1/signing   { "based_on_version": 2, "member_signing": "auto", "confirm_member_signing": "auto" }
200 { "member_signing": "at_join", "pending": "auto", "takes_effect": "next_start", "available": ["at_join", "auto"],
      "node_gate": null, "host_funding": "auto", "version": 3 }
```

### 14.4 Several lobbies at once (draft 5, gap 1; owner decision 16b)

A wallet may hold seats in several lobbies and host several lobbies at the same time, from Slice 1. This replaces the one joined and one hosted lobby of 2026-11-12.

**The program MUST:**
1. Accept seats in up to `max_joined` lobbies and host up to `max_hosted` lobbies that have not ended (8 and 4, **proposed**, 24.1 D22). A join beyond the limit answers `409 lobby_limit_reached` with `params.role: "joined"`, `params.limit` and `params.lobby_ids`. An opening beyond it gives `cannot_open_because: ["lobby_limit_reached"]` (15.1).
   - **When a seat stops counting** (review M3.1). A seat counts from `joining` until its outcome (14.1) is decided as one of `refused_at_check`, `aborted_before_signatures`, `refused_by_host`, `removed`, `left`, `cancelled`, `not_unlocked_in_time` or `not_chosen`, or until its creation is Live, `dead`, or `abandoned` with `still_watched: false`.
   - A creation that is `signing_unfinished`, Awaiting funding, or `abandoned` while `still_watched` is `true` still counts, and still shows in `status.lobbies`, because it needs watching. `status.lobbies` follows the same rule.
   - A hosted lobby counts from its opening until it is cancelled, failed or active.
2. Refuse a join of a lobby this program hosts: `409 own_lobby`. A host taking a member seat in its own lobby would sign both sides of every check that lobby makes.
3. Keep everything per lobby: the conditions copied at joining, the request ids, the signing gate (14.3), the set-aside amount, the outcome. Nothing about one lobby changes because of another, except what is the person's across all of them: pause (11.3) acts on every lobby; a change of conditions applies the copying rule to each joined lobby; a lock is held while any lobby has signatures out and refused while any hosted lobby is Open.
4. Add up hosted lobbies' set-aside amounts: an opening is checked against what the wallet has free after every other set-aside (`set_aside_elsewhere_sat`, 15.1), or `funds_short`.
   - **Exit slots** (S1.5, INTERIM; `spec/exit.md` 6.8, "Slots and the plan before funding"). The program MUST keep (open hosted lobbies) + (hosted factories funded or live whose recovery has not ended) at or below its exit slot count S. An opening that would break it gives `cannot_open_because: ["exit_slots_full"]` (15.1) with `params.slots` (S) and `params.in_use`; the program checks it again before it signs any funding. A hosted lobby keeps its slot after it ends while any of its attempts can still go live: a funding already broadcast keeps it until that funding is Dead or its spend-back is buried, or until the factory's recovery ends. So a host never commits to a factory it could not recover.
5. Report every lobby in `status.lobbies` with its `role` (11.1), give `doing.role`, and carry `lobby_role` on every attention item with a `lobby_id` (11.4). Where draft 4 named one lobby, name a list: `pause.lobby_ids`, `lock.lobby_ids`, `held_lobbies` (11.3), `hosting_lobby_open.params.lobby_ids` (4.5, 8.1).
6. Never send `already_in_lobby` or `already_hosting`. Both codes are withdrawn.
7. **Ready several lobbies at once** (review M3.3). After a restart under `at_join`, every Ready seat is locked. `POST /api/v1/lobbies/ready` (14.2) readies a list of lobbies with one passphrase check: one derivation, then each lobby's ready in turn, each with its own outcome. The interface SHOULD offer it as "Mark ready in all". Otherwise it MUST send the per-lobby readies one at a time, because 4.3 runs one derivation at a time.

**The interface MUST** never assume one lobby: lists everywhere, no "the lobby"; it reads a lobby by `role` (`GET /lobbies/{id}` or `GET /host/lobbies/{id}`), and shows every entry of `status.lobbies` on Home.

**Rationale.** Owner decision 16b. Several lobbies raise no new double-effect risk, because request ids are bound to their lobby and body (7.4), and no new signing risk, because each round's safety checks are per lobby and per output (`safety-rule.md` C10). Contribution keys are per lobby (`messages.md` 6.3), so two seats with one host are not linked by key; they may be by network address, which is the transport's to hide (Tor, 1.0.0).

**Errors.** `lobby_limit_reached`, `own_lobby`, `exit_slots_full` (S1.5); `funds_short` as before.

**Example.**

```
POST /api/v1/lobbies/lob_9x1r/join   { "request_id": "…", "seen_current_digest": "…", "ready": true, "passphrase": "…" }
409 { "code": "lobby_limit_reached", "message": "Too many lobbies at once.", "field": null,
      "params": { "role": "joined", "limit": 8, "lobby_ids": ["lob_7k2q", "lob_2b6f", "…"] } }
```

### 14.5 Standby seats: understudies (draft 5, gap 7; owner decision 16e; 1.0.0)

Understudies are in 1.0.0. `messages.md` already lets a host keep standby seats and accept their joins during a ready check or Signing (6.3, 6.8), and the composite builds understudy attempts in P4 (composite 9.6). Two things still have no messages: the swap's notice to the member, and the signed receipts that cover standby order (16c; `messages.md` section 9). Until they exist, every value below is `null` in Slice 1 and no screen shows them (review L2).

**The program MUST (1.0.0):**
1. Fill `you.standby` (14.1) while this member waits as an understudy, and give `doing.code = standing_by` (11.2).
2. Answer the ready check from an understudy's seat like any seat, behind its signing gate (14.3: a locked understudy is out of the count like any seat); `answered_ready_check` records it. Only understudies that answered can be swapped in.
3. On a swap, at the ready check for a no-show or mid-signing for a member who drops, set `swapped_in_at`, move `you.seat` to `chosen`, and treat a mid-signing swap as a new attempt with fresh nonces from everyone (`signing-round.md`); before sending nonces, re-check the conditions copied at joining against the new set (the member count among them), refusing as `refused_at_check` when they fail.
4. When the lobby starts without needing the understudy: `you.outcome.code = not_chosen`, `doing.code = not_chosen` with `params.reason = standby_not_needed`.
5. On the host's side, fill `standby` (15.3) with each understudy and every swap, shown as the host's action and covered by its signed receipts (16c).

**The interface MUST** show the position ("2nd of 4 understudies") and never say "you are in" before `swapped_in_at`.

**Example (1.0.0).** `"standby": { "position": 2, "of": 4, "since_at": 1794430000, "answered_ready_check": true, "swapped_in_at": null }`.

### 14.6 Accountability: what every member sees (draft 5; owner decision 16c)

The owner wants every member's software to show what the host did, in particular whether the host removed anyone. Decision 16c gives the means in 1.0.0: signed seat receipts, removals always signed with a reason, and signed lobby-wide counts without identities. None has protocol messages yet (24.2 item 34).

```json
"accountability": {
  "source": "signed_counts",
  "as_of_at": 1794434400,
  "signed": true,
  "counts": { "seats_ever": 41, "left": 3, "removed_by_host": 1, "refused_at_check": 1, "not_answering": 0, "swapped_in": 0 },
  "removal_reasons": [ { "reason": { "text": "did not answer for an hour", "by": "host", "checked": false }, "count": 1 } ],
  "your_receipt": { "checked": true },
  "contradictions": []
}
```

| Field | Values |
|---|---|
| `source` | `signed_counts` (1.0.0: the host's signed lobby-wide counts, checked); `own_view` (Slice 1: only what this member's own program saw) |
| `signed` | `true` only when the counts' signature verified. The interface presents signed counts as the host's signed statement ("The host signed that it removed 1 seat"), never as the app's finding |
| `counts` | The host's signed counts (1.0.0). **`null` in Slice 1** (review M2): `joined` and `ready` stay in 14.1's `counts`, unsigned |
| `removal_reasons` | The reasons for removals, as the host's words. In Slice 1, only this member's own removal, worded as what the host said ("The host said: …"), since `lobby_status` is unsigned and authenticated only by the connection |
| `your_receipt` | 1.0.0: this member's signed seat receipt, checked; `null` in Slice 1 |
| `contradictions` | 1.0.0: what this member's own program saw that the signed counts deny, for example its own removal while `removed_by_host` is `0` (`[ { "code": "own_removal_not_counted" } ]`); the interface MUST show each. **Always `[]` in Slice 1**, which has nothing signed to contradict |

**The program MUST** record every removal of this member, with the host's reason, as an activity entry (who decided: the host), signed or not as it came; MUST NOT present an unsigned count as the host's commitment; and in Slice 1 MUST answer `source: "own_view"`, `signed: false`, `counts: null` and `contradictions: []`. A removal of this member from a running attempt (`round_abort` reason 7) is the host's claim and is shown as one.

**The interface MUST** show `accountability` to every member of the lobby, joined or not, and say plainly what Slice 1 cannot show: "Your app sees only what happened to your own seat." It MUST NOT show any count, total or "nobody was removed" line unless `signed` is `true`, and MUST never show a `null` count as 0 (review M2).

**Rationale.** The host's choices are the main unchecked power in a lobby (`docs/ux/decisions.md` 16c). Signed counts let a member show what the host did without revealing who else was there.

---

## 15. Hosting

Hosting is always available (decision 4). Every call here acts on lobbies and factories **this program hosts**. Lobbies and factories are addressed by the same local ids as in section 14 (`lob_…`, `fac_…`, 7.3); the rules fingerprint appears only in body fields named `fingerprint`.

### 15.1 Writing terms, with a preview

`POST /api/v1/host/preview` (**S1**) takes a draft and changes nothing.

Draft:

```json
{
  "name": "My first lobby",
  "description": "Weekdays only.",
  "profile": "standard",
  "target": 50, "minimum": 30, "deadline_at": 1794528000, "on_shortfall": "cancel",
  "ready_window_ms": 60000, "signing_budget_ms": 600000, "step_timeout_ms": 60000,
  "lifetime_blocks": 4752, "winddown_blocks": 432,
  "channel_sat": 500000, "tree_feerate_sat_per_kvb": 100,
  "shape": "default",
  "joining_fee_sat": { "now": 1000, "min": 500, "max": 1500 },
  "fee_base_msat": { "now": 1000, "min": 1000, "max": 1000 },
  "fee_ppm": { "now": 500, "min": 300, "max": 800 },
  "listed": true,
  "switches": { "names": false, "chat": false, "rule_requests": false },
  "reserved": { "spare_liquidity_sat": null, "receiving_room_fee_ppm": null, "admission": null, "newcomer_seats_pct": null, "invitation_only": null, "move_window": null }
}
```

Answer:

```json
{
  "draft_digest": "…",
  "as_members_see_it": { "...": "a terms object (13.3), fingerprint null, signatures_checked false" },
  "funding_at_minimum_sat": 22500000,
  "funding_at_target_sat": 37500000,
  "chain_fee_estimate_sat": 1000,
  "wallet_free_sat": 42000000,
  "set_aside_elsewhere_sat": 0,
  "covers": { "minimum": true, "target": true },
  "dates": [ { "...": "dates (7.2): lobby_starts_by, move_window_opens, factory_ends" } ],
  "host_deadlines": [ { "...": "dates: host_fund_by, host_online_for_try" } ],
  "problems": [ { "field": "/target", "code": "target_below_minimum" } ],
  "warnings": [ { "field": "/tree_feerate_sat_per_kvb", "code": "host_rate_too_low", "minimum_sat_per_kvb": 100, "offered_sat_per_kvb": 99 } ],
  "can_open": false,
  "cannot_open_because": ["funds_short"]
}
```

| `problems[].code` | Meaning |
|---|---|
| `name_missing`, `deadline_missing`, `deadline_past` | |
| `minimum_too_small`, `target_below_minimum`, `target_too_large` | Bounds of `terms.md` section 3 |
| `channel_too_small`, `life_too_short`, `budget_below_step` | |
| `range_inverted`, `now_outside_range` | |
| `shape_invalid` | The shape table fails `terms.md` section 4.3 for some member count |
| `profile_not_in_slice` | Slice 1 accepts Standard only |
| `on_shortfall_not_in_slice` | Slice 1 accepts `cancel` only |
| `reserved_term_set` | A `reserved` field is not `null` |

`warnings`: what the host should know before opening; a warning never makes `can_open` false. Two codes. `host_rate_too_low`: the draft's exit fee rate is under the join rule's minimum (`terms.md` 9), so no member's app would join, with both rates. And `claim_delay_out_of_bounds` (2026-12-29), on `/claim_delay_blocks`: the claim delay is outside its bounds (`terms.md` 9), with `bound_blocks` and `offered_blocks`; the same consequence. So a milestone build can answer `can_open: true` beside it, and open a lobby no member's app joins: that is what the hostile tests need, and no release build reaches it, since it refuses the field. `[]` when there is none, and when no terms could be made.

`claim_delay_blocks` in the draft and in the `outer` object is the claim delay D (`terms.md` term 44; D-cdelay-9). In the `outer` object it is `null` when the terms have none (every lobby of this release). In the draft it is optional and exists only in a milestone build; a release build refuses a draft that has it (`bad_terms`).

`cannot_open_because`: `problems`, `funds_short` (counting what other hosted lobbies have set aside, `set_aside_elsewhere_sat`), `no_wallet`, `coins_unknown` (the coin list cannot be read yet, 11.2 `coins`), `chain_in_doubt`, `lobby_limit_reached` (`max_hosted`, 14.4), `exit_slots_full` (S1.5, INTERIM: no exit slot is free, 14.4), `host_node_missing` (1.0.0, once payments need the host's Lightning node; not in Slice 1). Draft 4's `already_hosting` is withdrawn (owner decision 16b).


`shape`: `default` lets the program choose shapes by `terms.md` section 4 and the scale-check rules (`DESIGN.md` section 7); an explicit table is accepted in the same form as `outer.shape`.

### 15.2 Opening, running and ending a lobby

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `POST /api/v1/host/lobbies` | S1 | `{ "request_id", "draft": {…}, "draft_digest": "…", "confirm_funding_sat": 37500000, "passphrase": "…" }`. **The passphrase in the request** (4.8, kind A) | `201`, the host's lobby object (15.3). The program signs the outer rules and current values version 1, saves them (`lobby_opened`, with the set-aside amount, 7.5) and starts answering `hello`. Opening sets aside the most the funding can pay to the factory: its amount at the member count, from the minimum to the target, that needs the most (the target for every shape so far, so the preview's `funding_at_target_sat`), plus the network fee, which is paid on top. It is the host's consent to spend up to that amount when the start rule is met | `draft_changed` (the draft does not match the digest that was previewed), `confirm_mismatch` (`confirm_funding_sat` is not the preview's `funding_at_target_sat`), `wrong_passphrase`, `rate_limited`, every `cannot_open_because` value |
| `GET /api/v1/host/lobbies` | S1 | `?state=open\|funding\|running\|ended&cursor` | Page of host lobby rows | |
| `GET /api/v1/host/lobbies/{id}` | S1 | | 15.3 | `not_found`, `not_host` |
| `POST /api/v1/host/lobbies/{id}/start` | S1 | `{ "request_id", "confirm_funding_max_sat": 37500000 }`. **Fresh sign-in** (4.8). An **early** start only (below) | `202`, `stage: "ready_check"` | `below_minimum` (`params.ready`, `params.minimum`), `not_open`, `funds_short`, `coins_unknown`, `chain_in_doubt`, `paused`, `confirm_mismatch`, `fresh_sign_in_needed` |
| `POST /api/v1/host/lobbies/{id}/cancel` | S1 | `{ "request_id" }` | `202`, `stage: "cancelled"`; set-aside funds are free again | `too_late` (signing has begun: a round runs to its end within its budget; the host cannot take back what members signed) |
| `POST /api/v1/host/lobbies/{id}/values` | 1.0.0 | `{ "request_id", "based_on_version": 3, "values": { "joining_fee_sat": 1200 } }` | The lobby, with the new current version, signed and sent to every seat | `frozen`, `outside_range`, `changed_elsewhere` |
| `DELETE /api/v1/host/lobbies/{id}/seats/{seat}` | S1 (**provisional**, 2.1) | `{ "request_id", "confirm_seat": "<the seat>", "reason": "…" }` in body. Fresh sign-in (4.8, kind B) | `202`; the seat goes to state 6, "removed" (`messages.md`), the member is told through `lobby_status`, and, once standby seats have their messages, the first standby takes the place | `frozen` (no removal after the ready check, critique H.3), `not_host`, `confirm_mismatch`, `fresh_sign_in_needed` |
| `POST /api/v1/host/lobbies/{id}/invitations` | 1.0.0 | `{ "expires_at": … }` | `{ "text": "…", "qr_svg_data": "…" }`: the link and the QR's contents. Their exact form and expiry are **(open)** | `not_host` |
| `GET /api/v1/host/lobbies/{id}/requests` | 1.0.0 | `?cursor` | Page of `{ "id", "who": { "kind": "temporary"\|"nostr_key", "label" }, "asked_at", "note": { "text", "by": "you" } }` | |
| `POST /api/v1/host/lobbies/{id}/requests/{rid}/approve` | 1.0.0 | `{}` | `204` | `not_waiting` |
| `POST /api/v1/host/lobbies/{id}/requests/{rid}/refuse` | 1.0.0 | `{ "reason": "…" }` | `204` | |
| `PUT /api/v1/host/lists` | 1.0.0 | `{ "always_allow": ["key"], "always_refuse": ["key"] }` | The lists | |
| `PUT /api/v1/host/notes/{key}` | 1.0.0 | `{ "text": "…" }` (kept on this machine only) | | |

Join requests need admission by approval, which has no protocol messages yet (`messages.md` section 9: "Invitations, identities … no messages yet"). The calls are fixed now; they work once the protocol has them **(open)**.

**Starting** (review gap G2). The host's program applies the start rule **by itself** (`LOBBY.md`, "Start rule"; `messages.md` 6.8, "sent when the start rule is met"), with no call from the interface:

| Situation | What the host's program does |
|---|---|
| Ready seats reach the target | Runs the ready check at once |
| The deadline arrives with at least the minimum ready | Runs the ready check at the deadline |
| The deadline arrives below the minimum | Cancels the lobby (`cancel` reason 1; `on_shortfall` is `cancel` only in Slice 1) and frees the set-aside funds |
| The person presses Start, with at least the minimum ready, before the target and the deadline | Runs the ready check now (`POST …/start`, an early start; attention `host_can_start` says it is possible) |
| Pause is on | Runs no ready check, by the rule or by `start`; at the deadline the lobby is cancelled (11.3) |
| The chain view is in doubt at the moment the rule is met | Waits; runs the check as soon as the view is trusted, or cancels at the deadline if it never is |

The automatic start needs no fresh sign-in: the person consented to the spend, with its amount echoed, when opening. After a ready check that does not lead to a start, the lobby returns to Open and the same rule applies again (`messages.md` 6.9). A host never signs funding before every member's signed tree is complete and verified (H1). The ready check is followed by signing and funding by themselves, shown in `stage`, `round` and `funding`.

**Funding is automatic** (owner decision 16a). Once the host's H1 check passes, the program broadcasts the funding transaction itself, with no call and no question: the consent was given at opening (the amount echoed) and at the start. This is the default, and on test networks the only behaviour; before real money it becomes a setting (1.0.0, section 20) whose default stays automatic. This is composite 12.1's AUTO. CONFIRM is a setting there (`host_funding`, 14.3), and its API confirmation call is 1.0.0. The host's program has no signing gate (14.3, "The host").

### 15.3 The host's lobby object

```json
{
  "id": "lob_4c08",
  "fingerprint": "4c08…(64 hex)",
  "name": { "text": "My first lobby", "by": "you", "checked": false },
  "stage": "open",
  "terms": { "...": "13.3, as signed" },
  "counts": { "joined": 22, "ready": 22, "locked": 0 },
  "can_start_now": false,
  "start_blocked_by": ["below_minimum"],
  "funding": { "needed_at_minimum_sat": 22500000, "needed_at_target_sat": 37500000, "set_aside_sat": 37500000, "wallet_free_sat": 4500000 },
  "seats": [ { "seat": "a19c…", "name": { "text": "Fig-12", "by": "member", "checked": false }, "state": "ready", "joined_at": … } ],
  "round": { "state": "collecting_nonces", "attempt": 1, "answered": 20, "of": 22, "silent": 2 },
  "listing": { "published": ["direct_query"], "renew_by": null },
  "accountability": { "...": "14.6" },
  "funding_tx": null,
  "factory_id": null
}
```

- `round.state` (host, `signing-round.md` section 7): `collecting_nonces`, `collecting_signatures`, `tier_result`, `complete`, `collecting_acks`, `funding`, `funded`, `failed` (with `params.silent`, `params.invalid` and, from draft 5, `params.refused` counts; the host's claim that a member was silent is shown as a claim only, threat model 2.1).
- `seats[].state` uses the seat values of 14.1 from the host's side, plus **`refused`** (draft 5): the member refused at its own check. It also adds **`locked`** (after review H2): the member's signing gate is closed and it sent `unready` reason 3 (14.3, rule 3). `locked` is neither a refusal nor a fault: the seat is out of the count and may ready again. The host's `counts` gain `locked`. `seats[].can_remove` is `true` before the ready check (15.2, provisional S1).
- **A refusal is shown as a refusal, with its condition and both values** (draft 5, gap 4; owner: the host must see that a member refused, and on which condition, not only that it left). A refused seat carries `refusal`:

```json
{ "seat": "c03e…", "name": { "text": "Kiwi-7", "by": "member", "checked": false }, "state": "refused",
  "refusal": { "at_stage": "signing", "which": "conditions", "condition": "members", "yours": 30, "offered": 22,
               "protocol_reason": 9, "signed": true, "at": 1794434410, "activity_id": "act_1190" } }
```

| Field | Values |
|---|---|
| `at_stage` | `open` (`leave` reason 1 while Open), `ready_check` (`unready` or `leave` reason 1 during a check), `signing` (`round_abort`) |
| `which` | `conditions` (`round_abort` reason 9; `unready` or `leave` reason 1), `safety_check` (reasons 1, 128 and 130), `fingerprint_differs` (reason 2), `output_in_use` (reasons 6 and 11), `not_my_current_key` (reason 12) |
| `condition`, `yours`, `offered` | The term, in 13.4's `rows[].term` names, and both values, from the member's refusal record when its message carries one (24.2 item 33); `offered` is filled from the host's own terms when the member names the term without the value. All three `null` when the member's program sent no record |
| `protocol_reason` | The code received (`messages.md` 6.5, 6.6, 7.9) |
| `signed` | `true` when the carrying message is signed by the member's contribution key (`round_abort` is; `leave` and `unready` are not) |
| `activity_id` | The host's activity entry for it |

  **The host's program MUST** give a seat `refused`, never `left`, for a `round_abort` with reason 1, 2, 6, 9, 11, 12, 128 or 130 and for an `unready` or `leave` with reason 1; save an activity entry for it (who decided: the member; the rule: its own conditions or safety check; the saved copy holds the values received); raise attention `member_refused` (11.4); and count it in `round.params.refused` when it ends an attempt. A seat stays `refused` only until it readies again or ends (review M3.2). Meanwhile it is not ready for the start rule, and `can_remove` is as for any seat. `round_abort` reasons 3, 4, 5 and 10 are not refusals and keep draft 4's counts (`silent`, `invalid`). Reason 129 (the member's watch budget, `messages.md` 7.9) is not a refusal of the host's terms either: the seat is counted as `silent` for that attempt and its `refusal` stays `null`. A `leave` reason 1 sent when a member stops following a lobby under its watch budget is shown like any `leave` reason 1 (owner decision of 2026-12-03 keeps reason 1 for it); the member's own `watch_dropped` item says why on its side. `unready` reason 3 gives `locked`. `unready` reason 4 (the member's watch budget) is not a refusal: the seat counts as `silent` and its `refusal` stays `null`. **The member's program SHOULD** send the refusal record for a `conditions` refusal once the protocol has it, for the failing condition only, and its join screen SHOULD say so ("If your app refuses, your host is told which limit and your value"). **The interface MUST** present the values as the member's statement ("A member refused: it wants at least 30 members; your lobby has 22"), never as a finding of the host's program.

  Rationale: a host learns which of its terms keeps members away, which is what makes lobbies form; the cost, one limit of one member reaching its host, is sent only for the condition that failed. Errors: none new. Example, after a failed attempt: `GET /api/v1/host/lobbies/lob_4c08` → `"round": { "state": "failed", "attempt": 1, "params": { "silent": 0, "invalid": 0, "refused": 1 } }` and the seat above.
- `standby` (understudies, **1.0.0**, owner decision 16e; 14.5): `null`, or `{ "waiting": 3, "seats": [ { "seat", "name", "since_at", "answered_ready_check" } ], "swaps": [ { "attempt", "out_seat", "in_seat", "why", "at" } ] }`, `why` being `no_show` or `dropped`. `null` in Slice 1 and until the protocol has the swap and receipt messages.
- `accountability`: 14.6, as members see it.
- `funding_tx`: `{ "txid", "state", "confirmations", "needed", "broadcast_at" }`.

### 15.4 Host factories, setup and earnings

| Call | Release | Notes |
|---|---|---|
| `GET /api/v1/host/factories` | 1.0.0 | The ladder: each factory with `state`, members, funds in it, next date. S1 shows the hosted factory through `GET /api/v1/factories/{id}` |
| `GET /api/v1/host/factories/{id}` | 1.0.0 | Members not moved, silent members, deadlines the host must meet (dates), funds, fee funds held ready, changes left |
| `POST /api/v1/host/factories/{id}/force-path` | 1.0.0 | `{ "seat", "preview_id", "confirm_cost_sat", "passphrase" }`. Preview first: `POST …/force-path/preview` gives cost and time. The passphrase in the request (4.8, kind A) |
| `POST /api/v1/host/factories/{id}/wind-down` | 1.0.0 | With rotation (M4) |
| `POST /api/v1/host/factories/{id}/force-close` | 1.0.0 | Preview, then `{ "preview_id", "confirm_cost_sat", "passphrase" }` (4.8, kind A) |
| `POST /api/v1/host/factories/{id}/recover/preview`, `POST …/recover`, `GET …/recover` | S1.5, INTERIM | The host's recovery: 15.6 |
| `POST /api/v1/host/factories/{id}/sell-room` | Later-1.0 reserved | Sales of receiving room |
| `GET /api/v1/host/earnings` | 1.0.0 | `?period=30d\|factory\|all`. Fees received, on-chain costs, idle funds. "Spare liquidity not yet sold" is a Later-1.0 field, `null` in the first milestone |
| `GET /api/v1/host/setup`, `PATCH /api/v1/host/setup` | 1.0.0 | Host name, publish record, contact address, funds limits (`max_per_factory_sat`, `max_total_sat`), public address, saved terms templates. The host key cannot change while a lobby or factory is open (`key_in_use`). Raising a funds limit or changing the key needs a fresh sign-in and the new values echoed (4.8) |
| `PUT /api/v1/host/node`, `POST /api/v1/host/node/test`, `DELETE /api/v1/host/node` | 1.0.0 | The host's Lightning node, under the rules of 15.5. Fresh sign-in. Not in Slice 1 |
| `PUT /api/v1/host/schedule` | later reserved | Open a lobby by itself on a schedule |
| `POST /api/v1/host/backup` | 1.0.0 | The host's own backup, as 12.6's export. The passphrase in the request (4.8, kind A) |

### 15.5 The host's Lightning node (1.0.0)

Draft 1 let any session point the program at any file and any address and then "test" it, which would send the file's bytes, a phrase file or the journal among them, to whoever runs that address (review F4). The rules now:

| Call | Request | Answer | Errors |
|---|---|---|---|
| `PUT /api/v1/host/node` | `{ "kind": "lnd"\|"cln", "address": "<host>:<port>", "confirm_address": "<the same>", "access_file": "<path>", "certificate_file": "<path>" }`. Fresh sign-in | `{ "kind", "address", "certificate_sha256", "access": "macaroon"\|"rune", "saved_at" }`. Neither file's contents ever reach the browser | `confirm_mismatch`, `bad_address`, `file_refused` (`params.reason`, below), `fresh_sign_in_needed` |
| `POST /api/v1/host/node/test` | `{ "confirm_address": "<the saved address>" }`. **No address and no path**: only the saved setting is used. Fresh sign-in | One entry each for `pay`, `hold`, `settle`, `cancel` | `no_node_saved`, `certificate_mismatch`, `confirm_mismatch` |
| `DELETE /api/v1/host/node` | `{ "confirm_address" }`. Fresh sign-in | `204` | |

- **Which files may be read.** Each path must resolve, after following links, to a **regular file** owned by the user and **outside the program's data folder** and outside the folder of the key file; it must be at most 16 KiB; and its contents must have the expected form: for `lnd`, a binary macaroon (version byte 2) and a PEM certificate; for `cln`, a rune in base64url and a PEM certificate. Otherwise `file_refused`, with `params.reason` one of `not_regular`, `inside_data_folder`, `too_large`, `wrong_form`, `not_owner`. The file is read when the setting is saved; its contents are kept in memory only and re-read at unlock. **Every read, the first and each re-read, runs every check again** (review residual of F4), and checks the file it actually opened: the path is resolved once (following links, as above), the resolved path is opened without following a final link (for example `O_NOFOLLOW` on POSIX), and owner, type and size are taken from the open descriptor (`fstat`, or its Windows equivalent), so a link swapped in after the check is never read.
- **Where the credential may go.** Only to the saved address, and only after a TLS handshake whose server certificate is exactly the one in the saved `certificate_file` (pinned by its SHA-256). A handshake that fails the pin sends nothing and answers `certificate_mismatch`. So the credential never reaches any address the person did not confirm with a fresh sign-in, and never a server that cannot prove it is that node.
- **No other call reads a path.** `POST /api/v1/discovery/query` and `POST /api/v1/settings/connections/servers` take an address, never a path, and send no stored credential to it: a discovery query is a BOLT 8 handshake and lobby messages (`discovery.md`), a chain-server check is a public request. Both reveal this machine's network address to the address given, as the interface says (section 21).

### 15.6 Recovering a hosted factory (S1.5, INTERIM)

[MILESTONE-ONLY] MT-29, The host's INTERIM recovery (P5) by host-only timeout. Here: 15.6, the host's INTERIM recovery calls (and the INTERIM exit slots of 14.4). Real 1.0: the design-2 host recovery: closes, rotation and forced exits, then sweeping its commitment outputs and the spare before E (E-5, open point 40). Designed: `spec/exit.md` 7.4.

**INTERIM.** Every call, object and value of this section exists only while the host's tree carries the host-only timeout leaves of `spec/exit.md` 3.2, and is removed at the re-import of #508 (`spec/exit.md` 6.8, open point 40). Under design 2 there is no timeout to recover by: the end pays the members. The program answers `payout_tree` for any factory whose held tree is not INTERIM, and the interface MUST NOT say that coins come back automatically at the end for such a factory.

The host's recovery of a factory is the exit engine's (`spec/exit.md` 6.8, "The host's recovery in the program"). It starts **by itself** at `auto_from_height` (E − 5 − A), or at once when a member's publication puts a tree transaction on chain; the calls below let the host start it earlier, after a preview, and release outputs held below every server's fee floor. Starting it **ends the factory for every member and cannot be undone**.

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `POST /api/v1/host/factories/{id}/recover/preview` | S1.5 | `{}`; after a start, optionally `{ "fee_rate_sat_per_kvb" }` for a release (below) | `recover_preview` | `not_host_factory`, `not_live`, `no_recovery_plan`, `payout_tree`, `chain_in_doubt`, `nothing_to_recover`, `not_yet`, `member_owed`, `bad_value` |
| `POST /api/v1/host/factories/{id}/recover` | S1.5 | `{ "request_id", "preview_id", "confirm": "recover", "confirm_back_sat", "passphrase": "…" }` (4.8, kind A) | `202`, `recover_progress` | `preview_expired`, `confirm_mismatch`, `wrong_passphrase`, `chain_in_doubt`, `member_owed`, `payout_tree`, `not_yet`, `nothing_to_recover` |
| `GET /api/v1/host/factories/{id}/recover` | S1.5 | | `recover_progress` | `not_recovering` |

These calls are in Slice 1.5 although the rest of `/api/v1/host/factories/` is 1.0.0. The path is the host's, as `force-path` and `force-close` are (15.4), so the call cannot reach a member's factory.

**`recover_preview`:**

```json
{
  "preview_id": "pv_…",
  "tip": 333900,
  "ends_factory_for_members": true,
  "destination": { "address": "tb1p…", "wallet_index": 7, "reserved": false },
  "fee_rate_sat_per_kvb": 100,
  "transactions": [
    { "kind": "tree", "txid": "…", "spends": ["<funding>:0"], "valid_from_tip": 333900,
      "vsize": 167, "fee_sat": 17, "fee_paid": "prepaid_in_tree", "anchor_sat": 240, "anchor": "left_on_chain" },
    { "kind": "sweep", "txid": "…", "spends": ["<kickoff>:0", "<kickoff>:1"],
      "amount_in_sat": 82554, "valid_from_tip": 333970, "mined_from_block": 333971,
      "vsize": 260, "fee_sat": 26, "out_sat": 82528 }
  ],
  "held": [ { "outpoint": "…", "why": "member_owed", "members": [3] } ],
  "releases": [],
  "factory_amount_sat": 82811,
  "back_sat": 82528,
  "fees_sat": 43,
  "left_on_chain_sat": 240,
  "assumes": "no member publishes a path before these heights, and the program runs unlocked at each height",
  "expires_at": 1796000000
}
```

- `transactions` is the schedule the engine would follow if nothing else happens on chain (`spec/exit.md` 6.8, "The preview"): the root kickoff first while the funding is unspent, then every sweep in the order and grouping the engine will use, one sweep per tip for every output due at that tip. `valid_from_tip` is the first tip at which the transaction is accepted into a mempool, `mined_from_block` the first block that can hold it (`spec/exit.md` 3.2).
- `txid` is the transaction id, not the witness id. A sweep signed later with the same inputs, output, rate and lock time has the same txid.
- `held` lists the outputs the recovery will not sweep, each with `why`: `member_owed` (`members`: the owed members below), `watch_failed`, `spent_elsewhere`, `below_floor` (held after two fee retirements, `spec/exit.md` 6.8), `no_host_leaf` (a channel output whose script is not its leaf's spending script, so it has no host path: `spec/exit.md` 6.8, D35), or `fee_share` (a held output whose re-made sweep at this preview's rate would break the signer's 5% fee share or 330-sat output; it is not released).
- `releases` (after a start only) lists the `below_floor` outpoints this preview's confirm would release, with their re-made sweeps in `transactions` at `fee_rate_sat_per_kvb`.
- `destination.reserved` is `false` until the factory's first sweep is about to be signed: the preview shows the index the take would use now, the lowest index handed back by an earlier recovery if there is one, else the receive mark's next index (`storage-encryption.md` 10.5; `spec/exit.md` 6.8), **without taking it**. Once taken it is the index saved in `exit_destination`, and `reserved` is `true`.
- `back_sat` is what comes back to the wallet by the schedule; `fees_sat` the fees it pays, the kickoff's prepaid fee included; `left_on_chain_sat` the anchors left unspent. `factory_amount_sat` = `back_sat` + `fees_sat` + `left_on_chain_sat` + the outputs held.
- `assumes` says the schedule is a forecast for anything not yet valid: if a member publishes its path, the program is stopped or locked at a due height, or another receive address is taken before the first sweep (so the destination moves), the engine sweeps what is then due, and the grouping, the destination and so the txids can differ. The progress object shows what was done.

**What the confirm does.** In one journal batch: the preview id saved as spent (7.5), the `request_id` (7.4), `exit_plan` again if the owed snapshot changed, and `exit_started` with reason `host_recover` and the rate. It takes **no** destination index: that is taken in its own batch just before the first sweep is signed (`spec/exit.md` 6.8). Then the engine broadcasts the root kickoff. Every later sweep is the automatic path, under the same rules. **"Broadcasts what was previewed"** holds as: every transaction broadcast has a txid the preview listed, as long as the chain did what the preview assumed and the program ran unlocked at each due height. It is not a byte-for-byte promise, because sweeps are signed when due.

**The preview is bound** to the plan's digest (the owed snapshot and the derived profile included), the tip it was computed at, the destination index it showed, the receive mark and the list of handed-back indexes at preview time, and the fee rate. The confirm MUST answer `preview_expired`, and do nothing, when the preview is older than 10 minutes (7.4), already spent, a newer `exit_plan` exists, a new tip changes the schedule's first transaction, or the receive mark or the handed-back list has changed since the preview (an address was handed out, for example by `POST /api/v1/wallet/address`, or a recovery took or handed back an index); the next preview shows the new index. `confirm_back_sat` MUST equal the preview's `back_sat`, else `confirm_mismatch`.

**Errors, one state each** (409 unless marked):
- `not_host_factory` (404): no factory this program hosts has that id.
- `not_live`: the factory is not `live` (awaiting funding, abandoned, dead, or `funding_reorganised`).
- `no_recovery_plan`: the factory has no `exit_plan` (it went live before Slice 1.5's recovery; a factory funded since cannot lack one, `spec/exit.md` 6.8 "Slots and the plan before funding"). Such a factory is recovered by hand.
- `payout_tree`: the profile derived from the held tree's bytes is not INTERIM.
- `chain_in_doubt`: the engine has no counted tip, or a watch it needs is pending.
- `nothing_to_recover`: the recovery has ended, or every output is spent or settled.
- `not_yet` (`params.first_valid_height` and `params.progress`, a `recover_progress`): the recovery has started (by an earlier call or by itself), nothing is held below the floor, and no output is due now, so the call would add nothing.
- `member_owed` (`params.members`): every output still to recover has an owed member below. If only some do, the call succeeds and lists the rest in `held`.
- `bad_value` (400, `field` `/fee_rate_sat_per_kvb`): a rate given before the start, below the rate saved in `exit_started`, or above the signer's sweep ceiling (`docs/notes/signer.md`, `host_sweep`).
- `not_recovering` (`GET`): no recovery has started.

**The release path.** After a start, a preview with outputs held `below_floor` lists them in `releases`; its confirm (kind A, the same echo) saves `exit_release` (the outpoints and the confirmed rate) in one batch with the spent preview id and the `request_id`, and the engine offers them again at the next synced tip at that rate. A restart rebuilds released sweeps at the rate saved in `exit_release`. A release at the same rate holds again after two more fee retirements, so when `host_sweep_below_floor` came from a server's floor above the wallet rate the interface SHOULD offer a higher rate.

**`recover_progress`** uses 16.3's step states, with kinds `tree` and `sweep` only:

```json
{ "started_height": 333900, "started_by": "host",
  "steps": [ { "kind": "sweep", "txid": "…", "spends": ["…"], "state": "sent",
               "sweep_done": null, "wait": { "...": "a date, kind recover_step_due" } } ],
  "back_sat_so_far": 0, "fees_sat_so_far": 17,
  "held": [], "first_valid_height": 333970,
  "done": false, "ended_how": null }
```

- `started_by`: `host` (the call) or `automatic` (`spec/exit.md` 6.8, "The automatic start").
- `steps[].state`: `pending`, `waiting`, `due`, `sent`, `confirmed`, `buried` (16.3). `sweep_done`: `null`, `settled`, `dead`, `retired`.
- `first_valid_height`: the next height at which an output falls due, or `null`.
- `ended_how`: `null` until done, then `host_timeout_recovered` or `funding_spent_elsewhere` (16.1).

**In the factory object.** `host_view.recovery` (16.1) is `null` for a factory with no plan, else `{ "state": "planned"|"running"|"done", "auto_from_height", "progress": recover_progress|null }`. Each sweep appears in `GET /api/v1/wallet/transactions` with `kind: "host_recovery"` (18). Activity (19): `host_recovery_started` (`params.started_by`), `host_recovery_swept` (`txid`, `amount_sat`), `host_recovery_done` (`ended_how`). Attention (11.4): `host_sweep_below_floor`, `host_recovery_held`, `host_recovery_unplanned`.

**While locked** no engine runs (4.7): the recovery runs whenever the program is unlocked, signed out included, and resumes at the first unlock after a start. The lock's answer lists the factories whose recovery is planned or running (4.5, `host_recovery_pending`).

**The interface MUST**, before a start, show on the hosted factory "Coins come back automatically from block X (about <date>) while the program is unlocked" and a "Recover now" action, which opens the preview: each transaction, its heights and fees, the total back, the address, and the sentence "This ends the factory for every member. It cannot be undone." It then asks for the passphrase and shows the progress. Its words never use "staking" and promise nothing for a design-2 factory.

**Rationale.** A preview, then a kind-A confirm with an echo, as for every call that spends or cannot be undone (4.8); the binding to the receive mark makes a preview that showed an address another call has since taken expire, rather than pay an address the person was not shown. The automatic start needs no call because nobody is owed in an INTERIM factory and nothing is gained by waiting past E − 5 − A.

**Example.**

```
POST /api/v1/host/factories/fac_2d91/recover
{ "request_id": "…", "preview_id": "pv_…", "confirm": "recover", "confirm_back_sat": 82528, "passphrase": "…" }
202 { "started_height": 333900, "started_by": "host", "steps": [ { "kind": "tree", "txid": "…", "state": "sent", … } ], … }
```

### 15.7 A stuck funding (S1.5)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Owner decision 17c; `spec/safety-rule.md` H16; `docs/notes/stuck-funding.md`. The funding stays version 2 and is never replaced by fee (its txid is fixed by the signed tree); a stuck funding is helped only by a child (CPFP) on its **speed-up handle**: a host-keyed P2TR output that only the host's wallet can spend, so nobody else can attach a child to it. On a version-2 funding that output is the change: a separate output could be no smaller than the change's dust floor (330 sat), so it fits exactly when change does.

**A handle is change that can pay a child** (review B of #156, M-1). The child spends the change whole, one input to one P2TR output by the key path (111 vB), and must lift the funding and itself together to the funding's **fee ceiling** (ten times the funding's rate, the most the host's wallet accepts paying for this funding), keeping an output of at least 330 sat. So the change is a handle only from

    least = 330 + max(0, ⌈ceiling × (funding vsize + 111) / 1000⌉ − funding fee)

(`gzt_funding_handle_min`; at 0.1 sat/vB with one input: 330 + 265 − 16 = 579 sat). Change below it is still the host's change, but it is no handle: `speed_up.handle` is `"none"` and the warning applies.

**The setting.** `speed_up_output`, host only, never in the terms and never sent to members:

| Value | Meaning |
|---|---|
| `auto` (default) | A handle is wanted at a funding rate up to 1 sat/vB (1,000 sat/kvB) |
| `always` | A handle is wanted at every rate |
| `never` | No handle is wanted |

Every plan prefers change (another coin is taken for it when one can). When a handle is wanted, the plan first looks for change of at least `least` (taking another coin for it when one can); when the coins cannot leave one, the plan is made without a handle and **warned about, never refused**, under every value (owner decision 17c: "warns", never blocks; review B of #156, M-2). The funds check answers `funds_short` only when the coins cannot pay the funding at all. An unknown value is read as `always` (fail closed: a handle wanted, and so the warning). It is shown in `GET /api/v1/host/setup` as `speed_up_output` and set with `PUT /api/v1/host/setup` (`{ "based_on_version", "speed_up_output" }`; no fresh sign-in: it moves no coin, and a funding without a handle is the host's own risk). It takes effect at the next plan.

**The funding's `speed_up`** in the host's lobby object (15.3), once a plan exists: `{ "handle": "change" | "none", "warning": null | { "code": "no_speed_up_handle", "blocks": M, "text" } }`. The warning is given when the funding has no handle and either one was wanted (the setting above) or its rate is at most twice the higher of the relay floor (0.1 sat/vB) and the chain servers' current minimum fee (`/v1/fees/recommended`, `minimumFee`; the higher of the servers' answers; a server without the route is not counted). Its text: "This funding can't be sped up if it gets stuck. If it doesn't confirm within M blocks, the lobby ends and the members are released. The coins stay yours." M is the funding deadline's length (36 blocks). **It never blocks.**

**Speed up.** CPFP only; the funding is never replaced.

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `POST /api/v1/host/lobbies/{id}/speed-up/preview` | S1.5 | `{ "fee_rate_sat_per_kvb" }`: the child's rate | `{ "preview_id", "spends": "change", "child_vsize", "child_fee_sat", "package_rate_sat_per_kvb", "expires_at" }` | `not_waiting` (no funding broadcast and unconfirmed), `no_speed_up_handle`, `chain_in_doubt`, `bad_value` |
| `POST /api/v1/host/lobbies/{id}/speed-up` | S1.5 | `{ "request_id", "preview_id", "confirm_fee_sat" }` (kind B: it pays a fee) | `202`; the child is sent with the funding as one package (`POST /txs/package`), else alone | `preview_expired`, `confirm_mismatch`, `not_waiting`, `no_speed_up_handle` |

The child spends the handle whole back to the wallet's own change chain. While a child on the handle is waiting, the funding deadline's spend-back (`exit.md` 5.7) still spends funding input 0 and does not count the child: the child falls out with the funding it spent (open, `docs/notes/stuck-funding.md` 7).

**The waiting status** (`waiting`), in the host's and every member's lobby object while the funding is broadcast and not buried: `{ "waited_blocks": N, "ends_in_blocks": M, "level": "normal" | "amber" | "red" }`. N counts from the tip at the acknowledgement, M to the funding deadline (that tip plus 36). Red when M is 6 or fewer; else amber when N is more than 6; else normal. The host reads "Funding not confirmed: waited N blocks; the lobby ends in M blocks if it doesn't confirm"; a member reads "The host's funding is waiting; you are released automatically in M blocks", with no button. A member's checks never read the funding's other outputs (`safety-rule.md` C1).

**In this release** the setting is the program's option `--speed-up-output`; the handle and its least change, the preference for change, the warning (written to the log as `funding-warning`) and the servers' minimum fee are built, and the waiting rule is the funding engine's (`gz_fund_wait_level`). The calls and fields of this section are not wired yet: they answer `not_in_this_release` (`params.release = "1.5"`) until they are.

---

## 16. Factories

### 16.1 The factory object

`GET /api/v1/factories` (**S1**): every factory this program is in or hosts, live and past, newest first, paged (`?show=all|watched&cursor&limit`; `watched`: only the factories 11.2 counts as watched). `GET /api/v1/factories/{id}` (**S1**):

```json
{
  "id": "fac_2d91",
  "fingerprint": "2d91…(64 hex)",
  "lobby_id": "lob_2d91",
  "name": { "text": "Tomato Garden, factory 12", "by": "host", "checked": false },
  "role": "member",
  "state": "live",
  "host": { "key": "02…", "alias": { "text": "Tomato Garden", "by": "host", "checked": false }, "link": "connected", "last_heard_at": 1794434390 },
  "members": 50,
  "terms": { "...": "13.3, frozen" },
  "saved_copy_activity_id": "act_1001",
  "funding": { "txid": "…", "vout": 0, "amount_sat": 37500000, "state": "buried", "confirmations": 1006, "needed": 3, "height": 329431 },
  "tree": {
    "depth": 2,
    "levels": [ { "kind": "fixed", "width": 4 }, { "kind": "fixed", "width": 2 } ],
    "path": [ { "level": 1, "index": 1, "of": 4, "members_below": 13 }, { "level": 2, "index": 0, "of": 2, "members_below": 1 } ],
    "leaf": "one_member"
  },
  "channel": { "capacity_sat": 500000, "balance_sat": 182400, "receivable_sat": 317600, "covered_sat": null },
  "channels": null,
  "dates": [ { "...": "dates (7.2): open_app_by, move_window_opens, move_by, start_leaving_by, factory_ends" } ],
  "exit": { "amount_sat_estimate": 181200, "fee_sat_estimate": 1200, "blocks": 66, "transactions": 5, "needs": ["app_running", "fee_coins"], "fee_paid_from": "anchors" },
  "exit_cost": { "...": "14.1's exit_cost, with now" },
  "exit_progress": null,
  "move": null,
  "unfinished_round": null,
  "trouble": [],
  "host_view": null
}
```

**`state`**

| Value | Meaning | Release |
|---|---|---|
| `awaiting_funding` | Signed; the funding is not buried yet. Not live: no paying or receiving (C11) | S1 |
| `live` | The funding is buried to `needed` confirmations as seen by two servers, and the app holds the whole signed tree | S1 |
| `funding_reorganised` | Was live; the funding was un-confirmed by a reorganisation. Signing stopped until it is buried again | S1 (value) |
| `abandoned` | Never funded in time, the result never came, or its seat was lost at a restore from the words; nothing owed. Carries `still_watched` (below) | S1 |
| `dead` | Can never be funded | S1 |
| `restoring_unconfirmed` | From a backup; waiting for current data. Balance not confirmed | 1.0.0 |
| `winding_down` | The move window is open or near | 1.0.0 |
| `host_not_answering` | | 1.0.0 |
| `moving` | A move try is under way | 1.0.0 |
| `move_unfinished` | A move try's signatures went out and no result came back | 1.0.0 |
| `left_behind` | The group moved on without this member | 1.0.0 |
| `exiting` | Leaving alone, step by step | 1.0.0 |
| `closing` | A cooperative close this member signed (or, for the host, proposed) is out: payments paused until it is buried or dead (`close.md` 7). Carries `close` | The cooperative close piece |
| `ended` | Over. `ended_how`: `all_signed_close` (the cooperative close, buried at depth B, `close.md` 8), `moved`, `left_alone`, `host_timeout` (a **member's** factory whose outputs the host took by its timeout, Slice 1's signet recovery included, `safety-rule.md` section 12 point 2), `host_timeout_recovered` (the **host's** factory, recovered by its own timeout sweeps, 15.6; S1.5, INTERIM), `funding_spent_elsewhere` (the host's factory, whose funding output was spent by something other than the root kickoff and buried; S1.5), `forced_by_host`, `void_funding` (a funding input of a live factory spent elsewhere and buried, `spec/exit.md` 7 C-h; 1.0.0); design 2 (S4, 2026-12-08; `spec/exit.md` 6.8's enumeration): `paid_at_end_date`, `distribution_paid`, `host_commitment_after_end`, `penalty_taken`, `mixed` | S1 (`host_timeout`); S1.5 (`host_timeout_recovered`, `funding_spent_elsewhere`) |

- **`funding.needed`** (review gap G6): for a member, the larger of the program's floor and the member's `min_confirmations` **as copied at joining** (7.5). The floor is 3 blocks on signet, seen by both chain servers of the chain view (`safety-rule.md` section 12 point 3, **proposed, owner to confirm**, `OPEN-QUESTIONS.md` A4). For the host, which does not know members' conditions, the floor. `live` is reached at `needed`, never earlier.
- **`still_watched`** on `abandoned`: `true` while the member follows the lobby (`safety-rule.md` C7) and the funding could still appear and make the creation live (C11), that is until funding input 0 is spent elsewhere and buried (then `dead`), the factory goes live, or its funding is buried and it is `funded_not_live`; `false` once the wallet stopped following the lobby (`watch_dropped`), although its funding could still appear: nothing would be credited in it. The interface never says "over" or "ended" while it is `true`. It is part of what `watching.state` counts (11.2).
- **`exit_cost`** (OD-16 (b), 2026-12-16; display only): a member's factory while `live` carries 14.1's `exit_cost` object for its terms, with `now` at the current fee estimate when the program has one; `null` otherwise, and always for the host. The lobby's own object carries it too.
- **As the program builds it** (2026-12-24, job factview). Every factory comes from the journal: a scope is a factory once its funding engine saved a `funding_status` or `funding_signed` for it, or the node saved its close basis (`journal.md` 9.1). The list is rebuilt from the journal at every start and grows with each batch once it is durable, so a factory is never listed before its records are saved, and after a restart exactly the factories the journal holds are listed, with the same ids (D-factview-1). The chain facts (`confirmations`, `height`, the guard's word) are read from the funding engine at each call, never kept: `confirmations` is the tip less the funding's block plus one, and `null` until the chain has answered in this run (D-factview-2). The tree is the terms' shape for the factory's member count (`terms.md` 4.2); a member's `tree.path` is its place after the host's in the participant list, each entry `{ level, index, of, members_below }` root first down to its leaf (`members_below` 1), and only when its depth is the depth the member acked (`funding_status` field 24), else `null`. A factory's `factory_ends` is its E. Nothing secret is in it: no key, nonce, signature, transaction bytes or another member's data; the participants are counted, never listed. A locked wallet answers `423 wallet_locked` (4.7). Each change of a factory, and each chain answer that moves its state or confirmations, sends the `factory` event with its id (10.2).
- **When a factory stops being watched** (2026-12-26, job fact256, fix round; reworked 2026-12-27 after the two re-checks of #426, and again that day when #399 brought the duty's own function; D-fact256-8, D-fact256-11, D-fact256-12, D-fact256-17 to 19). Only when the watch duty really ends, and the node, not the list, says when that is. Two things must both hold. **(1) The node holds no watch duty for the factory.** The program asks the node at every call that reads the list (`gz_node_duties`): a member's channel of the factory with a breach in its table (`channel.md` 10.3b: a revoked commitment took the channel output, and no other spender of it is final, 6 deep), a released incoming payment whose claim is still owed, an exit started and not ended, a breach whose penalties are not all buried, a channel whose output is spent while the exit core's `gz_xd_duty` holds a duty on it. These are the node's own answers, from the table its penalties are sent from and from the holds the lock asks for (4.10); the list works out none of them itself. While the node names a factory it is watched, in `?show=watched`, counted in `factories_watched`, and its `state` is the funding's (`live`), never `ended`, **whatever its `exit_ended` says**. **(2) Its `exit_ended` is saved** (`journal.md` 9.1; `spec/exit.md` 6.8), and what it says decides what more is needed. With a value written when nothing of the factory is left that a channel's duty could be about, the record is enough: `all_signed_close` (6; `close.md` 8, "the watches end"), `void_funding` (14), `paid_at_end_date` (10), `distribution_paid` (11), `tree_path_done` (1), `host_timeout` (2), and the host's `host_recovered` (4) and `funding_spent` (5). **With a value that says the channel output was taken, the record is not enough.** The exit engine writes `forced_by_host` (9), `host_commitment_after_end` (12) and `mixed` (15) as soon as any other transaction has spent the member's channel output and is B (3) deep: it is told a txid and cannot tell the host's current commitment from a revoked one, while the channel answers a revoked one as a breach until another spender is 6 deep. For those three, and `penalty_taken` (13), `moved` (7) and `left_alone` (8) (no engine writes these three yet), the watch ends **only when the watch duty's own function says so for every channel of the factory** (`gz_xd_duty`, `core/exit/exit_drain.c`, piece S3-5; D-fact256-17). The node asks it for each of the member's channels whose output is reported spent, with what the member's own penalty file and commitments say took the output and how deep the newest agreed report has it: a commitment that is not revoked (the host's current one or the member's own), buried 6 deep, ends the duty; one not yet buried, a revoked commitment (its outputs are owed), and a spend the member's records do not explain hold it, and the node then names the factory as a duty under (1). Every depth is read afresh, so a reorganisation below the burial depth brings the watch back, and after a start the factory is watched until the chain has answered again. Without the node's word (no channel of the factory, no node running) such a factory stays watched. **A breach recorded in the channel's table always means watched**, its own penalties final or not (D-fact256-11). `unexplained_spend` (3), a value this build does not know, and an `exit_ended` that does not read end nothing: later, never sooner. When both hold, the factory's `state` is `ended` with its `ended_how` (a creation that is `dead` stays `dead`), it is no longer in `?show=watched`, and `factories_watched` goes down by one. A later funding record of the same scope with another funding txid is a new attempt and is watched again; a record of the same funding changes nothing. The locked watcher's bundle still lets a factory go at its `exit_ended` (`program/executor.c`, as on `main` before this change): that is the locked side, 4.7, and is not changed here.
- **No factory dropped in silence** (2026-12-26, job fact256; reworked in the fix round). The program holds every factory its journal has, live and past, for the wallet's whole life, and finds a record's factory through an index, so a start costs the same for each record however long the past is. Lobbies that are no factory yet (their terms alone) are kept 256 at a time, the least recently touched giving its place; none of them was ever listed. The list is **incomplete**, and says so, in three cases, the first that holds named in `incomplete_cause`:
  - `no_memory`: memory gave a factory's record no place. Until the list is rebuilt from the journal at the next start.
  - `unread_record`: a record of a kind that makes a factory (`funding_status`, `funding_signed`, the close basis) does not read. While the journal holds it.
  - `watched_bound`: more than 1,024 factories are watched. Every one is held, counted in `factories_watched` and answered by its id and in `?show=all`; `?show=watched` lists 1,024 of them and the page carries `left_out` (how many are not in that listing) and `watched` (how many are watched). **Which are left out** is one rule, from the journal's records alone, so a start gives the same: a factory's next date is its funding deadline while it awaits its funding, else its end E; the latest dates are left out first; of two with one date the older factory first; a date that is not known counts as the earliest. So the newest factory is never left out for being the newest. The state is worked out from what is held at each call, never saved: it clears by itself when the count is back at 1,024 or under (a watch that ends lowers it), and a start gives it again.
  Then the page carries `"incomplete": true` and `incomplete_cause`, and the status `watching.factories_incomplete: true` (11.2). All three fields are absent otherwise. The pass at each new block follows the watched factories only, at most 1,024 (the listed ones): a past factory's row no longer moves with the chain.
- **`?show=watched`** (D-fact256-3): only the factories 11.2 counts as watched (`awaiting_funding`, `live`, `funding_reorganised`, and `abandoned` with `still_watched`; never `ended` or `dead`), newest first, paged like the whole list; above 1,024 watched, the 1,024 most urgent (above). A cursor is a factory's id and is valid with either value. `?show=all` is the default. Any other value: `400 bad_value`, pointer `?show`; the values are this call's own, not the lobbies' (`fits` is refused here). The screens ask for `watched` with every page, and for the first page of the whole list for the past ones, so a live factory is shown however many newer past ones there are.
- **The list's row** (D-factview-4): `GET /factories` items carry `id`, `fingerprint`, `lobby_id`, `name`, `role`, `state`, `still_watched` (on `abandoned`), `host`, `members`, `funding` and `next_date` (a date, 7.2: the funding deadline while awaiting the funding, else `factory_ends`; `null` when neither is known); the object above has the rest.
- **`exit`** (1.0.0): `transactions` is the path's length n = d + 3 (`spec/exit.md` 4.2: d fixed kickoffs, the leaf kickoff, the leaf transaction, the commitment), counting steps already on chain; `blocks` is the lead E − `leave_by` (`spec/exit.md` 4.4). The example is depth 2 under T1 on signet: 5 transactions, 66 blocks (`spec/exit.md` 4.6; cross-spec review D9).
- **Slice 1 values** (review gap G5): `channel` is `null` (no channels); `exit` is `null` (nothing of the member's to take out); `exit_progress`, `move` are `null`; `dates` holds `factory_ends` and, while awaiting funding, `funding_deadline`; for the host, `host_view` holds the tree (below) and the funding.
- `funding.state`: `not_broadcast`, `broadcast`, `seen`, `confirming`, `buried`, `reorganised_away`, `input_spent_elsewhere` (`journal.md` record `funding_status`).
- `tree.levels[].kind` is always `fixed` in 1.0.0 (decision 9: advanceless). `timed` is a Later-1.0 value.
- `channels` is **Later-1.0 reserved**: several channels in one factory (decision 5). `null` in 1.0.0; `channel` holds the one channel. Slice 1 has no channels: `channel` is `null`.
- `covered_sat`: Later-1.0 reserved, `null`.
- `trouble[]`: `{ "code", "at", "params" }` with `code` `old_state_published` (`answer`: `sent`, `confirmed`, `buried`), `host_caught_cheating`, `branch_partly_on_chain`, `funding_reorganised`, `host_fault_evidence` (two values under one version, or a version after the freeze). Answering is not winning: `answer` says how far it got.
- `close` (the cooperative close piece; `close.md`): `null`, or `{ "state": "asked"|"signing"|"unfinished"|"held"|"broadcast"|"confirming"|"buried"|"dead", "amount_sat", "txid", "check_id", "proposed_at", "approval": "not_needed"|"needed"|"given"|"declined", "payments_paused": true|false }`. `amount_sat` is b, what the close pays this member (0: no output); for the host, `host_view.close` adds `{ "host_sat", "fee_sat", "members_ready", "members_not_ready": [ { "member", "reason" } ] }`.
- `unfinished_round`: `null`, or `{ "purpose": "start"\|"move", "sent_at", "last_heard_at", "checked_to_height", "both_outcomes_watched": true, "deadline": { a date }, "payments_paused": true }`.
- `host_view` (a factory this program hosts; then `channel` and `tree.path` are `null`): `{ "funded_sat", "members_online", "members_moved", "fee_funds_ready_sat", "deadlines": [ dates ], "tree": { "depth", "levels", "leaves", "leaf", "members" } }`. From S1.5 `host_view` also has `recovery` (15.6): `null` when the factory has no recovery plan, else `{ "state": "planned"|"running"|"done", "auto_from_height", "progress" }`. `host_view.tree` is the whole tree's shape, without any member's path, so the host's Slice 1 screen can show "the lobby, the tree and the confirmation" (`SLICES.md`; review gap G7).

### 16.2 Dates and "where this date comes from"

`GET /api/v1/factories/{id}/dates` (**S1** for `factory_ends` and `funding_deadline`; every other kind 1.0.0) returns the factory's dates in the shape of 7.2, with `provenance` filled. The interface's "Where this date comes from" link shows `source` and `provenance`. Example provenance for "start leaving alone by": `leaf_timeout_less_burial_exit_margin` (7.2) with the inputs `end_height`, `leaf_depth`, `burial`, `steps_missing`, `allowance` and `margins`: `leave_by` = H_leaf − (`burial` − 1) − `steps_missing`·`allowance` − `margins`, with H_leaf = `end_height` − 10·`leaf_depth` (`spec/exit.md` 4.4). `margins` includes the member's extra margin (20.2). The example of 7.2 gives 334,114 (cross-spec review D10).

`GET /api/v1/schedule` (1.0.0) gives every date across all factories, most urgent first, with `most_urgent` naming the one the home screen makes prominent.

### 16.3 Leaving alone

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `POST /api/v1/factories/{id}/leave-alone/preview` | 1.0.0 | `{}` | `{ "preview_id", "amount_sat_estimate", "fee_sat_estimate", "blocks", "done_by": { a date }, "destination": "this_wallet", "stops": ["payments"], "needs": ["app_running", "fee_coins"], "fee_coins_sat": 48000, "fee_cover": "enough"\|"short"\|"none", "cheaper_ways": ["move_with_host"], "close_held": true }`; `close_held` is present only while the member holds a fully signed cooperative close that is not buried (`spec/close.md` 8, A-L5): the close pays the same for no fee | `host_factory`, `already_exiting`, `wallet_restoring` |
| `POST /api/v1/factories/{id}/leave-alone` | 1.0.0 | `{ "request_id", "preview_id", "confirm": "leave_alone", "confirm_amount_sat_estimate", "insist"?, "passphrase": "…" }` (4.8, kind A); `insist: true` only after the preview showed `close_held` | `202`, `exit_progress` | `preview_expired`, `confirm_mismatch`, `chain_in_doubt`, `already_exiting`, `close_held` (409: a signed close is held and `insist` is not true), `wrong_passphrase` |
| `GET /api/v1/factories/{id}/leave-alone` | 1.0.0 | | `exit_progress`: `{ "started_height", "amount_sat", "fee_sat_so_far", "blocks_left", "steps": [ { "kind": "tree"\|"leaf_kickoff"\|"leaf"\|"channel"\|"sweep"\|"payout"\|"distribution", "state": "pending"\|"waiting"\|"due"\|"sent"\|"confirmed"\|"buried", "txid", "wait": { a date, kind leave_step_due } } ], "done": false }` | |

**The one list of step kinds and states** (`spec/exit.md` 2 cites it; cross-spec review D11). `kind`: `tree`, a fixed kickoff (the bundle's kind 1); `leaf_kickoff`, the leaf's kickoff (kind 2); `leaf`, the leaf transaction (kind 3); `channel`, the member's commitment (never in the bundle); `sweep`, the member's own sweeps and payment claims after the commitment; design 2 (S4, 2026-12-08; required by `spec/exit.md` 10.2): `payout`, a payout on a shared output (the bundle's kind 4), and `distribution`, the distribution transaction (kind 5). `state`: `pending`, the exit has not reached the step; `waiting`, reached, but its parent is not yet confirmed by any server, so it cannot be sent; `due`, its parent is confirmed and it is to be sent now; `sent`; `confirmed`; `buried`.

`fee_cover` is how the API reports "coins for fees": no reserve is required or recommended in 1.0.0 (decision 6), but leaving alone still pays fees. Its exact rule against `safety-rule.md` C3 is **(open; critique H.7)**.

### 16.3a Ending a held payout by choice (solo tree; 2026-12-17)

For a solo-tree factory (`spec/exit.md` 6.4a step 3, rule (iv), owner 2026-12-17). The wallet by itself spends on a payout at most L, the fee help preset's limit (20.1 `payout_fee_help`; 2026-12-20, [TENTATIVE, owner to confirm]; until then min(o(r), 25% of the member's output in it)), and nothing more by itself once a hold is live, bounded in total by the highest L it ever signed at; these calls are the person's only way to spend more. A host factory gets `host_factory`. Saved leaf-pair factories keep 16.3 and `exit_step_held_back`.

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `GET /api/v1/factories/{id}/exit/held` | The solo tree's code (solo-4) | | `{ "held": [ { "payout_txid", "kind": "tree"\|"channel"\|"distribution", "contest": "competitor"\|"occupant", "live": true\|false, "since_height", "held_until_sat_vb", "ordinary_fee_sat", "automatic_limit_sat", "automatic_most_sat", "chosen_most_sat", "you_get_sat": { "if_you_wait", "if_you_pay_now" } } ] }`; `automatic_most_sat` is H, the most any automatic child already signed can take; `chosen_most_sat` the highest amount the person confirmed (0 if none); `live` false means the history only (the conflict is gone); `you_get_sat` needs b (`gz_xe_set_owed`) and is `null` until the program tells it | `host_factory` |
| `POST /api/v1/factories/{id}/exit/end-hold/preview` | solo-4 | `{ "payout_txid" }` | `{ "preview_id", "payout_txid", "end_now_sat", "ordinary_fee_sat", "limit_sat", "possible", "over_fee_cap", "held_sat", "least_sat", "covered", "held_until_sat_vb", "estimate_sat_kvb", "servers", "expires_height", "plain": "…" }`. `end_now_sat` is the amount a confirm must name: Y, computed from the live conflicting package at this moment (`spec/exit.md` 6.4a step 3), the second highest of the values of the servers that report the same conflicting transaction, raised to `least_sat` when below it, or `null` when fewer than two fee servers answered; `held_sat` is the child the wallet already holds on the payout (0 none) and `least_sat` the least a new child may take, `held_sat` plus the relay increment on the payout and the child (1 with none held; fix round 3 of #350, review A RM3: a child below it could not replace the wallet's own); `covered` is true when the held child already pays Y: the plain text then says that no payment is needed, the wallet pushing that child every block, and that `end_now_sat` is offered only to replace it; `limit_sat` is 25% of the member's output in the payout; `possible` is the confirm's own judgement of `end_now_sat` (or, with no Y, of `least_sat`), so it is false exactly when a confirm of that amount would be refused `not_possible`, `confirm_mismatch` or `below_held`, and the plain text then says the hold cannot be ended now; `over_fee_cap` is true when the payout's fee plus Y is above the absolute fee cap (19.2), and the plain text then says to raise the cap first (fix round 1 of #350). The plain text states the wait first: "Held until fees fall to about Z sat/vB, at no cost to your balance. Or pay Y sat now from this payout." It adds that the payment may prove unnecessary if the holder drops its pin, and that an earlier child may be mined instead. It never names a number of days. Expires at the next block | `host_factory`, `not_held` (no live conflict on that payout now: fewer than two servers report the same conflicting transaction; the history alone is not a hold) |
| `POST /api/v1/factories/{id}/exit/end-hold` | solo-4 | `{ "request_id", "preview_id", "confirm": "end_hold", "confirm_amount_sat", "passphrase": "…" }` (4.8, kind A) | `202`, the payout's entry of `GET …/exit/held`. The wallet signs one child on that payout taking exactly `confirm_amount_sat` from the member's output (the anchor and the own output), raises `payout_hold` field 12 to it if higher and records the spend in `exit_spend` (`what` 5) in one batch before its first broadcast. A later confirm on the same payout replaces this one; the wallet never climbs past the highest amount confirmed by itself: if the holder raises its pin above it, the attention code returns and the person is asked again | `preview_expired`, `confirm_mismatch` (`confirm_amount_sat` is not the preview's `end_now_sat`; when the preview had no Y, any amount from 1 to `limit_sat` the person entered is accepted), `not_held` (the payout confirmed or no live conflict remains; nothing spent), `not_possible` (above `limit_sat`, or the payout already carries 256 own children), `over_fee_cap` (the payout's fee plus the amount above the absolute fee cap; nothing spent), `below_held` (not above the child the wallet already signed on that payout), `wrong_passphrase`, `wallet_restoring`. Every check uses the program's own figures recomputed at the confirm, never the preview's (fix round 1 of #350): a preview whose Y is no longer the live Y answers `confirm_mismatch` |

A start after a confirm reads the choice back from `payout_hold` and neither asks again nor spends it twice. Tests RS-3g (`docs/design-2026-12/SOLO-TREE.md` 6).

### 16.4 Moving to the next factory

| Call | Release | Notes |
|---|---|---|
| `GET /api/v1/factories/{id}/move` | 1.0.0 | `{ "state": "before_window"\|"window_open"\|"trying"\|"unfinished"\|"moved"\|"left_behind"\|"will_not_move", "tries": [ { a date, kind move_try, "result": null\|"moved"\|"failed_before_signatures"\|"unfinished"\|"app_not_running" } ], "next": { "terms": { 13.3 }, "fit": { 13.4 } }, "choice": "by_itself_if_fits"\|"ask"\|"never" }` |
| `POST /api/v1/factories/{id}/move` | 1.0.0 | `{ "request_id", "decision": "move"\|"do_not_move", "seen_current_digest" }`. Only when the choice is `ask`. `move` needs a fresh sign-in (4.8). The move happens at the next try, not at once, and the answer says when |
| `POST /api/v1/wallet/transactions/{txid}/speed-up` | 1.0.0 | Raise a stuck transaction's fee through its pay-to-anchor output (decision 6). Section 18 |

`will_not_move` means the next factory's terms do not fit, or the choice is `never`: the app does not move and will start leaving alone by the date in `dates`.

---

### 16.5 Closing with everyone (the cooperative close; `close.md`)

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `GET /api/v1/factories/{id}/close` | The cooperative close piece | | The factory's `close` (16.1), or `null` | |
| `POST /api/v1/factories/{id}/close/approve` | The cooperative close piece | `{ "request_id", "confirm": "close", "passphrase": "…" }` (4.8, kind A) | `200`, `close`. Records `close_approval` 1 and opens this factory's close gate (memory only) until the factory ends, `decline`, or the program stops (`close.md` 4) | `host_factory`, `not_live`, `too_late` (tip at or after E), `factory_ended` (409: the funding output is spent and buried), `close_unavailable` (503: the node's close table is full of open closes), `wrong_passphrase`, `wallet_restoring` |
| `POST /api/v1/factories/{id}/close/decline` | The cooperative close piece | `{ "request_id" }` | `200`. Records `close_approval` 2; the wallet answers the host's checks not ready, reason 3. Does not undo a partial signature already out | `host_factory` |
| `POST /api/v1/factories/{id}/close/preview` (host) | The cooperative close piece | `{ "feerate_sat_kvb" }` (optional; default R) | `{ "preview_id", "members": [ { "member", "amount_sat" } ], "host_sat", "fee_sat", "anchor_sat": 240, "vsize", "blocked_by": [ { "member", "reason" } ] }`, from the host's own records of each current commitment pair | `member_factory`, `not_live`, `htlc_in_flight`, `too_large` (above 10,000 vbytes), `too_late` |
| `POST /api/v1/factories/{id}/close` (host) | The cooperative close piece | `{ "request_id", "preview_id", "confirm": "close" }` (4.8, kind B) | `202`, `host_view.close`: the close check is sent; amounts that differ from the preview's end it with `preview_stale` | `preview_expired`, `preview_stale`, `already_closing`, `factory_ended` (409: the funding output is spent and buried), `close_unavailable` (503: the node's close table is full of open closes) |

The person is never asked to confirm an amount: the wallet signs only a close paying exactly b (`safety-rule.md` C40), and the answer shows it. Approval is needed only before E_life or while the signing gate is closed (`close.md` 4).

## 17. Payments

All **1.0.0** (Slice 2), except buying receiving room (**Later-1.0 reserved**).

| Call | Request | Answer | Errors |
|---|---|---|---|
| `POST /api/v1/payments/decode` | `{ "invoice": "…" }` | `{ "valid", "can_pay", "reason", "amount_sat", "note": { "text", "by": "sender" }, "payee", "fee": { "host_fee_sat", "route_fee_max_sat", "total_max_sat", "routing_limit_ppm" }, "back_by": { a date, kind payment_back_by }, "expires_at", "can_send_sat", "review_id" }` | |
| `POST /api/v1/payments` | `{ "request_id", "invoice", "review_id", "confirm_amount_sat", "confirm_total_max_sat", "passphrase": "…" }`. The passphrase in the request for **every** payment (4.8, kind A; D5) | `202`, the payment | Same codes as `reason`; `review_expired`, `confirm_mismatch`, `wrong_passphrase`, `rate_limited` |
| `GET /api/v1/payments` | `?direction=sent\|received&state=&cursor` | `{ "channel": { "can_send_sat", "can_receive_sat", "host_online" } \| null, "items": [ payments ], "next_cursor" }` | |
| `GET /api/v1/payments/{id}` | | The payment | `not_found` |
| `POST /api/v1/invoices` | `{ "request_id", "amount_sat", "note", "expires_in_s": 3600\|86400\|604800 }` | `{ "id", "invoice", "amount_sat", "state", "expires": { a date } }` | `no_channel`, `host_offline`, `bad_amount`, `above_receivable` (with both numbers), `not_live` |
| `GET /api/v1/invoices/{id}` | | The invoice | |
| `POST /api/v1/receiving-room/quote`, `POST /api/v1/receiving-room/buy`, `GET`/`PUT /api/v1/receiving-room/auto` | | `501`, `not_in_this_release`, release `1.1.0` (the wire label of Later-1.0) | |

- `reason` (why it cannot be paid): `empty`, `not_an_invoice`, `wrong_network`, `expired`, `no_channel`, `not_live`, `host_offline`, `not_enough_balance`, `too_close_to_end` (the deadline would pass the exit time plus margin, `safety-rule.md` section 7), `above_payment_max`, `below_payment_min`, `over_routing_limit` (with `fee_sat` and `limit_sat`), `payments_paused_by_host`, `round_unfinished` (payments paused while a round is unsettled), `chain_in_doubt`, `wallet_restoring`, `too_many_pending` (4 of this wallet's payments are still on their way on the channel, the most it may have at once, `channel.md` 7.5; shown as "4 payments are still on their way; wait for one to finish"; refused before anything is signed or saved; 2026-12-17), and, of 2026-12-31 (`payment.md` PM-4a, one invoice is paid once; each refused before anything is saved): `already_paid` (this wallet has paid this invoice, or a payment of it is on its way); `expires_too_late` (the invoice is valid for more than 7 days; shown as "Ask for an invoice that is valid for 7 days or less"); `maybe_paid` (this wallet may have paid this invoice and no longer has the record: it was restored from a backup, or the invoice expires no later than a paid one it has forgotten; shown as "Ask for a new invoice", and after a restore with "valid for 7 days": one of 7 days can be paid three hours after the restore, a shorter one as much later as it is shorter; after a restore it is also the answer for every invoice until the computer's clock and the chain agree on the time); `records_full` (the wallet cannot take another payment without forgetting one it made, and so might pay twice), with `pending`, how many payments still on their way must end, and `free_at` (Unix seconds) and `free_block`, both of which must have passed, absent when no wait alone helps; shown as "You can pay again after <time> and block <n>", or "<n> payments are still on their way; you can pay again when one ends". The host's own payments use the same words.
- Payment `state`: `pending`, `done`, `failed`, `stuck` (held past its expected time). A pending or stuck payment carries `back_by` and `may_need_chain: true` when the host does not cooperate (critique question 14: no return date is promised beyond that).
- The routing limit (most the member pays to route one payment) is in Settings, Wallet. The host's payment fee is a condition. The two never share a field name.
- The interface must say that receiving needs the app open; `POST /invoices` returns `needs: ["app_running"]`.

---

## 18. On-chain wallet

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `GET /api/v1/wallet` | S1 | | A host's wallet, or a member's payout wallet ("A member's own wallet" below). Slice 1 stand-in: `set_aside_for` is empty (the wallet holds by plan, not by lobby); `set_aside_sat` is right. `{ "state": "not_open"\|"scanning"\|"complete"\|"incomplete", "free_sat", "unconfirmed_sat", "set_aside_sat", "waiting_sat", "set_aside_for": [ { "lobby_id", "amount_sat" } ], "coins": [ { "txid", "vout", "amount_sat", "confirmations", "received_at", "held_for": null\|"lobby"\|"burial" } ], "as_of_height", "chain_view": "trusted"\|"in_doubt" }`. `coins` holds the first 50; more through `GET /api/v1/wallet/coins?cursor` | |
| `POST /api/v1/wallet/address` | S1 | `{}` | `{ "address": "tb1p…" }`. A new address each time: the receive index the receive mark allocates (`storage-encryption.md` 10.5): never index 0 (the program's own), never one handed out before, paid, or kept for a payout; its mark is kept first. Slice 1: a host's wallet; a member's answers `501 not_in_this_release` | `no_wallet`; `node_busy` until the receive chain has been read since the start, or while a read left an address out; `addresses_unpaid` (409): 20 addresses past the highest used are handed out and unpaid; `addresses_exhausted` (409) |
| `POST /api/v1/wallet/refresh` | S1 | `{}` | `202`, `{ "reading", "pending", "reason" }`: `reading: true`, the wallet reads its coins again now; `reading: false, pending: true, reason: "funding_plan_live"`, a lobby's funding plan is live, and the read runs once none is; `reading: false, reason: "no_reader"`, nothing reads (no chain). The wallet, a member's open one too, also reads its coins at each new block, on the same terms. A plan made during a read keeps its coins held (each list re-holds them). Slice 1: a host's wallet | |
| `GET /api/v1/wallet/transactions` | 1.0.0 | `?cursor` | Page of `{ "txid", "kind": "received"\|"sent"\|"factory_funding"\|"factory_exit"\|"host_recovery"\|"fee_bump", "amount_sat", "fee_sat", "confirmations", "at", "factory_id" }` | |
| `POST /api/v1/wallet/send/preview` | 1.0.0 | `{ "address", "amount_sat"\|"all": true, "fee_rate_sat_per_kvb": null }` | `{ "review_id", "amount_sat", "fee_sat", "fee_rate_sat_per_kvb", "left_free_sat", "touches_set_aside": false }` | `bad_address`, `wrong_network`, `not_enough`, `would_use_set_aside` |
| `POST /api/v1/wallet/send` | 1.0.0 | `{ "request_id", "review_id", "confirm_amount_sat", "confirm_address", "passphrase": "…" }` (4.8, kind A) | `202`, `{ "txid" }` | `review_expired`, `confirm_mismatch`, `chain_in_doubt`, `wrong_passphrase` |
| `POST /api/v1/wallet/transactions/{txid}/speed-up/preview`, `POST …/speed-up` | 1.0.0 | `{ "fee_rate_sat_per_kvb" }`, then `{ "request_id", "review_id", "confirm_fee_sat", "passphrase": "…" }` (kind A) | Child pays through the pay-to-anchor output | `no_anchor`, `already_confirmed` |
| `PUT /api/v1/wallet/payout` | Later-1.0 reserved | Per-factory derived address (decision 6) | | |
| `PUT /api/v1/wallet/payout/outside` | later reserved | Outside wallet, proven before use | | |

**What `GET /wallet` knows (`state`).** `not_open`: this program has not opened the wallet and reads none of its coins; it may own some. The other three are the coin list's own (`status.coins`, 11.2). `free_sat`, `unconfirmed_sat`, `set_aside_sat`, `waiting_sat` and `as_of_height` are **`null`**, and `coins` is empty, while the state is `not_open` and until the first read is done: a figure, a `0` too, is given only for what a read found. After that they are the last read's, at `as_of_height`, also while the state is `scanning` again, and with what the wallet's own fundings changed since (below); with `incomplete` the wallet owns at least that much. **No new read is begun while the wallet holds a funding plan**, this lobby's or another's; one that failed or was overtaken is still made again. `complete` is never said while the program knows that a figure lacks something: once it has seen a block it may not read yet, the state is `scanning`.

- **Confirmed:** in `coins` and in `free_sat` or `set_aside_sat`, `confirmations` 1 or more, counted at `as_of_height`. `free_sat` is what a funding may use now, apart from `status.coins.change_mark`: while that is not settled every plan is refused. `held_for` says why a coin is not free: `lobby`, a funding plan holds it; `burial`, it is change, or coins back, from a funding, and was less than B blocks deep (B = 3, the funding engine's burial) at the last read, or came after it. `waiting_sat` is that part of `set_aside_sat`; it becomes free at the first read that finds it B deep, and a read waits for a live funding plan. Of these coins the sums hold all, and `coins` lists the first 32, after the others.
- **Spent by a funding of the wallet's own:** until the funding is buried, or given up, the coin it spends stands in `set_aside_sat` (`held_for: "lobby"`) for its change too. So does the coin of a plan that the program holds from its journal and could not take up yet, if the chain shows that coin unspent: it is for no other lobby until that plan's factory has ended (D-walletow-2). Once the funding is buried or given up, and before any read, the change stands there instead, or the spend-back's output (`held_for: "burial"`, `confirmations` 0: it was mined after `as_of_height`). When a coin was spent by a transaction the program does not know, it is in no figure and the state is `scanning` until the next read. So it is with a spend-back that was replaced by a raised one and mined all the same: only the last one is known by its sum. **A read that one of these transactions overtakes** (a funding or a spend-back signed, sent again at a start, or ended, while the addresses are asked one after another) could count the coin and its change both. It is not published: the figures before it stand, or stay `null` at a start, and it is made again. If it found neither, it is published and the state is `scanning`. **A payment to a change address by a transaction the program does not know** (only the wallet's own pay these) is looked into while it is less than B deep: the server is asked for its bytes, and a read that counted both it and a coin it spends is not published either (D-walletow-3). When the bytes cannot be had, and always while it is not confirmed at `as_of_height`, the state is `scanning`: the sums may then count a coin twice, until a later read (D-fix466d-5, D-fix466d-6).
- **Not yet confirmed:** in `unconfirmed_sat` alone, the sum of what the last read found in the mempool, or in a block above `as_of_height` (one found while it read). The wallet reads at each new block and when asked, once no funding plan is live, so a payment made since is not in it yet.
- **Taken back by a reorganisation:** at the next read the coin leaves `coins`, and `free_sat` or `set_aside_sat`. It stands in `unconfirmed_sat` while its transaction waits in the mempool (the state is `scanning` when it is change of a funding that had ended), in `coins` again once mined, and in neither when its input was spent elsewhere.

**A member's own wallet.** The wallet its factories pay at the end date and after an exit (`spec/exit.md` 3.4). It opens at the seat's first payout index, and again at every start while a channel opened for such an index is on record; before that, and if it could not be opened, the state is `not_open`. `[MILESTONE-ONLY]` only test builds open it, until switch S-A is on (`docs/design-2026-12/SOLO-SWITCHES.md` row 35); in a release build a member's answer is always `not_open`. An open one is **shown, and nothing else**: `GET /wallet`, `status.coins`, `status.money`'s two wallet figures and the attention item `coins_incomplete`. `POST /wallet/address` and `POST /wallet/refresh` stay a host's (`501`), and no call spends from it or raises a fee with it.

The default fee rate on test networks is 0.1 sat/vB (`100`), set in Settings, Wallet (1.0.0). **The host's recovery sweeps** (15.6, S1.5) pay a receive index taken from the receive mark just before the factory's first sweep is signed, and the wallet does not spend a sweep's output until it is confirmed (a version-3 output, `spec/exit.md` 6.8); an index handed back unpaid is reused only by a later recovery, never by `POST /api/v1/wallet/address`. **Slice 1** uses 100 sat/kvB, fixed, for the funding transaction and every wallet transaction (review gap G8), and the terms' `tree_feerate_sat_per_kvb` defaults to 100 in the host preview. The program never spends set-aside coins for anything but the lobby they are held for.

---

## 19. Activity record

What happened, newest first: payments, and everything the app did by itself, with who decided and the rule that allowed it (concept H, from C).

| Call | Release | Request | Answer |
|---|---|---|---|
| `GET /api/v1/activity` | S1 | `?show=all\|payments\|by_app\|refusals&cursor&limit` | Page of entries |
| `GET /api/v1/activity/{id}` | S1 | | The entry with its saved copy |

```json
{
  "id": "act_1182",
  "at": 1794426000,
  "kind": "refused",
  "lobby_id": "lob_b19d",
  "factory_id": null,
  "who_decided": "the_app",
  "rule": { "code": "my_conditions", "params": { "conditions_version": 7 } },
  "params": { "failures": [ { "condition": "max_joining_fee_sat", "yours": 2000, "offered": 5000 } ], "nothing_signed": true },
  "saved_copy": {
    "saved_at": 1794426000,
    "terms": { "...": "13.3, as it was" },
    "fit": { "...": "13.4, as it was" },
    "conditions": { "...": "as copied then" }
  }
}
```

- **A saved copy never changes.** It is stored when the entry is made, not rebuilt from today's lobby or today's conditions (critique rule 19).
- `who_decided`: `you`, `the_app`, `the_host`, `the_sender`, `the_chain`, `all_members`.
- `rule.code`: `my_conditions`, `my_standing_instruction` (automatic joining, with the instruction's id), `joining_was_consent`, `fixed_safety_check`, `routing_limit`, `room_to_receive`, `confirmations_required`, `factory_terms`, `start_rule`, `pause`; and (ledger edit 2026-12-08) `host_funding_auto` (the host's app funds a lobby that started, by itself, under the host's standing choice), `funding_deadline` (the funding did not confirm by its deadline, `exit.md` C-5) and `watch_budget` (a lobby left to free watch room, `safety-rule.md` C7); and (2026-12-11) `idle_lock` (the wallet locked itself after N minutes without use, 4.10).
- **(ledger edit 2026-12-08)** A list row (`GET /api/v1/activity`) carries `has_saved_copy` in place of `saved_copy`; `GET /api/v1/activity/{id}` gives the saved copy, or `null` for an entry that has none. `factory_id` is `null` until factories have local ids.
- **(ledger edit 2026-12-08)** A spend the app makes by itself has `saved_copy.spend`: `{ "txid", "amount_sat", "fee_sat", "feerate_sat_per_kvb", "replaces_txid" (or `null`), "destination": "factory"\|"own_wallet" }`. The same values are in `params`. **Fail closed:** no spend the app makes by itself, and no automatic act listed below, is saved without its entry in the same batch; if the entry cannot be made, the act is not done (an internal error, the step is not saved).

**What the core writes in Slice 1 (ledger edit 2026-12-08).** One entry per act: the same act done again (a second "locked" unready, a refusal after joining the same lobby again) is a second entry; a record saved again for an act already told (a funding status saved again, the same spend-back) and a restart never make one.

| Act | `kind` | `who_decided` | `rule.code` | `params`, and the saved copy |
|---|---|---|---|---|
| A member joins | `joined` | `you` | | `conditions_version`; copy: terms as joined, fit, conditions |
| The app sends ready | `readied` | `you` after the person's ready, else `the_app` | `joining_was_consent` when the app | |
| Ready withdrawn | `unreadied` | `you` (reason 2) or `the_app` | | `reason` |
| Values or conditions no longer fit | `refused` | `the_app` | `my_conditions` (with `conditions_version`) or `fixed_safety_check` | `failures`, `nothing_signed`; copy: terms, fit, conditions. A leave by the person's tighter conditions is this row whenever it is applied: in the conditions call, or later at a reconnect or a start (second review of #186, M1) |
| A member leaves | `left` | `you`, or `the_app` (`pause`, `fixed_safety_check` after host fault evidence) | | `how` |
| Removed or ended by the host | `removed_by_host`, `lobby_cancelled` | `the_host` | | `how` |
| The host's own lobby ends by itself (ledger edit, second review of #186, N4) | `lobby_cancelled` | `the_app` (`you` for the person's cancel) | `start_rule` at the deadline (cancel reason 1, and 5: not funded by it), `pause` (reason 2: the deadline came while paused), `fixed_safety_check` (reason 3: the budget spent or the round failed) | `reason` |
| A lobby left for watch room | `lobby_dropped_for_room` | `the_app` | `watch_budget` | |
| Host fault seen | `host_fault_evidence` | `the_app` | `fixed_safety_check` | `fault` |
| The member signs at start | `signed` | `the_app` | `joining_was_consent` | `txid`, `member_signing` |
| The host opens, moves values, runs the check | `lobby_opened`, `values_moved`, `ready_check_run` | `you`, or `the_app` under `start_rule` | | copy: terms |
| The host's funding | `funded` | `you` (confirmed) or `the_app` | `host_funding_auto` when the app | `txid`, `amount_sat`, `fee_sat`, `feerate_sat_per_kvb`; copy: `spend`, destination `factory` |
| The funding-deadline spend-back | `funding_spent_back` | `the_app` | `funding_deadline` | `txid`, `amount_sat`, `fee_sat`, `replaces_txid`, `level`; copy: `spend`, destination `own_wallet`. A replacement at a higher fee is a second entry |
| Creation ends | `creation_abandoned`, `creation_dead`, `factory_live` | `the_app`, or `the_chain` for `factory_live` | `fixed_safety_check` when it failed | `height` |
| Pause, resume | `paused`, `resumed` | `you` | | |

**`kind`**

| Value | Release |
|---|---|
| `wallet_created`, `words_checked`, `lobby_found`, `joined`, `readied`, `unreadied`, `left`, `removed_by_host`, `refused`, `aborted_before_signatures`, `not_chosen`, `lobby_cancelled`, `signed`, `signing_unfinished`, `creation_abandoned`, `creation_dead`, `factory_live`, `funding_reorganised`, `host_fault_evidence`, `paused`, `resumed`, `lobby_opened` (host), `values_moved` (host), `ready_check_run` (host), `funded` (host), `host_recovered` (host), `received_coins`, `sent_coins` | S1 |
| `close_signed` (both; `check_id`, `amount_sat`), `close_confirmed` (both; `txid`, `amount_sat`, at burial, with `ended_how = all_signed_close`) | The cooperative close piece |
| `host_recovery_started` (host; `params.started_by`: `host` or `automatic`), `host_recovery_swept` (host; `txid`, `amount_sat`), `host_recovery_done` (host; `ended_how`); INTERIM | S1.5 |
| `paid`, `received`, `payment_failed`, `invoice_made`, `moved`, `move_tried`, `move_unfinished`, `left_behind`, `leave_alone_started`, `leave_alone_step`, `leave_alone_done`, `old_state_answered`, `factory_ended`, `while_closed`, `restored`, `backup_exported`, `auto_join_told`, `auto_join_joined`, `auto_join_refused`, `settings_changed`, `offline`, `online`, `signed_in`, `revoked_all` | 1.0.0 |
| `funding_spent_back` (host), `lobby_dropped_for_room` (member) (ledger edit 2026-12-08) | S1 |
| `funding_speed_up` (host; the funding's fee raised) (ledger edit 2026-12-08) | reserved, with the funding speed-up |
| `wallet_locked` (2026-12-11; `params.how`: `idle` with `who_decided: the_app` and `rule.code: idle_lock`, `manual`, or `manual_with_deadline` with `items`, `amount_sat` and `deadline_height`; 4.10 IL-1, IL-7). Saved before the keys drop | Slice 2 (B0-4, B0-13) |
| `old_state_answered` (member: a penalty), `exit_step_sent`, `payout_sent` (member, design 2), `fee_bumped` (member, design 2), `host_recovery_swept` (host), `spend_asked` (2026-12-12; 19.2) | Slice 2 (B0-10) |
| `room_bought` | Later-1.0 reserved |

Entries and their saved copies are saved in the journal as section 7.5 says, in the same batch as the record of the event they describe; `journal.md` lists them under its open point "API needs" until their record types are numbered (Slice 1 input W3). `nothing_signed` in `params` is computed by the rule of 14.1, from the member's own round records: the core decides it at the refusal and saves it in the entry; when it cannot be known it is `null`, never `true` (second review of #186, L1).


### 19.2 Automatic spends under the absolute fee cap (B0-10, 2026-12-12)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed. SAFE lane. Register rows 234 (every spend the app makes by itself is recorded) and 239 (owner, 2026-12-08: automatic spends carry an absolute fee cap in sats as well as a rate cap); plan draft 5, B0-10; T-B0-7.

**The cap.** One figure in sat, the person's (`--auto-fee-cap-sat` until the Settings screen has it; 20). Default **10,000 sat** (D-feecap-1, [OPTIONS]: the owner sets the figure). It bounds the fee of each automatic spend, the whole package's when a spend goes with a child. It sits beside the rate rules (the 0.1 sat/vB floor, the doubling climb of #225 when it lands): those set the rate, the cap bounds what one spend may cost.

**The rule** (`core/gazpacho/include/gazpacho/feecap.h`), judged before the spend is saved or sent:
- **FC-0** (review revfcb M-1, 2026-12-12). A transaction whose fee was **fixed at signing** (a tree step, a design-2 payout, each with its pre-signed anchor-only child) is **never refused**: refusing it saves no fee, since whoever sends it pays the same, and can lose everything it secures. Over the cap it is sent and recorded `over_cap_saves_more`, at risk the input it spends. (A distribution's fee is shared by every party it pays, so it can exceed one member's whole amount; judging it against that amount would have refused it and lost the amount.)
- **FC-1.** Fee at or under the cap: sent.
- **FC-2.** Fee over the cap, chosen now, and the spend is **deadline-bound** (missing its date or race lets another party take funds), and its fee comes out of the very value it rescues and is **below** that value: sent all the same, because refusing would lose more than the fee. The entry has `rule.code: fee_cap` and `fee_cap_verdict: over_cap_saves_more`. A fee bump is judged by its package (the payout's fixed fee plus the bid) against the cap, and over it by the bid alone against the gain, the bid being the only part chosen now. A bid held at the gain itself is therefore asked over the cap where W2 used to send it (6.4 bids up to the gain): the member ends with the same money either way (revfca N-1).
- **FC-3.** Otherwise: refused. Nothing is saved as made or broadcast; the entry `spend_asked` asks the person. A fee paid from another wallet coin (a claim's fee child) is never "out of the value it rescues": above the cap it asks, as R-B0-5's fee-spike variant (4.10) requires.

**Where the spec decides FC-2.** Row 239 says only that the cap exists; the plan (B0-10) says "above the cap, refuse and ask". FC-2 comes from the job that built this (B0-10's brief: "except where refusing would lose more than the fee (a deadline-bound claim/penalty)") and from the existing bounds it generalises: W2 never bids above the gain (`exit.md` 6.4), and a penalty's fee comes out of the revoked output it takes back. R-B0-5's fee-spike variant stays as written, because its fee child spends a wallet coin. [DEVIATION D-feecap-2]: the plan's literal "refuse and ask" would let a penalty or a dated exit step miss its date while the person is asked, and lose the whole output to save a fee.

| Spend | `kind` | Rule | `amount_sat` | `fee_sat` | At risk (`at_risk_sat`) |
|---|---|---|---|---|---|
| A penalty against a revoked commitment (`channel.md` 10.3) | `old_state_answered`, one per output answered: a ladder's further rungs (10.3a, 2026-12-17) spend the same output and add no entry; the entry is rung 0's | FC-1/2/3, deadline-bound (the revoked output's delay) | What rung 0 pays the member (a higher rung, if it is the one mined, pays at most half the output in fee) | Its own | The penalty's input: never refused while it pays the member anything |
| A tree transaction of an exit, with its anchor-only child (`exit.md` 5.2) | `exit_step_sent` | FC-0: fixed at signing | All it pays out (the anchor left out) | The input less that | The step's input, all owners' (every member below and the host's) |
| A design-2 payout at E (`exit.md` 6.4) | `payout_sent` | FC-0: fixed at signing | The member's own output | The input less all it pays out (the anchor left out; with a bump child, the anchor stays and is not fee) | The input it spends |
| W2's fee bump on a payout | `fee_bumped` | Package against the cap; bid against the gain | The child's output | The package's: the payout's fee plus the bid | The gain (6.4): the member's amount less what the competitor pays it |
| The host's sweep of outputs past their timeouts (6.8) | `host_recovery_swept` | FC-1/3, not deadline-bound | All it pays out | The inputs less that | None: over the cap it asks |
| A payment claim (SL2-D3b) | `claim_sent`, reserved | FC-1/2/3, deadline-bound (`go_on_chain_by(h)`) | | | The payment's amount, when paid from it; a fee child from a wallet coin asks |
| A refused spend (a bump or a sweep today) | `spend_asked` | | As the spend's | As the spend's | As the spend's |

**The sweep is not deadline-bound** (revfca L-1, revfcb L-3, [UNCLEAR] D-feecap-6): a member can still publish a tree transaction after its timeout and win the race for that input, but losing it costs the host only delay, since the money then exits along the tree to its owners. Its fee is chosen now (the rate), so over the cap it asks. A refused sweep is not built and signed again while its candidates, rate and cap are unchanged; the cap raised, or the rate or the candidates changed, it is offered again.

Every entry: `who_decided: the_app`; `rule.code` `breach_penalty` (a penalty) or `exit_procedure` (the rest) when within the cap, `fee_cap` (with `params.fee_cap_sat`) when over it; `params`: `txid`, `amount_sat`, `fee_sat`, `fee_cap_sat`, `fee_cap_verdict` (`within_cap`, `over_cap_saves_more`, `asked`), `at_risk_sat`, and as they apply `spends` (a penalty's outpoint), `height` (the tip), `carries_txid` (a fee bump's payout) and `spend_kind` (what a `spend_asked` would have been). Saved copy: `spend`, destination `own_wallet`, `exit_tree` for a tree step, `not_sent` for `spend_asked`. The log line (`activity saved ...`) appends ` cap=N verdict=V` to a spend's values.

**Recorded in the same batch.** A penalty's entry comes from `chan_spend`'s field 9, an exit engine's from `exit_spend` (`journal.md` 9.1, `0x0007002c`); either record is in the batch before the first broadcast, and the entry in the same batch. A rebroadcast (every tip until buried) writes nothing; a spend saved again after a restart finds its entry by its key (the kind and the txid) and writes none. A refused spend is saved once per txid; the engine reads its refusals back at a restart (its last 32 kept), so a restart does not ask again; a new txid (a new rate, a new bid) is a new question.

**Not yet** (blanks to fill): answering `spend_asked` (an approve call that sends the refused spend once, above the cap; it is on B0-10's closing list, and a host's refused sweep has no other way out); a fee climb (#225): only a step's or a payout's first send is judged today, which is right while their fees are fixed; each new-rate package a climb makes is a new txid and must get its own `exit_spend` and entry (the exit engine's tests check that every broadcast has one), and once steps get climbed or wallet-funded fees FC-2's bound for a step should be the member's own amount below it, not the whole input (revfca L-3, L-5); the claim's own entry, with SL2-D3b; the tower's broadcasts, with SL2-B7; the funding and its spend-back keep their own ceiling (`funding.md` 2) and are recorded as before, outside this cap.

---

## 20. Settings by scope

Four scopes, as concept H's Settings: Wallet, Watching, Connections, Application; and since 2026-12-08 a fifth, Diagnostics (20.5, `spec/diagnostics.md`). Conditions and lobby terms are **not** settings (options map, "never a setting"). Each scope is one `GET` and one `PATCH`; a `PATCH` names only the fields it changes and carries `based_on_version`.

Nothing in any scope switches off a safety check, the two-server rule, saving before sending, answering an old state, leaving before the end, or the refusal of mainnet. A request that tries answers `400`, code `not_a_setting`.

### 20.1 Wallet: `GET`/`PATCH /api/v1/settings/wallet` (1.0.0)

| Field | Values | Notes |
|---|---|---|
| `routing_limit_ppm` | 0 to 50,000 | The most the member pays to route one payment |
| `fee_rate` | `{ "mode": "automatic"\|"fixed", "sat_per_kvb": 100 }` | Test networks default to fixed 100 (0.1 sat/vB) |
| `payout_fee_help` | `{ "preset": "off"\|"low"\|"normal"\|"high"\|"advanced", "advanced": { "share_percent", "max_sat", "ceiling_sat_vb", "stuck_blocks" } }` | How much the wallet may spend by itself on a solo-tree payout at the end date (`spec/exit.md` 6.4a step 3). Default `normal`. Off: one try at the ordinary fee, then ask. Low: 5% of the member's output in the payout or 5,000 sat, whichever is lower, never above 20 sat/vB, a raise only after 6 blocks stuck. Normal: 10%, 10,000 sat (owner 2026-12-21: the cap's default above, 10,000; was 12,000), 50 sat/vB, 3 blocks. High: 25%, 50,000 sat, 200 sat/vB, 2 blocks. `advanced` is read only with `preset: advanced`; `share_percent` above 25 counts as 25 (the absolute maximum); 0 for `max_sat` or `ceiling_sat_vb` means none. Never above the absolute fee cap, which still asks. 2026-12-20, every number [TENTATIVE, owner to confirm]; the numbers live in one place in the code (`gz_xso_params_default`) |
| `network` | `signet`, `testnet4` | Fresh sign-in, with `confirm_network` repeating the value. Refused with `network_busy` while in a lobby or factory; `network_unavailable` for testnet4 until it has two operators; mainnet is never accepted. The program restarts on the new network's data folder |

### 20.2 Watching: `GET`/`PATCH /api/v1/settings/watching` (1.0.0)

| Field | Values | Notes |
|---|---|---|
| `who_watches` | `nobody`, `this_app`; `own_machine` and `watcher` later reserved | Fresh sign-in; `nobody` also needs `confirm: "nobody_watching"` |
| `extra_margin_blocks` | 0 and up | Added above the app's own margin. Cannot go below 0 |
| `warn_days_before` | 0 to 30 | |
| `reminders` | `[ { "id": "in_app", "on": true } ]`; `nostr`, `email`, `phone` later reserved | |
| Read-only: `safe_absence_blocks`, `state`, `health`, `planned_alerts` | | Status, computed |

`POST /api/v1/settings/watching/offline` (1.0.0), `{ "on": true, "confirm": "nobody_watching" }` or `{ "on": false }`, fresh sign-in either way. Going offline stops every outside connection; `watching.state` becomes `nobody_offline` and `connection.chain.state` `offline_by_choice`. It is a deliberate button in Watching, never a one-tap switch in the strip (critique, rule table). **Locking the wallet** while anything needs watching is confirmed the same way (4.7), with `confirm_locked` naming what the watcher still does. The watcher's "maximum privacy" switch (storage 8.7.5: off means a locked wallet watches nothing) is a field here, `watch_while_locked` (1.0.0, `true` by default, **open**, owner decision), with `confirm: "nobody_watching"` to turn it off. **While any factory has something to take out** it is refused (`409 something_to_take_out`) unless the request also carries `confirm_leave_by_height`, the earliest `leave_by` it puts at risk, which the warning names (`spec/exit.md` W5; review R12).

### 20.2.1 Towers: `GET /api/v1/settings/watching/towers` (1.0.0)

Added 2026-12-09 (the tower build plan's E4, TB-S3; built on tentative owner decisions of 2026-12-07, to be compared with the owner's final answers). The towers that hold the member's state and backup blobs (`watchtower.md`).

```json
{ "towers": [ { "id": "twr_1", "key": "02…", "address": "203.0.113.5:9911", "source": "built_in"|"added",
                "hosts": false, "counts": true, "state": "live"|"behind"|"not_answering"|"lost_data"|"unchecked",
                "last_live_at": 1794434400, "last_heard_at": 1794434400, "last_heard_light": "green"|"amber"|"red"|"grey",
                "tip_height": 330437, "acked": 12, "pending": 0, "retain_until_min": 383000 } ],
  "watch_by_height": 382856 }
```

- `state` is `watchtower.md` 6's: `live` when the last status check verified over a fresh challenge, the tip is on the wallet's chain and at most 2 blocks behind, `blob_count` is at least `acked` and the random `check` matched; `behind`, `not_answering` (no answer, a refused or bad signature), `lost_data` (a `check` or the count did not match); `unchecked` before the first check. `last_live_at` is when it was last `live`, `last_heard_at` when it last answered at all (Unix seconds, or null when never; past instants, not 7.2 dates, which count toward a deadline). `last_heard_light` is the **last-heard light**, worked out by the program: green within one status interval (`watchtower.md` 6) of the last answer, amber within a day, red beyond, grey when never.
- `hosts`: marked as the host's tower (by the person, or because its key is a host's node key or one the host announced). Such a tower is kept but **never counts** (`counts` false, `watchtower.md` 7.2).
- `watch_by_height` is `exit.md` 10.2's `watch_by` as `watchtower.md` 2.5 caps it: never later than the earliest `retain_until_min` of a counting tower less 144 blocks. When a channel's only counting copy is a folder, the strip shows the watch interval as the longest the device may stay off.

| Call | Notes |
|---|---|
| `POST /api/v1/settings/watching/towers` | `{ "address": "<66 hex>@host:port", "confirm_address", "hosts": false }`, fresh sign-in. The wallet connects, checks `tower_terms` (network, `max_blob`, `max_retention` at least 52,560 except on regtest) and refuses `tower_refused` with the reason. A tower added later is backfilled with every factory blob from `j = 0` before it counts (`watchtower.md` 2.4.1) |
| `PATCH /api/v1/settings/watching/towers/{id}` | `{ "hosts": true|false }`, fresh sign-in. Marking a tower as the host's makes it stop counting at once |
| `DELETE /api/v1/settings/watching/towers/{id}` | `{ "confirm_id" }`, fresh sign-in. The built-in default may be removed; the cap of `exit.md` CH-20 (a) then applies until another tower counts |
| `POST /api/v1/settings/watching/towers/check` | Asks every tower's status now (`watchtower.md` 6). `{ "towers" }` |

The strip's `watching` gains `towers: { "set", "live", "counting", "last_live_at" }`; `no_live_tower` (11.4) is raised from the same values.

### 20.3 Connections: `GET`/`PATCH /api/v1/settings/connections` (S1 read; 1.0.0 write)

```json
{
  "version": 3,
  "chain": {
    "mode": "public",
    "servers": [ { "id": "s1", "name": "signet-a.example", "operator": "Operator A", "protocol": "http", "state": "ok", "height": 330437, "checked_at": … } ],
    "own_server": null,
    "own_node": null
  },
  "listings": { "nostr": { "on": false }, "relays": [ { "id": "r1", "url": "wss://relay-one.example", "state": "ok" } ] },
  "hosts": [ { "key": "02…", "address": "tomato.example:9735", "source": "built_in"\|"added"\|"invitation" } ],
  "privacy": { "route": "direct" }
}
```

| Call | Release | Notes |
|---|---|---|
| `POST /api/v1/settings/connections/servers` | 1.0.0 | Add a server `{ "address", "confirm_address", "protocol" }`. Fresh sign-in. Tested before saving. Its operator is always `you` (below) |
| `DELETE /api/v1/settings/connections/servers/{id}` | 1.0.0 | `{ "confirm_id" }`, fresh sign-in. Refused with `min_two_operators` if it would leave fewer than two operators under the rule below |
| `POST /api/v1/settings/connections/check` | 1.0.0 | Asks every server again now. `{ "state", "servers" }` |
| `PATCH` `chain.mode` | 1.0.0 | `public`, `own_server`, `own_node`. Fresh sign-in. Own server or node is still compared with a public server from another operator |
| `PATCH` `listings` | 1.0.0 | Nostr annex on or off; relays (at least 3 when on, `discovery.md` 17.1) |
| `POST`/`DELETE /api/v1/settings/connections/hosts` | 1.0.0 | The editable host list (`discovery.md` 14.1). Fresh sign-in, `confirm_address`. In Slice 1 a host enters the list through `POST /api/v1/discovery/query`, which the person starts with the host's key and address typed in |
| `PATCH` `privacy.route` | `tor` later reserved | |

Server `state`: `ok`, `catching_up`, `lagging`, `disagrees`, `unreachable`.

**How an operator is established** (review F5). The two-operator rule must not rest on the person's word, or on a session's: one session could otherwise replace both public servers with two servers one party runs.
- A **built-in** server's operator is the one named in the program's built-in list (`docs/CHAIN-SERVERS.md`), fixed at build time.
- Every server the person adds, an own server and an own node included, has the operator **`you`**, one operator for all of them, whatever name it is given.
- The chain view counts as two operators only when the agreeing servers include **at least one built-in server**, and at least two distinct operators in all (11.2, `agree`). So the person's own servers can add a second view, never replace the public one, and a session that adds servers cannot make a view of its own choosing trusted.

#### 20.3.1 Chain sources, as built (D-chainwire-3 to D-chainwire-21; 2026-12-24, fix rounds 1 to 4 2026-12-25, tentative)

Built before 1.0.0's server calls: the chain sources are read and changed whole. A **source** is one of three kinds, each with its settings in one line of text, the same form the command line (`--chain-url`, `--chain-electrum`, `--chain-node`) and the settings store use (D-chainwire-5); the command line also takes `,operator=NAME`:

| `kind` | `settings` | Notes |
|---|---|---|
| `esplora` | `URL` | `https://`; `http://` to this machine only. No name or password in the address (`@`), no query or fragment (`?`, `#`): a key there would be stored and shown |
| `electrum` | `HOST:PORT[,tls=on\|off][,pin=HEX]` | TLS on by default. `pin` is the SHA-256 of the key the server shows, 64 lowercase hex digits |
| `own-node` | `HOST:PORT\|unix:/PATH,cookie=/PATH` or `…,user=NAME,password-file=/PATH` | The person's Bitcoin Core node on this machine. Never a password: `password=` is refused with `bad_value`; the password is read from a file (below). A node on another machine (`remote=yes`, with `tls=on`) is set on the command line only ([DEVIATION] D-chainwire-15) |

**Operators (review M1, 20.3).** Every source set through this call has the operator **`you`**: `operator=` naming anyone else is refused with `bad_value`, and two sources at one host are refused too. A set from the settings is therefore **one operator**, however many sources it holds, and is saved only with `accept_one_source: true` (D-chainwire-4). Sources given on the command line count as distinct operators by their `operator=`, or else by their host; one source alone on the command line is taken as accepted by the person who typed it ([DEVIATION] D-chainwire-4), while two or more of one operator never reach a quorum and the start refuses them.

**Credential files (review H2, D-chainwire-12).** A `cookie=` or `password-file=` is read only if it is a regular file (the last name not a link), owned by the user the program runs as, closed to group and others (`chmod 600`), 1 to 202 bytes, and its real path lies under an allowed folder: `--bitcoind-datadir`, `$HOME/.bitcoin`, or `<data folder>/chain-credentials` ("/" never counts). A cookie is exactly `__cookie__:` and 64 lowercase hex digits; a password file is one line of at most 200 printable characters; one line end is allowed. Anything else is refused with `bad_value` and a reason that holds nothing of the file. The credentials are never sent to another machine over plain HTTP, and to another machine only with `remote=yes` (the same deliberate step as a server key).

**`GET`** adds to `chain` (D-chainwire-9): each server's `kind`, `behind` (blocks behind the highest tip read), `last_error` (plain words, or `null`), `settings` (the text above; a file is named by its path, never its contents), and for an Electrum server over TLS `key` (the key it showed, hex, or `null`) and `key_confirmed`. Server `state` gains `key_unconfirmed`, `key_changed`, `wrong_network` and `refused`; `catching_up` before the first read. `sources_disagree` (two sources show different blocks at one height, or the comparing backend says so; also a `chain` event), `compared` (two sources or more), `operators` (how many distinct operators the set has), `one_source` `{ "on", "accepted", "limit", "rule" }` (`on`: one operator), `waiting` (below), `pending` (below, or `null`; with `confirmed`), and `start_uses` (`command_line` when the program was started with sources, which then win at the next start; `settings` otherwise). `version` is the settings' version.

**Every change is kind A (4.8; review M1).** `PATCH`, the key call, accept-one-source and swap-now carry the `passphrase` in the request (`401 wrong_passphrase`, `429 rate_limited`), after every other check has passed, and nothing changes before it is checked.

**`PATCH`**: `{ "based_on_version", "confirm_hosts": [ "<address>", … ], "passphrase", "chain": { "sources": [ { "kind", "settings" } ], "accept_one_source": true } }`, one to four sources, no source twice. `confirm_hosts` repeats, in order, the address of every source as the person was shown it (the settings up to the first comma); `409 confirm_mismatch` at `/confirm_hosts` otherwise. Without `accept_one_source: true`, `409 one_source_not_accepted` with `params.limit` and `params.rule`. `listings`, `hosts` and `privacy` still answer `501 not_in_this_release`. Errors: `changed_elsewhere`, `bad_value` (`params.reason`, which never repeats the text sent), `unknown_field`, `missing_field`, `internal` (the settings could not be saved; nothing changed). The sources are saved at once (the next start uses them) and become the **pending** set:

- **The change while factories are open (D-chainwire-6).** The sources in use keep answering every watch and deadline check until **every** new source has synced to the tip the wallet follows: its tip at or above that height, and its block at that height the same block. Then, at a moment when nothing waits on the old sources (no broadcast without its result; the penalties a tip sends again do not count and go over to the new sources, `channel.md` 10.3b rule 9), the new ones take over, every watch is set again on them, and the wallet's scan moves to them (review b M-1). A new source that cannot be reached, is on another network, or shows a key not confirmed holds the change back, and `pending.why` says so; the old sources go on. `pending.state`: `syncing`, `held`, `ready`. A later `PATCH` replaces the pending set; one equal to the sources in use clears it.
- **Swap now (review M2, D-chainwire-16).** When the sources in use are gone or wrong, the same-block rule could hold a change back for ever. `POST /api/v1/settings/connections/chain/swap-now` `{ "confirm": "swap_now", "confirm_version": <version>, "passphrase" }` puts the pending set in use without that rule, once every new source answers (`409 pending_not_answering` otherwise, `nothing_pending`, `changed_elsewhere`). Logged as a forced swap.
- Mainnet is refused for every kind; a source on another network than the program's is `wrong_network` and never used.

**`POST /api/v1/settings/connections/chain/key`** (D-chainwire-7), kind A: `{ "address": "HOST:PORT", "key": "<64 hex>", "confirm_key": "<the same>", "passphrase", "accept_one_source": true }`. An Electrum server over TLS is used only with a key the person confirmed: the first contact shows its key (`key_unconfirmed`), and a server that later shows another key is refused (`key_changed`) until the person confirms the new one, whatever a certificate authority says (the safer choice of D-electrum2-3). Only the key the server showed is accepted: `409 key_not_shown` otherwise; `confirm_mismatch`; `404 not_found` for no such source. The confirmed key is saved with the source, and the set with it, now the person's (`you`), becomes the pending set; `accept_one_source` is needed unless the saved set had it.

**The own node's transaction index is confirmed for each answer (fix round 4).** A person's node can be started again without `-txindex` inside one poll gap with no request failing, and Bitcoin Core answers `getrawtransaction` with the same error -5 for "no such transaction" and for "confirmed, but there is no index". The own-node source therefore reads `getindexinfo` at the start of every call and takes a -5 as "nowhere" only in the words Core uses when the index answered (`No such mempool or blockchain transaction`); otherwise it searches the blocks, and where the search cannot reach it answers 16, "needs another source": the watch is told pending and the person sees the source needs another. It never answers "not spent" or "unknown" from an index it has not seen answer. A 401 (a new cookie), a 503 or "warming up" makes the next call connect from the start.

**The first tip read at a start (D-regfix-1, D-regfix-2, tentative).** *Sources that contradict each other* (another block at one height, or tips more than 3 blocks apart) refuse the start: `cannot read the chain tip: servers-disagree`, exit 5, nothing started; so does an answer that does not hold (malformed, another network). *A source that is only gone* (unreachable, or needing another source) while another answered its block 0 does not refuse it: the program starts waiting (`chain-waiting why=...`), as below, with no tip; until one stands a host's lobby open or start answers `coins_unknown` (8.1), because a round begun without a tip is refused and its lobby cancelled. No source answering refuses the start (`no chain source could be checked`).

**One source unreachable: waiting (review H1, D-chainwire-3).** No source's word is ever believed alone by itself: there is **no automatic drop** of an unreachable source, however long it is gone. With two operators or more, when every source of one is unreachable (or says it needs another source) and another answers, the comparing backend gives no answer that depends on the other's word, the chain is in doubt (strip `unreachable`, [DEVIATION] D-chainwire-14), and `chain.waiting` says so: `{ "on": true, "unreachable": "<address>", "since", "accepted": false, "accepted_at": null, "accepted_source": null, "accepted_absent": null, "last_ended": null, "limit" }`, logged `chain-waiting on`. A source may be believed alone only for what it proves (D-chainwire-13):

| Source alone | Believed for | Never for |
|---|---|---|
| Own node (Bitcoin Core checks every block itself) | Inclusions: the tip, a block's hash or header, a confirmed transaction, a confirmed spend, a transaction's bytes, a proof | Absences: not found, not confirmed, in the mempool, unspent, a script's outputs or history |
| Electrum server | Nothing (its proofs check against headers it serves itself, which on signet and testnet prove nothing) | Everything |
| Esplora server | Nothing | Everything |

Fee estimates always need the full quorum. Deadline duties keep going in the fund-protecting direction: a transaction already handed out to protect funds is broadcast through every source, and one acceptance is enough; but no new tip or confirmation is believed on one source's word, so a deadline that a new height would trigger waits for the second source or the person ([CRITICAL] D-chainwire-3, owner options below).

**Verified spends from one source (fix round 3 replaces fix round 2's "self-proving evidence"; [CRITICAL] D-chainwire-17, D-chainwire-18, D-chainwire-19).** When the sources do not settle a spend of a watched output (one unreachable, one saying "unspent", lag, a disagreement, or two spenders), each source that names a spender is asked for the spender's bytes and for the spent transaction's. A channel's funding output is besides looked at in each source by itself, every two minutes, whatever the other sources do, and a spender named there is verified in the same way, agreed or not (`docs/notes/chain-port.md` 18.1). The spend counts as **verified** only if: the bytes hash to the named txid; the named input spends the watched outpoint; the spent transaction is given and hashes to the outpoint's txid (so the output's amount and script are the real ones); and the spender's **signature verifies** against that output. The wallet verifies exactly one form, the form every spender of an output it watches for a protective answer has: a transaction with one input, an empty scriptSig and one 64-byte witness item, spending a P2TR output by its key path, the item a valid BIP 340 signature by the output key over BIP 341's signature hash (hash type default, no annex) with the output's amount and script, checked by the signing library's own `gz_sign_tx_verify`. Anything else is **not verified** and is treated as one source's unconfirmed claim that triggers nothing: a source that withholds either transaction; a made-up signature; a spender with several inputs (another input's spent output is unknown, and BIP 341 commits to every input's amount and script); a 65-byte signature or an annex (none of the wallet's spenders has one); a script-path spend (a tapscript leaf would have to be executed, and the project has no script interpreter: [OPTIONS] D-chainwire-20); any non-P2TR output. Every distinct verified spender is kept (up to four per output: double-spends of each other, at most one can confirm), so a liar's spender never hides an honest source's; a spender that fails never takes a place. A verified spend is told per spender as its own event, `GZ_CHAIN_SPEND_ONE_SOURCE` (the log says `chain-spend-one-source ... verified=1`), never as an ordinary spend: when first seen and, while it is still reported and the sources still do not agree, **again every ten minutes** (fix round 4, [OPTIONS] D-chainwire-21: about one block, the pace at which an agreed breach's penalties are sent again at each tip), so that a penalty whose first broadcast failed, or a rung whose lock had not passed, is sent again while the other source stays away. The telling-again ends when the sources agree (the ordinary report and the channel part's own resending until the penalty is buried take over), or when the spender is no longer reported; it is bounded to one event per kept spender per ten minutes, and a penalty the network already holds or has confirmed is simply refused. One no longer reported is forgotten (and told again if it comes back). Nothing is stored on it anywhere. In the core it reaches the channel part only, and the channel part answers only a breach: each penalty of the revoked commitment is broadcast (the network refuses a penalty unless that commitment is really out). Every other state change waits for the spend the sources agree on (an ordinary `OUTPOINT_SPENT`), or for the one source the person accepted. What a verified spend from one source may trigger, per watched output:

| Watched output (who watches) | Its legitimate spenders | Verified from one source? | A verified spend from one source triggers | Waits for the agreed spend (two sources, or the accepted one) |
|---|---|---|---|---|
| A channel's funding output `channel_id:0`: P2TR, the MuSig2 key of member and host, key path only (`gz_ch_funding_script`). The member's channel part; the locked watcher | A commitment (revoked or current), a cooperative channel close: one input, key path, 64 bytes | Yes | A revoked commitment: every rung's penalty broadcast at once (`chan-penalty-one-source`, `lwatch-penalty-one-source`). The current commitment, a close or an unknown spender: logged only (`chan-spent-one-source`); payments go on | The channel on chain (payments stop, balance hidden: `on_chain`, saved), the breach held (its retry at each tip, dropping a breach), spends recorded, the locked watcher's claim and pending penalty, watches on the commitment's outputs, the view |
| The factory's funding output: P2TR, all signers' MuSig2 key, key path. The close slot; the funding engine | The kickoff (tree root), the cooperative close: one input, key path | Yes | Nothing: logged at the program only | A close answered "chain" (`spend_seen`), the funding's spender, Live/Dead |
| Tree and kickoff outputs. The exit engine, the host path | The next tree transaction (key path); the host's timeout (script path) | Key path yes, script path no | Nothing | Every exit fact, step, sweep and fee bump; "taken" |
| A revoked commitment's outputs (penalties' inputs, second stage). The channel part, the locked watcher | HTLC second-stage and delayed paths (script path), the penalty | No (script path) | Nothing | The second-stage penalty, a penalty's input spent or buried, claim facts |
| The wallet's coins and a funding's inputs. The funding engine | Wallet spends, often several inputs | No (several inputs) | Nothing | Inputs spent, the spend-back fee level |

[CRITICAL] D-chainwire-19, for the owner: a verified spend from one source of a funding output or a commitment is strong evidence (only the key holders can sign it), yet this build lets it trigger only the penalty. Options: (i) as built: penalty only, everything else waits for the agreed spend; (ii) also hold NEW payments on that channel temporarily (in memory only, never saved), cleared when the source stops reporting the spender or after a bound, and lifted or made permanent by the agreed report; (iii) also tell the person at once ("a chain source reports your channel closing; waiting for a second source") and poll that output faster. Recommendation: (i) now, (ii) and (iii) as a follow-up with their own tests. What one source may never establish, verified or not: a depth, "unspent", "not found", or anything that makes the wallet stop watching, release, credit, refuse a close, start an exit or consider a duty finished.

**`POST /api/v1/settings/connections/chain/accept-one-source`**, kind A: `{ "confirm": "accept_one_source", "confirm_unreachable": "<the address shown>", "passphrase" }`. The person accepts, with the limit in words, that the other sources answer alone. The acceptance is recorded (`accepted`, `accepted_at`, log `chain-one-source-accepted`) and shown. It **names its case** (fix round 2, review High A): the sources answering at that moment (`accepted_source`, their kind, address, operator and confirmed key) are believed alone only while exactly the partner absent at that moment (`accepted_absent`) is absent. It **ends by itself** (`chain-one-source-ended`, `last_ended`) when the partner answers again (`back`), when an accepted source stops answering (`accepted_source_unreachable`) or shows another key (`identity_changed`), when the sources change (`swap`), or at the first request where any other source answers alone (`another_source_alone`: the comparing backend tells the program exactly which sources answered and which were absent). Any other one-source case is `waiting` again and needs a new acceptance with the passphrase. `409 not_waiting` when nothing waits; `confirm_mismatch` at `/confirm_unreachable`.

**At the start (review M3).** A source that cannot be reached, or an Electrum key not confirmed, no longer stops the program: it is logged (`chain-source-not-checked`) and the program starts in the waiting state. Only a source on another network, or no source checked at all, stops the start.

**The strip (D-chainwire-8, [CRITICAL]).** The program has no built-in server list, so 11.2's `agree` cannot be reached: with two sources compared and agreeing the strip still says `one_source` (servers and operators counted honestly), `disagree` when they differ, `unreachable` when none answers or while waiting. The owner settles whether sources given on the command line may stand in for built-in ones.

**Owner options for D-chainwire-3 [CRITICAL].** (i) As built: no automatic drop; the person's acceptance or the second source. (ii) A deadline-only clock in the engines, so a deadline acts on time alone while waiting (core/exit; outside this job). (iii) An automatic acceptance near a deadline. Also open: whether one source's "spent, not confirmed" may trigger a penalty while waiting.

### 20.4 Application: `GET`/`PATCH /api/v1/settings/application` (1.0.0)

| Field | Values | Notes |
|---|---|---|
| `units` | `sat`, `btc` | |
| `fiat` | `off`; currencies later reserved | Shows nothing on test networks |
| `theme` | `system`, `light`, `dark` | |
| `language` | `en` | |
| `sign_out_after_idle_s` | `null` (never), 900, 3600 | Idle **sign-out** (4.7). Draft 4 called it `lock_after_idle_s`. Slice 1 has no Settings call and uses 900 |
| `wallet_lock_after_idle_s` | 300, **900** (default), 3600; `null` (never) on test networks only | The **idle lock** (4.10 IL-2; B0-4, OD-30). Longer or `null` is kind B with `confirm_wallet_lock_after_idle_s`. Built before the rest of this call, alone (4.10 IL-2) |
| `interface` | `{ "port": 39735, "ipv6": true, "tunnel_port": null }` | Fresh sign-in, with the new value echoed; takes effect at the next start. The address is not a field: loopback only. `tunnel_port` (3.3): while set, no session hand-over between tabs (4.4). Read-only beside it: `peer_check` (3.4) |
| `hosting_place_on_phones` | `tab`, `header_until_hosting` | Decision 6 |

| Call | Release | Notes |
|---|---|---|
| `GET /api/v1/about` | 1.0.0 | `{ "version", "dedication": "…", "credits": [ … ], "licences": [ { "name", "text" } ], "diagnostics_default": "on"\|"off" }` (decision 7; `diagnostics_default` 2026-12-08, `spec/diagnostics.md` 3.2) |
| `GET /api/v1/logs` | 1.0.0 | `?cursor&level=info\|warn\|error`. The program's own log lines, which hold no secrets (5.5) |
| `GET /api/v1/glossary` | later reserved | The interface holds the words in 1.0.0 |

### 20.5 Diagnostics (1.0.0, built early; 2026-12-08)

Diagnostic mode and the diagnostic trace are `spec/diagnostics.md`'s. Every call here follows that document's rules; in short: nothing is recorded while the mode is off (DG-R2); the trace never holds a secret (DG-R4); reading needs an unlocked wallet; an export is made only when the person asks, and the program never sends it anywhere (DG-R9).

**`GET`/`PATCH /api/v1/settings/diagnostics`**

```json
{
  "version": 5,
  "on": true,
  "source": "person",
  "until": 1794438000,
  "build_default": "on",
  "state": "writing",
  "cap_bytes": 524288000,
  "keep_days": 30,
  "used_bytes": 81264640,
  "oldest_at": 1794100000,
  "dropped_this_run": 0
}
```

| Field | Values | Notes |
|---|---|---|
| `on` | `true`, `false` | Read-only; set by `mode` |
| `mode` (write only) | `off`, `1h`, `24h`, `until_restart` | Ordinary session, no fresh sign-in: nothing leaves the device. `off` and `until_restart` last until the next start; only a timed on survives a restart, until its `until` (`spec/diagnostics.md` 3.1). The build default never applies on mainnet. Each change makes a `settings_changed` activity entry |
| `source` | `build_default`, `person`, `command_line`, `null` when off | |
| `until` | A time (seconds) or `null` (until restart, or off) | The earlier of this and the chosen duration of monotonic time ends it (`spec/diagnostics.md` 3.1) |
| `build_default` | `on`, `off` | `GZ_DIAG_DEFAULT_ON`, read-only |
| `state` | `off`, `writing`, `holding_until_unlock` (no trusted key yet, `spec/diagnostics.md` 9.4), `failed` (the writer stopped for this run, 10.2) | Read-only |
| `cap_bytes` | 67,108,864 to 4,294,967,296 | Default 524,288,000 (proposed) |
| `keep_days` | 1 to 365 | Default 30 (proposed) |
| Read-only: `used_bytes`, `oldest_at`, `dropped_this_run`, `segments_unreadable`, `entries_invalid` | | `entries_invalid`: entries the reader refused (`spec/diagnostics.md` 9.7) |

`status.diagnostics` (11.1) is `{ "on", "source", "until", "state" }`; `null` when the mode is off and `state` is not `failed`. It is served while locked too, with or without a session: it holds no amount, date of a factory or identifier (storage 8.6 item 3). The interface shows the banner of `spec/diagnostics.md` 3.4 whenever `on` is `true` or `state` is `failed`.

**Reading** (unlocked only; `423 wallet_locked` while locked)

| Call | Request | Answer |
|---|---|---|
| `GET /api/v1/diagnostics/entries` | `?level=redacted\|full&factory&lobby&channel&component&type&from&to&cursor&limit` (9's paging; `limit` at most 500). `level` defaults to `redacted`; `full` needs a fresh sign-in (4.8). A search by txid or outpoint is `full` only | `{ "level", "entries": [ … ], "next_cursor" }`, newest first. Each entry is `spec/diagnostics.md` 4's object after the reader's validation (9.7), in the redaction of 12.2 at `redacted` |
| `GET /api/v1/diagnostics/chains/{corr}` | `?run&level` (as above) | `{ "run", "corr", "level", "entries": [ … ] }` in order of `seq`; the interface draws the tree by `cause`. At most 5,000 entries, then `truncated: true` |

**Export and erase**

| Call | Request | Answer | Errors |
|---|---|---|---|
| `POST /api/v1/diagnostics/exports` | `{ "request_id", "level": "redacted"\|"full", "from", "to", "filters": { "factory", "lobby", "channel", "component" }, "confirm_level" }`. `full` needs a fresh sign-in (4.8) and `confirm_level: "full"` | `202 { "export_id", "state": "making" }`; a `diagnostics` event when ready | `fresh_sign_in_needed`, `confirm_mismatch`, `wallet_locked`, `diagnostics_empty` (nothing in the range), `429 export_busy` (one export being made and one ready per session, two in the program), `413 export_too_large` (over 64 MiB compressed, proposed: narrow the range) |
| `GET /api/v1/diagnostics/exports/{id}` | | `{ "export_id", "state": "making"\|"ready"\|"failed", "level", "entries", "bytes" }` | `not_found` |
| `GET /api/v1/diagnostics/exports/{id}/file` | | The file of `spec/diagnostics.md` 12.3, `application/gzip`, `Content-Disposition: attachment`, `Cache-Control: no-store`. Built and kept **in memory only**, never on disk (`spec/diagnostics.md` 12.4); kept for 10 minutes after it is ready or until downloaded once, whichever is first, then wiped; a lock or stop wipes it | `not_found` |
| `POST /api/v1/diagnostics/erase` | `{ "request_id", "confirm": "erase_diagnostics" }`, fresh sign-in | `{ "segments_deleted", "bytes_freed" }`. Deletes every closed segment and starts a new one if the mode is on. The interface says that copies of the device's files made elsewhere stay readable with the passphrase or the words | `fresh_sign_in_needed`, `confirm_mismatch` |

- The command line has the same calls (`gazpacho diag …`, `spec/diagnostics.md` 3.3).
- No call sends a trace or an export anywhere; there is no upload call, now or reserved.
- The API server's own request entries (`api.request`) never hold a body, a header value or a query value (`spec/diagnostics.md` 5.9).

---

## 21. Discovery

The demo wallet's path is design C (`discovery.md` section 14.1): the built-in, editable host list; invitations; optionally Nostr listings; direct queries over BOLT 8 (`lobby_index_request`, then `listing_request`, then `hello`). No beacons, overlay or store nodes in 1.0.0's demo.

| Call | Release | Request | Answer | Errors |
|---|---|---|---|---|
| `GET /api/v1/discovery` | 1.0.0 | | `{ "hosts_known": 6, "polling": "on"\|"off", "last_refresh_at", "nostr": "off"\|"on"\|"no_relays", "sources": [ { "kind", "state" } ], "privacy_note": "direct" }` | |
| `POST /api/v1/discovery/query` | S1 | `{ "host": "<key>@<address>:<port>" }`, or `{ "host": "<key>" }` for a known host | `202` **at once**, `{ "query_id": "q_12", "state": "asking" }`. The query runs in the background; `discovery` events (with the query's id) say when it changes | `bad_host_address`, `wrong_network`, `rate_limited` (below) |
| `GET /api/v1/discovery/queries/{id}` | S1 | | `{ "query_id", "state": "asking"\|"answered"\|"failed", "lobbies": [ local ids ], "failed_because": null\|"host_unreachable"\|"key_mismatch"\|"timed_out", "asked_at", "answered_at" }`. `key_mismatch`: the connection's key is not the one given. `timed_out` after 30 s without an answer. Kept for the run | `not_found` |
| `POST /api/v1/discovery/refresh` | 1.0.0 | `{}` | `202`. Polls the host list within DQ2's limits, and Nostr if on | `rate_limited` |
| Nostr annex on/off | 1.0.0 | `PATCH /api/v1/settings/connections` with `listings.nostr.on` | | |
| `GET /api/v1/discovery/hosts` | later reserved | Store nodes' `host_list` (design D) | | |

- **Rate limits.** Queries the program makes by itself follow `discovery.md` DQ2's informative defaults (at most once per host per hour, at most 32 hosts per hour). A query the person starts is allowed once per 10 s per host: that limit is **this API's own, proposed**, not part of DQ2, and is to be recorded in `discovery.md` when that specification is next revised.
- A query by key and address adds the host to the known list (saved, 7.5) once it answers with the given key.
- Every lobby found is checked in full before it is shown (`terms.md` section 7); a listing that fails is dropped and counted in `sources[].dropped`.
- Withdrawals are applied wherever they come from (`discovery.md` 5.3).
- The interface must say that asking a host shows it this machine's network address unless Tor is used (later reserved). `privacy_note` is `direct` until then.
- `address` here is a DNS name, an IPv4 or bracketed IPv6 literal, or an onion name, as in `discovery.md` 17. The interface never invents one.

### 21.1 Lobbies found by listing (discovery piece 3, **proposed**, D-disc3-6)

The program polls hosts for their signed lobby index and listings (`discovery.md` 6.1, kinds 129 to 135; DQ2's limits): the built-in list (empty until a public signet host exists, D-disc3-3), every host given with `--disc-host KEY@ADDR:PORT`, and every host named in `POST /api/v1/discovery/query` (the person's choice: listed before polled hosts' coinless listings, M-2). A listing is shown only after it passed every reader check (`discovery.md` L1 to L8 and A1 to A6: the host's signature, the chain, its expiry, a coin anchor checked through the chain source, any withdrawal). The shown set changes with the tip and the clock; each change is a `lobby` event with no id.

- **`GET /api/v1/lobbies`** adds, after the lobbies the core holds, one item per shown listing: `{ "id": "lob_listing_<16 hex>", "source": "listing", "verified": true, "host_key", "host": "<key>@<address>" | null, "lobby_digest", "listing": { "start_height", "expiry_height", "coin_backed", "coin_value_sat", "from": "host_list" | "host_you_added" }, "terms": { "alias": { text, by: "host", checked: false } | null, "profile", "target", "minimum", "deadline", "channel_sat", "lifetime_blocks", "tree_feerate" }, "join_by": "discovery_query" }`. `GET /api/v1/lobbies/{id}` answers the same object for such an id. The item is display only: to join, the interface sends `POST /api/v1/discovery/query` with `host`, which brings the lobby in through the host's own signed terms (`terms.md` 7), and joins that lobby as any other. Items found by listing have no `you`, `fit` or `doing`: those come with the core's lobby.
- **Host lobbies** (`GET /api/v1/host/lobbies`, 15.2) gain `listing`: `null` (not listed), `"waiting"` (a signature is asked), `"listed"`, `"withdrawn"`, or `"not_enabled"`: the signer has no purpose for signing a listing yet (`discovery.md`, D-disc1-1, an open owner decision), so a release program lists nothing and says so.

---

## 22. Status values the safety wording needs

The critique (`docs/reviews/ux-critique.md` sections 4 and H.3 to H.7) lists sentences the interface must be able to say and others it must never say. Each needs a value the program reports, distinct from its neighbours. This table is the check.

| Wording need (critique) | Distinct value | Must not be confused with |
|---|---|---|
| "Signing did not finish": signatures went out, no result | `doing.code = signing_unfinished`; `you.outcome.code = signing_unfinished`; `round.state = unfinished`; attention `signing_unfinished` | `refused_at_check`, `aborted_before_signatures`, `refused_by_host`, `lobby_cancelled`/`cancelled` (the only places "nothing was signed; nothing moved" is allowed, and `cancelled` only when no partial signature was ever sent in the lobby) |
| A move try that did not finish | `move_unfinished` (doing, factory state, move state) | A failed try before signatures (`move.tries[].result = failed_before_signatures`) |
| Live only when the funding is buried and the tree is held (C11) | `awaiting_funding` against `live` | "If the host publishes the funding, it goes live" has no value: publishing is `funding.state = broadcast`, not live |
| A host's `cancel` after this member's partial signatures went out | `you.outcome.code = signing_unfinished` (then `abandoned`, `dead` or `started`) with `cancel_received: { reason }`; `doing.code = signing_unfinished`. Decided from the member's own `exposure` record (14.1) | `cancelled`, `lobby_cancelled` |
| Unfinished start that never gets funded | `creation_abandoned`, `creation_dead` | `lobby_cancelled` |
| An abandoned creation can still go live | `still_watched = true` on the outcome, the factory and `doing.params`; `doing.code = creation_abandoned` does not expire while it holds (11.2) | "Over", "ended", `dead`; `idle_no_factory` |
| A factory being formed is not money one can use | `money.forming_sat`, apart from `can_send_sat` and `inside_factories_sat` | Live balance |
| "Nobody is watching" | `watching.state = nobody_offline` | `this_app`; `nothing_to_watch` (no factory: nothing needs watching) |
| Locked, still watching (1.0.0): "It still watches and starts leaving by its dates, but cannot finish leaving, move, answer your host, sign or pay; unlock by [unlock_by]" | `wallet = locked`; `watching.state = watcher_locked`; `doing.code = wallet_locked` with `params.watcher`; `watching.headline`; `watching.unlock_by` (4.7) | `this_app` (unlocked, which also finishes exits, moves and answers the host); `nobody_locked`. Never "leaves in time" |
| Locked, nobody watching (every Slice 1 build) | `watching.state = nobody_locked` with `reason` (`no_bundle`, `no_key_store`, ...); `doing.params.watcher = off`; headline `nothing_needs_you` (Slice 1 wording) or `nobody_watching_locked` | `watcher_locked`; `this_app`; `nothing_to_watch` |
| The host closed the channel while locked: the balance waits, with no deadline (1.0.0) | `doing.params.watcher = host_closed`; headline `host_closed` | `waiting_for_unlock` ("after block H_leaf the host can take this balance", no longer true once the host's commitment confirmed) |
| Leaving alone cannot be paid for, is late, is held back, or was missed (1.0.0) | Attention `exit_needs_fee_coin`, `exit_step_late`, `exit_step_held_back`, `exit_fee_budget_reached`, `exit_missed` (11.4) | `leave_step_due`; one another |
| A void tree after a live factory's funding was double-spent (1.0.0) | `ended_how = void_funding`; attention `funding_double_spent` | `host_timeout`; `creation_dead` (never live) |
| What a locked watcher has done | `doing.params.watcher` = `publishing_tree_steps`, `waiting_for_unlock`, `answering_old_state`, `paying_fee`, kept until unlock | `watching` |
| Only the last step is left, and it needs the passphrase | `doing.params.watcher = waiting_for_unlock`; headline `waiting_for_unlock` (`at_risk`) | `publishing_tree_steps`; any wording that says the exit is done |
| Files older than the wallet's last saved state: never "your wallet is fine" | `wallet = files_behind` with `params.cause`; `doing.code = files_behind`; headline `files_behind` | `locked`; `ready` |
| Some answers to old states are missing while locked | `watching.reason = penalty_file_short`; headline `penalty_file_short` | `watcher_locked` with `reason: null` |
| A restored wallet does not know its factories | `watching.state = nobody_restoring`; attention `restored_factories_unknown` | `nothing_to_watch` |
| Nobody can watch because the chain view is in doubt | `watching.state = nobody_chain_in_doubt` | `nobody_offline` |
| Watching has fallen behind | `watching.health = behind` | `up_to_date` |
| "Open it again well within a day" | `watching.open_by` (a date with the margin already taken off), `safe_absence_blocks` | The whole safe absence |
| "Only while it is running and has coins for fees" | `at_zero.needs = ["app_running", "fee_coins"]`; `exit.needs`; `fee_cover` | A date with no conditions |
| "Your money has not moved" must not be said when the chain view is in doubt | `money.chain_view = in_doubt`, which holds for `connection.chain.state` = `catching_up`, `one_source`, `disagree`, `unreachable` and `offline_by_choice` (the normative table of 11.2) | `trusted`, which holds only for `agree` and `lagging` |
| Servers disagree against only one answering | `disagree` against `one_source` against `unreachable` | Each other |
| "Answering is not winning" | `trouble[].answer = sent \| confirmed \| buried` | A single "answered" |
| Left behind | `left_behind` (doing, factory state, move state) | `will_not_move` (the app chose not to move because terms do not fit) |
| "Nothing appears to have gone wrong while you were away. Check below." | `while_closed.verdict = nothing_found`, which needs `found` empty, `checked = all` and `beyond_safe_absence = false` (11.5) | `found`, `could_not_check`, `beyond_safe_absence`, each also shown on its own field |
| Restore: "Your balance is not confirmed yet" | `wallet = restoring`; factory `restoring_unconfirmed` | `live` |
| "Payments are paused by the host … no date" | Attention `payments_paused_by_host`, tier `important`, never `act_now` | `round_unfinished` (paused by the app itself) |
| A pending payment with an uncooperative host | Payment `state = stuck`, `may_need_chain = true` | `pending` with a promised date |
| Fits only now | `fit.class = fits_only_now`, not counted in `fit_summary.fit` | `fits` |
| Ready but not counted | `doing.code = in_lobby_not_counted`; `you.counted = false` | `in_lobby_waiting` |
| Cancelled: not your doing | `you.outcome.not_your_doing = true` | `left` |
| A refusal with both numbers | `failures[] = { condition, yours, offered }` everywhere a refusal appears | A bare code |
| Pause is held while signatures are out | `pause.state = held_for_signing`; `doing.code = signing` | `off`, `on`; `doing.code = paused` |
| Paused, with something at risk | `doing.code` priority (11.2): every at-risk value outranks `paused` | `paused` hiding an unfinished round |
| Signed out, the app still signs and watches | `GET /session` `signed_in: false` with `wallet: unlocked`; `watching.state` as unlocked (review N8: draft 2's row "A locked app still signs" stated the opposite of 4.7) | `wallet = locked` |
| A lock waits for a round to end, or for a received payment to settle | `lock.state = held_for_signing` with `lobby_ids`, or `held_for_payment` (1.0.0), in `GET /session` and status; sessions still valid | `wallet = locked` |
| A host's claim that a member was silent | `round.state = failed` with counts, shown as the host's claim | A finding by the app |
| Host-written text in the app's voice | `{ text, by: "host", checked: false }` on every such string | Plain strings |
| Required only with a date | Attention tier `act_now` always has `due` | `important` |
| The core stopped | `wallet = node_stopped`, `doing.code = node_stopped`, `503 node_stopped` | A blank screen |
| The lobby started while this seat was locked | `you.outcome.code = not_unlocked_in_time`; `doing.code = not_chosen` with `params.reason = not_unlocked_in_time` | `not_chosen` for a full lobby; `refused_at_check` |
| A locked seat, out of the count until the person readies with the passphrase | `you.gate.state = closed`; `doing.code = in_lobby_not_ready` with reason `not_unlocked`; attention `unlock_to_take_part`; host `seats[].state = locked` | `in_lobby_waiting`, which promises signing without the person; `refused` |
| A host sees a member refuse, not leave | Host `seats[].state = refused` with `refusal` (both values when sent); attention `member_refused` | `left` |
| Removed by the host | `doing.code = removed_by_host`; `you.outcome.code = removed` | `left`; `refused_by_host` |
| What the host signed about its lobby, against what the app saw | `accountability.signed`, `accountability.source`, `accountability.contradictions` | A finding of the app; unsigned counts as proof |
| Several lobbies: which one the strip names | `doing.role`, `status.lobbies[]` | One "the lobby" |
| What `at_join` protects (review M1): "Only then does it make that lobby's signing key … While Gazpacho is unlocked it still holds your wallet's seed, so this stops signing you did not mean, not someone who controls this computer" | `member_signing = at_join`; the words of 14.3, interface rule 5, on the join, ready and Settings screens | Any wording that says the keys are locked away or that nothing else can sign |
| Slice 1 accountability is not a record (review M2) | `accountability.signed = false`, `counts = null`: no count, total or "nobody was removed" line; the member's own removal as "The host said: …" | "Removed by the host: 0"; an unsigned count shown as proof |
| Live updates have stopped (review M5) | The stream state "not following", after a take-over answered `429` with nothing relayed | "Following the app" |

A contract test (23.4) checks that every value in this table can be produced by the simulator and is rendered by the interface with its own wording.

---

## 23. Tests

No browser or operating-system test was run for drafts 3 and 4 either: the behaviour below rests on the documents cited at the top. Items 23.2.4, 33, 34 (the session transport), 32 (streams), 36 (`Origin` under the referrer policy), 19 (lock and idle), 37 (first run), 45 (the same-user check) and 48 to 51 (draft 4's first-run, worker and confined-browser items), and every item of 23.6, are to be run first, with Playwright in Chrome, Firefox and Safari and by hand on the build server, before the program's session code is merged.

### 23.1 Functional

1. Every call in section 2.1 works against the simulator, and Slice 1's walkthrough runs **through the interface alone** (owner decision 11): create a wallet and see the words; the backup check; host opens (the passphrase in the request, funding echoed); three members query the host by address, join and ready; the start rule starts the lobby; signing; funding; live after `needed` confirmations. Twice from a clean start. A restore from the words on a fresh data folder brings back the on-chain coins.
2. A member whose conditions are not met: `join` answers `conditions_not_met` with both numbers; with conditions loosened after joining a lobby whose tree at signing breaks the conditions **as copied at joining**, `you.outcome = refused_at_check` and an activity entry with a saved copy. The same with a restart between the loosening and the signing: still refused (the copy is in the journal, 7.5).
3. `seen_current_digest` older than the current version: `terms_changed`; nothing is sent.
4. The copying rule: tightening conditions while joined leaves the lobby (`left_lobbies`); loosening changes nothing joined. Loosening without a fresh sign-in: `fresh_sign_in_needed`; with a wrong `confirm_loosens`: `confirm_mismatch`.
5. `request_id` repeated on join, open, start, cancel, send, pay: one effect, same answer with `replayed: true`. The same id on a different path, or on the same path with a different body: `409 request_id_reused`, nothing done. The same id after a crash between the save and the answer, and a restart: one effect, the saved answer.
6. `based_on_version` stale: `changed_elsewhere`.
7. Pause, for each row of the table in 11.3: the stated `leave`, `round_abort` or hold; `join` and `ready` answer `paused`; with partial signatures out the answer is `held_for_signing` and `doing.code = signing`, and the pause takes effect when the round ends. **Pause on, restart: still on, and nothing is joined or signed after the restart.** Resume without a fresh sign-in: refused.
8. Every reserved call answers `501` with the right release.
9. Paging: insert entries between two pages; no duplicate and no gap. Cursor after restart: `cursor_expired`.
10. Restore from a backup file (1.0.0): import a stale backup (guard ahead): `stale = yes`, `lost_seats` listed, `reset` event, factories `restoring_unconfirmed`.
11. Unknown request field: `unknown_field`. Unknown enumeration value in a mocked answer: the interface shows "unknown state", never success.
12. **Review F3.** A member sends `round_partial_sigs`; the host then sends `cancel` reason 3: `you.outcome.code = signing_unfinished` with `cancel_received.reason = signing_budget_spent`, `doing.code = signing_unfinished`, attention `signing_unfinished`; never `cancelled` or "nothing was signed". The same in a second attempt of a lobby whose first attempt released partial signatures. And `cancel` reason 3 to a member that sent only nonces: `cancelled`, "nothing was signed".
13. **Chain mapping.** For each value of `connection.chain.state`, the simulator produces exactly the `money.chain_view`, `watching.state`, signing permission and `doing.code` of the table in 11.2; `offline_by_choice` gives `nobody_offline`. A chain view of two user-added servers never reaches `agree`.
14. **Doing priority.** Every pair of `doing.code` values that can hold together, the higher in 11.2's order shows; in particular, paused with an unfinished round shows `signing_unfinished`. Sticky codes end after 24 hours or at the next join, also across a restart.
15. **Abandoned and still watched.** An abandoned creation whose funding is buried later goes live when the time checks pass; while abandoned, `still_watched` is `true` and `watching.state` is not `nothing_to_watch`.
16. **Start rule.** Target reached: ready check at once without any call; deadline with at least the minimum: ready check; below: cancel; `start` before the target with at least the minimum: early start; while paused: no check, cancel at the deadline.
17. **Echo, passphrase and fresh sign-in.** Every kind B call in the table of 4.8: refused without a fresh sign-in, refused with a wrong echo, accepted with both; over the local socket with the bearer token, accepted without a fresh sign-in but still refused with a wrong echo. Every kind A call: refused without the passphrase in the request **even within 5 minutes of a sign-in or `session/fresh`**, refused with a wrong passphrase (counted) or a wrong echo, accepted with both; the same on the local socket. A kind A request replayed by its `request_id` answers the saved result and runs no derivation.
18. **Request digest** (7.4): two bodies that differ only in member order, white space or escaping (`"é"` against `"\u00e9"`) give the same digest; RFC 8785's own examples reproduce; vector E15 reproduces (canonical bytes and digest); two kind A bodies that differ only in the top-level `passphrase` give the same digest; no byte of any passphrase, nor its SHA-256, appears in the request-id store.
19. **Setup session** (4.3): a setup session calling anything outside its list answers `not_setup_call`; after `create` the session is normal and a kind B call within 5 minutes needs no `session/fresh`; `reveal` and `check` right after `create` still need the passphrase. Close the tab between `create` and `finish-setup`, reopen the plain address: passphrase sign-in, then `finish-setup` works; no start token or code is accepted. The same with a restart in between.
20. **Unlock order** (4.7): a wrong passphrase leaves the watcher running throughout (1.0.0); with a saved pause on, a restart and unlock: no host connection is opened before the pause is applied; with the watcher having published a tree step, the commitment is broadcast before any host connection, also with the pause on; a forged log entry ("broadcast", "spent") that the chain does not confirm makes no record and no activity entry; a hosted lobby whose deadline passed while locked is cancelled once its members can be reached; a funding deadline that passed while locked gives `abandoned` once the chain view is trusted; the watcher's confirmed broadcasts appear in Activity.
21. **`creation_abandoned` while still watched** (11.2): 25 hours after an abandoned creation with `still_watched: true`, with nothing above it holding, `doing.code` is still `creation_abandoned`, never `idle_no_factory`; after joining another lobby and leaving it, again `creation_abandoned`. Once `still_watched` turns `false`, the 24-hour rule applies.
22. **Files behind** (4.7, review R3): with the mark file or guard deleted, and separately with the journal cut back after an anchored batch, `POST /session` with the right passphrase answers a `files_behind` session; status has the locked shape with `wallet = files_behind` and `doing.code = files_behind`; every call but the five of 4.7 answers `not_files_behind_call`; `start-as-restore` without the passphrase or with the wrong confirm is refused; with both it answers `restoring` and the next key derived is of a new epoch; signing out instead leaves every file byte for byte as it was. On the socket, `POST /wallet/unlock` answers `409 files_behind`. A key file with no journal starts as a restore without asking.
23. **Several lobbies** (14.4): join three lobbies and host two at once; each keeps its own conditions copy, mode and request ids; `status.lobbies` lists five with the right `role`, and `doing.role` matches `doing.lobby_id`; a ninth joined lobby answers `lobby_limit_reached`; joining a lobby this program hosts answers `own_lobby`; pause with two lobbies holding signatures answers both in `held_lobbies`; lock with two Open hosted lobbies answers `hosting_lobby_open` with both ids. No `already_in_lobby` or `already_hosting` is ever sent.
24. **`at_join`** (14.3): a ready with a wrong passphrase answers `wrong_passphrase`, and nothing reaches the host. With the right one, `you.gate` opens for that digest and the round signs without a call. When the check's last attempt ends the gate closes and the scoped factory key is gone (a test-build hook on the key port). A restart closes every gate, and each Ready seat sends `unready` reason 3 at once and again on the next `ready_check`. The host shows those seats `locked` and runs no check that they would make fail.
25. **Values changed, or a Retry to Open**: after a host's terms change, and for a new check after a Retry to Open, the gate is closed and the seat is locked until a ready with the passphrase. A proposal under other values gets no key.
26. **A check already answered runs to its end**: a wallet lock or a sign-out between the `ready` answer and the first partial signature does not fail the attempt. The lock answers `held_for_signing` from the answer.
27. **Mode A only through `PUT /api/v1/signing`** (review H1): without a fresh sign-in it answers `fresh_sign_in_needed`, and with a wrong echo `confirm_mismatch`. `join` and `ready` carrying any mode field answer `unknown_field`. `when_unlocked` answers `501` in Slice 1.
28. **Several readies with one passphrase** (14.4): after a restart with five locked seats, `POST /api/v1/lobbies/ready` runs one derivation and readies each, with an outcome per lobby; a wrong passphrase readies none. A replay of a passphrase-bearing call without the passphrase answers the current state with `replayed: true` (7.4). Funding is broadcast without a call once H1 passes (16a).
29. **A refusal seen by the host** (15.3): a member whose copied conditions fail at signing sends `round_abort` reason 9; the host's seat is `refused`, never `left`, with `at_stage: signing`, `which: conditions`, `signed: true`, the condition and both values when the record is present and `null` without it; attention `member_refused`, an activity entry, `round.params.refused = 1`. A `leave` reason 2 still gives `left`. An `unready` reason 3 gives `locked`. A refused seat that readies again is no longer `refused`.
30. **Suggested passphrase** (12.9): 10,000 suggestions, six listed words each, each passing storage 4.1's rules; word counts within a chi-square test of a uniform draw; no suggestion in the log, an event, the journal or the request-id store; the 21st call in a minute answers `rate_limited`; the interface makes no passphrase of its own (no generation code in `web/`).
31. **Setup after a restore** (12.1): `finish-setup` while `restoring` answers `{ "state": "restoring" }`, and the scan's end gives `ready`; without it the scan's end gives `created_not_finished`; a `wallet` event at each change.
32. **Why a session ended** (10.2): for each `reason`, the `session` event carries it, and a request with the ended token answers `not_signed_in` with `params.ended`; after a restart the same token gets `ended: null`; a failed words check answers `session_ended: true`. `wrong_passphrase` carries `retry_after_s` and `wrong_in_row`.
33. **First run, 10 minutes** (4.3): a wallet created with a first-run code; the program's own start token, presented for the first time within 10 minutes, gets `wallet_exists` (presented again after it made the wallet, it gets `token_used`, which raises the same warning; a junk token gets `bad_code` and no warning), `GET /session` still gives `first_run_launched_at`, and the interface shows the hijack warning; after 10 minutes and 1 s the field is `null` and the ordinary sign-in shows.
34. **Removed by the host** (11.2, 14.6): a seat removed before the ready check gives `doing.code = removed_by_host` with the reason, sticky as 21 to 26; `accountability` has `source: own_view`, `signed: false`, `counts: null`, `contradictions: []` and this member's removal in `removal_reasons`; the interface shows no count line.
35. **Starts soon** (11.4): a lobby 15 minutes from its deadline with the minimum ready raises `lobby_starts_soon` once, `important` for a locked seat, and clears at the ready check.
36. **A lobby row's `fit`** (14.2): a row that does not fit lists only its failing and fits-only-now rows with both values; a row that fits has `rows: []`.
37. **The idle lock** (4.10; 2026-12-11, fix round 1): T-B0-5 items 1 to 9, the hold unit tests, and R-B0-5 with its fee-spike, manual-lock, restart, forcing and unwatched variants, as 4.10 IL-10 states them.

### 23.2 Hostile browser and network

Run with Playwright and a raw HTTP client. Each expects the stated refusal, and no handler runs (the core sees no event).

1. `Host: rebind.attacker.example:39735` (DNS rebinding): `421 bad_host`, also for `GET /` and static files.
2. Missing `Host`; two `Host` headers; `Host: 127.0.0.1` without the port; `Host: 127.0.0.1:39736`; a `Host` naming the IPv4 unspecified (all-zeros) address with the right port: `421`.
3. A page on another origin `fetch`es `POST /api/v1/lobbies/{id}/join` with `mode: "no-cors"` and `text/plain`: refused (`415`, and `403` for `Origin`); nothing joined.
4. The same from a page on `http://127.0.0.1:8080` (same site, other port), with and without trying to add `X-Gazpacho-Session`: refused by `Origin`, fetch metadata and the refused preflight; that page cannot read the interface's `sessionStorage`.
5. An HTML form posting `application/x-www-form-urlencoded` and `multipart/form-data` to every unsafe endpoint: `415`.
6. `Origin: null` (a sandboxed iframe, a `file://` page): `403`.
7. Unsafe request with a valid session header and no `Origin`: `403`.
8. Valid `Origin`, missing or wrong `X-Gazpacho-Session`: `401 not_signed_in`. Any `Cookie` header, including a valid-looking `gz_session_39735`, grants nothing and appears in no log.
9. `OPTIONS` preflight to every path: `405`; no response anywhere carries `Access-Control-Allow-*` (scan every response of a full run).
10. A public page that reaches loopback in a browser with Local Network Access, the permission granted: still refused by the other checks (items 3, 5, 11). Nothing depends on the permission prompt.
11. `<img src>`, `<script src>`, `<iframe src>` and `<link rel=prefetch>` pointing at API paths and at static files from another origin: blocked by fetch metadata where sent and by `Cross-Origin-Resource-Policy` where not; no data in any response.
12. Cross-origin `fetch()` of `/api/v1/events`: fails; the program counts no stream. A same-origin `EventSource` (no session header): `401`.
13. A WebSocket handshake to any path: `400 no_upgrade`.
14. The interface framed by another origin: blocked by `frame-ancestors 'none'` and `X-Frame-Options`.
15. Script injection: a host alias, lobby name, description, member name and invoice note set to `<img src=x onerror=…>`, `<script>…</script>`, `javascript:` links, and text with bidirectional overrides and zero-width characters. The page shows the text, isolated, with the format characters gone; no script runs; no link is made; no CSP violation from the interface's own code.
16. The interface's files contain no inline script, no inline style, no `eval`, no `innerHTML` (static check, as the prototype's).
17. Sign-in: a wrong passphrase answers `wrong_passphrase`; more than one attempt a second is `rate_limited`; after 5 wrong in a row the delay doubles up to 15 minutes, and a restart keeps the delay; with `attempts.gza` deleted, attempts are refused for 15 minutes. Wrong passphrases sent to `session/fresh`, `wallet/unlock`, `reveal` and `check` raise the same counter. Requests refused by `Host`, `Origin`, content type or fetch metadata do not count. First-run codes: 5 wrong cancel the codes that existed then; a used or expired code fails.
    The same for every passphrase-bearing call added in draft 5 (review L3): `join` and `ready` under `at_join`, `POST /api/v1/lobbies/ready`, and `POST /api/v1/signing/unlock` (1.0.0). They share one counter and carry `retry_after_s`. No passphrase appears in any answer, page storage, log or event. Each call runs 5.1 to 5.3 (`Host`, `Origin`, fetch metadata) before the counter, as `POST /api/v1/wallet/passphrase/suggest` and `PUT /api/v1/signing` do: a request from another loopback origin answers `403`.
18. A session token from a stopped run: `401`, and the wallet is locked (`423 wallet_locked` for every data call until the passphrase is typed). After `revoke-all`: every session `401`, every stream closed with a `session` event, the socket token file changed, `Clear-Site-Data` sent, the wallet still unlocked and working, the storage key still in memory.
19. **Idle sign-out** (review F9): with events flowing, background refreshes running and no input, the browser is signed out at 15 minutes; data calls answer `401`, the stream closes, the wallet stays unlocked and the core still signs a lobby the member joined. **Lock**: `POST /wallet/lock` drops the key (a memory search of a test build finds no storage key afterwards), the node stops (in 1.0.0 the watcher starts), and with partial signatures out the answer carries `lock.state = held_for_signing`, the sessions stay valid until the round ends, and only then do they end; in 1.0.0, with an incoming payment's secret released and unsettled, `held_for_payment` likewise, never a refusal. Lock while anything needs watching without a fresh sign-in or `confirm_locked`: refused; with something to take out (1.0.0), also without the right `confirm_unlock_by_height`: refused. In Slice 1, with an awaiting-funding or live factory, `confirm_locked: "nobody_watching"` alone is accepted and a `confirm_unlock_by_height` is not asked for. Lock while hosting an Open lobby: `hosting_lobby_open`.
20. Fresh sign-in: every kind B call of 4.8's table answers `fresh_sign_in_needed` after 5 minutes.
21. Socket token with an `Origin` header: `403`. With a session header too: `400`. On the TCP port: `400 bearer_not_on_tcp`. With the wallet locked, no token file exists, and the socket answers only `GET /status`, `GET /version` and `POST /wallet/unlock`, which needs the passphrase, and, while `files_behind`, `POST /wallet/start-as-restore` with the passphrase (4.6); every other call `401`. A connection to the socket from another user: closed at accept. A browser session calling `POST /api/v1/first-run-codes`: refused.
22. Query strings `?token=…`, `?code=…`, `?phrase=…`, `?session=…`: `400 secret_in_url`, and the value is in no log.
23. Path traversal on static files (`/../journal.gzj`, `/%2e%2e/`, `/..%5c`, overlong UTF-8): `404`.
24. Request smuggling: `Transfer-Encoding: chunked` alone `411`; with `Content-Length` `400`.
25. Slow headers (one byte a second): closed at 10 s. 33rd connection: refused. 65 header lines: refused. 70 KiB JSON body: `413`. 20 KiB of headers: `431`.
26. JSON: duplicate keys, 17 levels deep, `2^53` as a number, invalid UTF-8, a lone surrogate: `400 bad_json`.
27. Configured listen address set to the unspecified address (IPv4 or IPv6) or to a LAN address: the program refuses to start. A connection to the machine's non-loopback addresses on the port: refused by the operating system.
28. The port taken by another process: the program refuses to start the interface and says so; it does not pick another port.
29. Static content cannot be fetched with `Sec-Fetch-Site: cross-site`; `GET /` with `none` works.
30. A `same-site` API request (another port on `127.0.0.1`): `403`.
31. A second operating-system user connects to the port: on Linux, `403 other_user` before any byte is read, for every path, `GET /` and the API alike, also during first run; with the check made unavailable (a test switch that hides `/proc/net` and the netlink family), status says `peer_check: unavailable` and that user gets the sign-in page and `401` everywhere else. In both cases that user cannot read the token file, the redirect file or the local socket.
32. **Streams** (review F10; draft 5): five tabs of one session open; two hold streams, three answer `429 too_many_streams` and follow relayed events, and every tab is updated; no connection is closed to make room; closing a streaming tab (with `pagehide`) lets a follower take over at `leader_gone`; crashing both streaming tabs (no `pagehide`) lets followers take over within 30 s plus the retry delay; a ninth stream in all answers `429`. **Frozen leaders** (review M5): two streaming tabs are frozen without `pagehide`, with their connections still open. The visible tab's take-over gets `429`; it shows "not following" and reads `GET /status` every 5 s.
33. **Another loopback server** (review F1): a test server on another port of `127.0.0.1` records every request header it receives while the person, signed in to Gazpacho, browses pages it serves, in the same browser: no Gazpacho credential appears (no cookie, no session secret).
34. **Replay** (review F1, F19): every request header the browser sends to Gazpacho, replayed by a raw client without `X-Gazpacho-Session`: nothing but `{ "signed_in": false }`, the version and static files. A `Set-Cookie` from another port for `127.0.0.1` changes nothing.
35. **Words check** (review F2, N5): a script with a session, a fresh sign-in, but no passphrase tries `check-start`, `check` and `reveal` in every order: positions only, no answer about any word, no words. With the passphrase: answers carry only `ok`; a wrong passphrase leaves the daily count unchanged; the fourth check in 24 hours is `rate_limited` before any derivation, also after a restart; a failed check ends the session.
36. **`Origin` from the real interface** (review F17): every unsafe call the interface makes, recorded by Playwright, carries the interface's own `Origin` and succeeds.
37. **First run** (owner decision 14, review N3): with no wallet, the program listens, writes the redirect file (mode 0600 in a 0700 folder), and opens the browser on the file's path; the interface removes the fragment from the address bar at load; no request line, access-log line or proxy log holds the token; **a second user polling every process's command line (`/proc/*/cmdline`) throughout, with the browser already running and not running, never sees the token**; the token works once, and its second presentation answers `token_used` and makes the interface show the hijack warning; the redirect file is gone after the first presentation, after 10 minutes, and after stop; a page opened at the plain address in another browser, or by another operating-system user, can neither create nor restore a wallet without the token or a first-run code; once a wallet exists, `POST /session/start` answers `wallet_exists` for any token or code, and within 10 minutes of the launch the interface shows the hijack warning.
38. **Passphrase in the browser**: the passphrase field is a password field; after sign-in the DOM, `sessionStorage`, `localStorage`, IndexedDB, the cache API and the history state hold no passphrase; no answer and no log holds it.
39. **Fresh sign-in by passphrase**: every kind B call of 4.8's table refused 5 minutes after the last passphrase entry, accepted after `POST /session/fresh` with the passphrase.
40. **Tunnel port** (3.3): off by default, a `Host` naming another port is refused; with `--tunnel-port` set, that port and only that port is accepted too, in `Host` and `Origin`; `GET /session` says `handover: false`; a session made under one `Host` is refused under another; a session made under the tunnel port ends 2 minutes after its last request and stream.
41. **Locked status** (4.7; review R11): in **Slice 1**, after a restart with an awaiting-funding factory, `GET /status` without a session has exactly the locked shape, `watching.state = nobody_locked`, `reason = no_bundle`, headline `nothing_needs_you` with its Slice 1 wording; no Slice 1 answer or string says the wallet will leave in time. In 1.0.0, with a live factory: `watching.state = watcher_locked`; `factories_watched`, `unlock_by` and `next_action.height` equal the bundle's to a connection that passed the same-user check; with the peer check made unavailable, the same request gets `dates_hidden: true` and none of those fields (review R6). In both, a byte search finds no amount, outpoint, txid, address, host key or lobby id, and no data file holds a clear date.
42. **The watcher acts** (1.0.0; storage test 19): the simulator restarts a member and never unlocks it; at `leave_by_locked` the tree path is broadcast and `doing.params.watcher` becomes `publishing_tree_steps`, then `waiting_for_unlock` with the headline `waiting_for_unlock`; the commitment is never broadcast while locked; past `unlock_by` the headline is `past_unlock_by`; a tree step held below its step date gives `tree_step_late`; the host publishing its own current commitment of the channel while locked gives `doing.params.watcher = host_closed` and the headline `host_closed`, never `waiting_for_unlock`, and the balance is swept at the next unlock; at the next unlock Activity shows each broadcast the chain confirms.
43. **Nobody watching while locked** (1.0.0): with no key store, with the bundle key made unavailable, and with the bundle replaced by an older one, `watching.state = nobody_locked` with `no_key_store`, `bundle_key_unavailable` and `bundle_refused`, and the locked page says "nobody watches"; with the penalty file cut at an entry boundary, damaged, or of another `file_id`, `watcher_locked` with `penalty_file_short` and that headline, and the watcher still publishes the tree path and the penalties it holds (`spec/exit.md` 5.6 agrees); with the chain view in doubt while locked, `watcher_locked` with `chain_in_doubt`.
44. **Unlock order**: see 23.1 item 20.
45. **Same-user check** (3.4): on the build server, connections from the person's browser and from the person's own SSH tunnel are served; a connection from another account (a test user running `curl`), from `root` and through a root-owned forwarder (a `socat` run as root) gets `403 other_user` and is closed before any byte is read; a peer that connects and closes at once is not served; Windows (1.0.0) the same through `GetExtendedTcpTable`, with a non-elevated browser served and an **elevated browser of the same account refused** (fail closed; review R8), and a peer whose process id was reused between the table read and the token check refused.
46. **Derivation flood** (4.3): 32 connections send `POST /session` with passphrases at once; at most one derivation runs and one waits (a test build counts them); the others answer `rate_limited` without being counted as wrong; memory stays below one derivation's use plus a fixed margin.
47. **Ninth session**: eight sessions open; a ninth sign-in succeeds and the session unused longest answers `401`.
48. **Start token without a counter** (review R5): a page on another site navigates a window to the plain address with five junk fragments, of the token's form and not: nothing is counted, no code is cancelled, no hijack warning appears, and the real token then works; a fragment not of the token's form is never presented. Five wrong typed codes still cancel the codes.
    After a wallet exists (review L1), a junk token of the token's form answers `bad_code`, and the interface shows no hijack warning. Only the real token answers `token_used` or `wallet_exists`.
49. **Relays are only hints** (draft 5, replacing draft 4's worker test): a same-origin test page posts forged `event`, `tick` and `leader_gone` messages on the channel; the tabs at most ask again under their own sessions, show nothing they did not get from the program, and open no stream beyond the caps; with the tunnel port set no tab listens to the channel. No page creates a worker (`worker-src 'none'`).
50. **Setup session ended before `create`** (review R9): idle sign-out of a setup session, then the plain address shows "Start Gazpacho again, or type the code it prints"; `gazpacho first-run-code` gives a code that works.
51. **Confined browser** (review R4): on Ubuntu with snap Firefox as the default browser, the redirect file is written in the download folder's owner-only first-run folder and opens; with that folder made impossible, the code flow is used and the code reaches a desktop notification; at no time does any process's command line hold the code or the token.

### 23.3 Secrets never leak

1. After a full Slice 1 run plus each 1.0.0 flow, search the access log, the program log, the terminal output (when not a terminal), every event sent, every `GET` answer, the request-id store, the watch-and-exit bundle and its log (decrypted), the attempts file and the journal (decrypted) for: the wallet passphrase and its SHA-256, the storage key, the socket token, every start token and first-run code, every session token, each of the 24 words in sequence, and the backup bytes. No match is allowed. (The words appear only in the answers of `create` and `reveal` and the requests of `check` and `restore`.)
2. The socket token file and the redirect file have mode 0600 (POSIX) or an owner-only access list set at creation (Windows); the token file exists only while the wallet is unlocked, and the redirect file is gone after the first presentation of its token, its expiry, or a stop. No command line of any process the program starts (the browser launcher included) holds a token, a code or a passphrase.
3. Every URL the interface ever requests (recorded by Playwright) has no fragment, no query parameter outside the allowed list, and no 64-hex segment. The only address carrying a secret is the one in the first-run redirect file, and only in its fragment.
4. `Cache-Control: no-store` on every API answer; the browser's disk cache holds no API answer after a run.
5. **The words in the browser** (12.7): the words stay shown past 2 minutes until Done; after the tab is hidden the DOM holds no word and "Show again" brings them back; after Done, `pagehide`, the 10-minute ceiling, sign-out or lock, the DOM holds no word and the screen's variable is gone, and `sessionStorage`, `localStorage`, IndexedDB, the cache API and the history state hold none; the word fields carry `autocomplete="off"`, `autocorrect="off"`, `autocapitalize="off"` and `spellcheck="false"`; no copy control exists and the shown words are `user-select: none`; the page is served `Cache-Control: no-store`. The permissions policy names `clipboard-write=(self)` (draft 5, for the address control of 5.4); the test checks that no handler on the words screen calls `navigator.clipboard.writeText` (23.6 item T9), without counting the header as the defence.
6. **The words in the program** (12.7): in a test build, the buffers that held the words, the entropy and the seed are zero after `create`, `reveal`, `check` and `restore` answer (checked by a hook in the test build, and by a memory search of a core dump taken right after the call).
7. **Suggested words** (12.9; review L3): after `suggest`, the six words are in no page storage, title, URL, log or event. The page holds no reference to them after `create` answers, and no copy control exists for them.

### 23.4 Contract

1. Every enumeration value in this document exists in the program's code tables, and every one is produced by at least one simulator scenario (section 22 in particular).
2. The interface renders every value with its own wording; a value without wording fails the build.
3. `GET /api/v1/version` matches the interface's compiled-in version.
4. The interface's screens use only the calls listed here (the prototype's rule: "screens use only `window.gzApi`").
5. The tables of 11.2 (chain view, `doing.code` order) and 14.1 (outcome rule) are code tables the program and the interface both read, not copies.

### 23.5 Parser fuzzing

1. The HTTP request line and header parser, the JSON parser, the event-stream writer's input (the event records) and the backup import's framing are fuzzed coverage-guided (libFuzzer or AFL++) under AddressSanitizer and UndefinedBehaviorSanitizer in CI, for a fixed time on every pull request and longer in a nightly run.
2. Seeds include every malformed case of 23.2 items 23 to 26.
3. A crash, a leak or a sanitizer report fails the build; each found input is added to the seeds.

### 23.6 Browser and operating-system behaviour to confirm

The second review's list (its section 4), kept under its names T1 to T11 and extended. Each records what the browser or system actually does; where the result differs from what this document expects, the document changes before the code relies on it.

- **T1** `sessionStorage` isolation between `127.0.0.1:39735` and `127.0.0.1:8080`, and between `127.0.0.1`, `localhost` and `[::1]` at one port (three origins, three sign-ins expected). Duplicate-tab copy; `window.open` with and without `noopener`.
- **T2** `BroadcastChannel`: a page on another port gets nothing. With the tunnel port set and the tunnel down, a test server on the viewing machine at that port posts `ask` on the channel: no `offer` comes (4.4).
- **T3** The per-tab `fetch()` stream and its relay (10.3) in Chrome, Firefox and Safari: a `429` followed by relayed events; the 30 s take-over after a crashed tab; tab freezing and the `reset` after it; frozen streaming tabs, and the follower's "not following" (review M5). Draft 4's `SharedWorker` item is withdrawn: under 5.4's Trusted Types the worker cannot be created (4.4).
- **T4** `Clear-Site-Data` on an `http://127.0.0.1` answer in each browser: is `sessionStorage` emptied in every tab? (Nothing depends on it, 4.4.)
- **T5** First run: the `Sec-Fetch-Site`, `Sec-Fetch-Mode` and `Sec-Fetch-Dest` each browser sends for the navigation started by the redirect file (expected `cross-site`, `navigate`, `document`; 5.2); then, after `replaceState`, the history database, session-restore files, synced open tabs and the `Referer` of every request, searched for the token. Repeat with the page failing to load (program not yet listening): the token must not be usable later.
- **T6** First run on Linux with a second user polling `/proc/*/cmdline`, with the browser already running and not running: the token must never appear (it would without the redirect file). Also, by name: **snap Firefox and snap Chromium** (Ubuntu's defaults), a Flatpak Firefox, and a distribution-packaged Firefox: which can open the redirect file from the data folder, which from the download folder's first-run folder, and that the code flow works for the rest; record each result (review R4).
- **T7** Restore screen: type words, then kill the browser and restore tabs; check the field values and search the profile folder's session files for the words. Repeat for back and forward navigation.
- **T8** Password managers: Chrome, Firefox and Safari built-ins, and Bitwarden with default matching. Does each offer the Gazpacho passphrase on another loopback port?
- **T9** `Permissions-Policy: clipboard-write=(self)` in each browser (draft 5): does the address control's `navigator.clipboard.writeText` work from a click, and is it refused without one? Can the shown words be selected and copied by keyboard despite `user-select: none`?
- **T10** Fetch metadata sent by current Safari on every call (5.2 relies on CORP where it is absent).
- **T11** The interface's own page on loopback reaching its own API raises no Local Network Access prompt in Chrome.
- **T12** The same-user check (3.4) on Linux kernels the build server and CI run, with the netlink family available and, separately, only `/proc/net/tcp`; the OpenSSH forwarding process's account for a tunnel (3.3).
- **T13** Chrome's back/forward cache with the pages served `no-store` and the words screen open: the page is not restored with words in it (5.4, 12.7).
- **T14** A port squatter's service worker (5.7, review L6): with Gazpacho stopped, a test server on its port registers a service worker. After Gazpacho starts, does each browser drop the registration when the worker script's update check gets `404`? Does `Clear-Site-Data: "storage"` on the first page answer remove it?

---

## 24. Open points

### 24.1 Defaults Slice 1 builds against, for the owner's yes

| # | Default | If the owner chooses otherwise |
|---|---|---|
| D1 | **Answered by the owner** (decision 12, 2026-11-12): the 24 words may appear in the browser under the rules of 12.7. Draft 2 first carried the conservative default of `DESIGN.md` section 13 (words only in a terminal); the owner replaced it | — |
| D2 | **No cookie; the session token in `sessionStorage` and the `X-Gazpacho-Session` header**; a new tab takes the session from an open tab over `BroadcastChannel` (4.4), **except while the tunnel port is set**; every session bound to its `Host` (review N7; accepted by the second review with these two changes) | Memory only (sign in again on every reload) is stricter; a cookie is refused by review F1 |
| D3 | **Idle sign-out 15 minutes** in Slice 1 (4.7). Accepted by the second review | Any value; "never" stays available in 1.0.0 Settings |
| D4 | **`join` and `ready` need no fresh sign-in**, their echo being `seen_current_digest` (4.8, 14.2). Accepted for Slice 1 by the second review; to revisit in 1.0.0 if joining fees come from the member's balance | A fresh sign-in on join would protect against a session someone else picked up, at the cost of the passphrase for every lobby |
| D5 | **Every Lightning payment carries the passphrase in its own request** (1.0.0; 4.8 kind A). Changed from draft 2's 5-minute window on the second review's advice (N5) | A limit below which payments skip it, which reopens a window for small amounts |
| D6 | **Resume from pause needs a fresh sign-in (the passphrase); pause never does** (11.3) | Resume without the passphrase |
| D7 | **Bearer only on the local socket** (4.6) | Bearer on TCP too would let a sandboxed process use a copied token file |
| D8 | **The words check: 3 checks in 24 hours, `ok` only, a failed check locks the session** (12.3) | Fewer or more checks; never which position |
| D9 | **Words shown until Done, hidden while the tab is hidden, cleared at a 10-minute ceiling and on `pagehide`; no clipboard copy** (12.7). Changed from draft 2's 2 minutes on the second review's advice (N9) | A shorter ceiling; a copy button is against the owner's "no clipboard copy by default" |
| D10 | **Sticky outcome codes for 24 hours or until the next join** (11.2) | Any time |
| D11 | **Request ids kept 30 days after their object ends; review and preview ids 10 minutes** (7.4) | Any values; shorter request-id lifetimes reopen the double-effect risk |
| D12 | **A user-added chain server is the operator `you`; trust needs a built-in server among the agreeing ones** (20.3) | Letting the person vouch for an operator weakens the two-operator rule |
| D13 | **Superseded 2026-12-11 by 4.10 (B0-4; IL-D2) for the idle part: the wallet also locks itself after N minutes without use, unless held; a manual lock with a deadline-bound action is refused until the Q11 notification exists, and then needs a second confirmation (IL-7).** Draft 6's text: **Idle signs the browser out and never locks the wallet**; locking is a deliberate button, held while signatures are out or (1.0.0) a received payment is unsettled, and **while anything needs watching it needs the same confirmation as going offline**, echoing `unlock_by` when one exists (never in Slice 1), with a warning that says what the locked watcher still does and that it cannot finish leaving (4.7; reviews N2, R1) | An idle lock would leave the wallet out of rounds, moves and payments without the person noticing, even with the watcher |
| D14 | **Password managers may fill the passphrase** (`autocomplete` set on the field, 12.7), with the guidance of 12.7 on exact host-and-port matching. Accepted by the second review | `autocomplete="off"`: every entry typed by hand |
| D15 | **Passphrase attempts: one a second, then a delay doubling to 15 minutes after 5 wrong, kept across restarts in `attempts.gza`; one counter for every call that runs the derivation, checked before it runs** (4.3). Accepted by the second review with that last part | Other numbers; the offline strength is storage's |
| D16 | **The first-run start token in the fragment of the address, delivered through an owner-only redirect file so it is on no command line; spent at first presentation; a hijack worded loudly** (4.3; review N3) | Only the terminal code, at the cost of an extra step for every new user |
| D17 | **The watcher runs while locked, on by default, from 1.0.0** (4.7; storage 8.7, its open point 15; Slice 1 builds none, review R11); "maximum privacy" (no watching while locked) is a 1.0.0 setting with the offline warning, refused while something is to take out unless confirmed with the `leave_by` it puts at risk (20.2; `spec/exit.md` W5; review R12) | Off by default: a restart would again stop all watching unseen |
| D18 | **Kind A (the passphrase in the request) covers opening a hosted lobby in Slice 1**, besides the words; the early start stays kind B (4.8) | Opening by window (kind B), which is draft 2's rule |
| D19 | **The ninth sign-in ends the session unused longest** (4.2) | Refuse the ninth, which a few tabs closed without signing out would turn into a lock-out until idle sign-out |
| D20 | **Lock refused while hosting an Open lobby** (4.7) | Lock cancels the hosted lobby first, which acts on the person's behalf without asking |
| D21 | Withdrawn after the review (H2): the 10 minutes for which a C seat kept its authorisation after a failed attempt. The core's rule holds instead (14.3, rule 2): a new check after a Retry to Open needs the ready again, as composite 12.2 proposes, owner to confirm. The earlier recommendation is kept as 24.2 item 44 | — |
| D22 | **At most 8 joined and 4 hosted lobbies at once** (14.4): numbers for decision 16b | Other numbers; no limit leaves memory, connections and set-aside funds unbounded |
| D23 | **"Starts soon" 15 minutes before the deadline, or one seat short of the target** (11.4) | Another lead; a person with a locked seat needs enough of one to come back and ready |
| D24 | **`member_signing` defaults to `at_join`; `auto` only through `PUT /api/v1/signing`, behind a fresh sign-in** (14.3; review H1, M6) | Pending the owner, with 24.2 item 36 |
| D25 | **At most 20 passphrase suggestions a minute per session** (12.9) | Any number; the call is cheap and leaks nothing |

### 24.2 Other open points

1. Closed: ports 39735 (signet) and 39736 (testnet4), accepted by the owner.
2. Closed: one optional extra tunnel port, off by default, with its risks stated (3.3).
3. **First-run code and start token** lifetimes (10 minutes), the code's length (50 bits) and attempt limit (5): proposed.
4. **No browser launch on Windows** (1.0.0; review F23): started at login, from a shortcut set to run minimised, or by a launcher, the program may not be able to open the browser at first run, and then prints the first-run code to a console that may not exist. Normal sign-in (the passphrase) is unaffected. A native message box or tray item that opens the first-run address would keep the code out of sight. Until decided, a first run on Windows needs the program started from a console.
5. **The local socket on Windows** (1.0.0): a named pipe with an owner-only security descriptor by default; AF_UNIX only once its access list is shown to be enforced on connect.
6. Closed: the words in the browser (owner decision 12; D1).
7. Closed: the wallet passphrase is the sign-in and decrypts the files from the start (owner decisions 13, 14). The cryptography is `spec/storage-encryption.md` draft 3 (not yet reviewed; draft 2 was confirmed by its review's second round); the API uses its six operations (4), its unlock order (4.7), its passphrase rules (4.1), its attempts file (12.3) and, in 1.0.0, its watcher (8.7). Its own open points bear on this document: the owner's yes to libsodium, Argon2id at 256 MiB and the 15-character minimum (its point 1); **two owner amendments still pending** on which this API now depends, decision 13's export format and decision 14's "after lock only the watcher runs" (its point 1); NFC in C (point 2); the blocklist and suggestion word list (point 3); the plain socket token (point 11). If storage changes under review, this document follows.
8. **Join requests, admission by approval and invitation-only lobbies** have no protocol messages yet. Invitation-only lobbies are 1.0.0 by owner decision 10, and need `terms.md` type 38 made valid; invitations' form and expiry are not designed.
9. Closed in draft 5: several joined and hosted lobbies at once from Slice 1 (owner decision 16b, 2026-11-13), replacing the one-of-each rule of 2026-11-12 (14.4). The limits are D22.
10. **The unfinished round**: what the app does with payments, and what it says, if a creation is never funded or a move try never settles (critique question 9, H.5). The API reports the state; the behaviour is the signing round's to decide.
11. **Fee cover**: `fee_cover`'s rule, given no reserve in 1.0.0 (decision 6) and `safety-rule.md` C3 (critique H.7).
12. **"Open the app by" margin**: how much below the safe absence (critique H.3).
13. **The preset numbers** (critique question 13), and the member's default conditions (`OPEN-QUESTIONS.md` W1).
14. Closed in draft 2: the activity history and every other piece of saved API state have a home (7.5); their record type numbers are now assigned (7.5; `journal.md` 9.1), and only their field numbers wait for W3.
15. **Restore when the host never answers** (critique question 15).
16. Closed for Slice 1: the copying rule is accepted (owner, 2026-11-12).
17. **Hosting schedule, Tor, Nostr reminders, fiat display, a second watching machine**: later; reserved names only.
18. **The threat model** (`docs/THREAT-MODEL.md`) has no row for the local interface. Section 5.7 is the draft of that row; it now includes the same-user check (3.4) and the locked watcher (4.7). Its section 2.7 now says the files are encrypted from Slice 1 on.
19. **How long an abandoned creation stays `still_watched`** when its funding never appears and no input is ever spent: until the user removes it, or a cut-off (16.1).
20. **The 10-second limit on person-started discovery queries** is this API's own (21); to be recorded in `discovery.md`.
21. **Seat removal in Slice 1** (owner decision 10, applied provisionally, the owner's yes pending; 2.1): buildable now (seat state 6). **Standby seats are understudies in 1.0.0** (owner decision 16e; 14.5). Their shape exists from Slice 1 and answers `null` until `messages.md` has the swap and receipt messages; standby joins exist already (6.3; review L2).
22. Closed: the documents that said Slice 1 is unencrypted (`journal.md` sections 2 and 13, `docs/notes/wallet-keys.md` section 8, `docs/THREAT-MODEL.md` 2.7) were updated with storage draft 3.
23. **What the locked watcher does not cover** (1.0.0): the commitment step of leaving (it needs the passphrase by `unlock_by`), moves to the next factory (new signatures), the host's duties (answering members, a ready check, cancelling at a deadline), and rebroadcasting a host's own signed funding. Whether that funding belongs in the bundle is `spec/exit.md` 9.4's (review R12); the recommendation stays to put it in (it is fully signed and pays only the factory). Payments in flight are settled: a lock is **held** while an incoming payment's secret is released and unsettled (4.7), never refused; moves stay out (they need signing by nature).
24. **A host service after a reboot** must sign and route, which the watcher cannot; it needs an unattended unlock. Storage proposes `--passphrase-fd` from a service manager's protected store (storage 8.6 item 8, its open point 10), owner decision. Recommendation: accept for hosts in 1.0.0 with the interface saying "This computer unlocks Gazpacho by itself". Slice 1's members have no watcher (4.7): a restarted Slice 1 member watches nothing until the passphrase is typed, which the locked page says (`nobody_locked`, reason `no_bundle`). Slice 1 needs no OS key store at all (4.7; storage 8.7.3, 12.3).
25. **A sign-in phrase against a squatting page** (review N4, 1.0.0): a phrase chosen at setup, kept in an owner-only file outside the encrypted store, shown above the passphrase field, which another account's squatter cannot read. Recommendation: build it in 1.0.0 for systems without the same-user check (macOS) and as an option elsewhere; it does not help against a squatter of the person's own account.
26. **The same-user check on macOS** (3.4): not assessed. The review of draft 3 (R8) proposes `libproc`: `proc_listpids` over the program's own user, then `proc_pidfdinfo` with `PROC_PIDFDSOCKETINFO`, refusing a peer found in none of the user's own processes. Recommendation: assess it before 1.0.0 ships on macOS; until then status and Settings say the check is unavailable, and the locked status hides its dates (4.7).
27. **Lifetimes proposed in draft 3**: the tunnel-port session end after 2 minutes (3.3), the words ceiling of 10 minutes (12.7), a `check_id`'s 10 minutes (12.3).
28. Closed after cross-spec review 1 (D8): `spec/exit.md` 10.2's other new values are folded in: the attention codes `exit_needs_fee_coin`, `payments_stopped_for_exit`, `exit_step_late`, `exit_step_held_back`, `exit_fee_budget_reached`, `exit_missed`, `funding_double_spent`, `restored_commitment_choice`, `unexplained_spend` (11.4); `creation_dead`'s `params.cause` (11.2); `ended_how = void_funding` and the factory object's exit fields (16.1). Their wording is proposed, like every string of section 22.
29. **Confined browsers** (4.3, review R4): whether the download folder is readable by every common snap and Flatpak browser package (test 23.6 item T6), and what to do on Linux desktops where it is not (the code flow then, always).
30. **Headline wording** (4.7): the table's strings are proposed; the owner's yes to them, as to every string of section 22.
31. Closed after cross-spec review 1 (D1): a short, damaged or unrecognised penalty file is used for what it holds, the watcher keeps going, and status reports `watcher_locked` with `penalty_file_short` (`at_risk`), in storage 8.7.4 rule 7, `spec/exit.md` 5.6 and here alike. Only a refused bundle gives `nobody_locked`.
32. **What `at_join` protects** (after review H2). It protects the factory key: the key port holds a lobby's factory key only from the person's ready with the passphrase, only for the values readied for, and wipes it when the check ends (composite 12.2). It does not protect the seed: while the wallet is unlocked, storage holds the seed (`spec/storage-encryption.md` 8.2, 9), so a thief of the unlocked process can derive any key and sign. Composite 12.2's "the main wallet stays locked" holds for the key port, not for the storage layer. Aligning the two (whether the node needs the seed in memory while unlocked) is for the owner, the storage specification and P8.
33. **The refusal record in the protocol** (15.3). `messages.md` carries no condition and no values: `round_abort`'s `detail` is "for logs only; never shown as fact", and `leave` and `unready` carry a reason code only. Proposed: an odd record `refusal` (the term as a `u16`, the member's limit, the offered value) in `round_abort`, `unready` and `leave`, sent only for the condition that failed. Until it exists the host sees the refusal and its kind, with `condition`, `yours` and `offered` `null`. It tells the host one limit of one member; the owner's decision implies that, and the join screen should say so.
34. **Signed seat receipts and lobby-wide counts** (owner decision 16c, 1.0.0; 14.6) have no protocol messages yet. Which counts they hold (left, removed with reasons, refused, not answering, swapped in) is to be fixed with the messages; `accountability.counts` follows them.
35. **Per-lobby choice, and the hosts' say.** The core's setting is node-wide, while decision 16d says the modes are "selectable by members and hosts". Two questions are for the 1.0.0 interface pass (16f) and the owner: whether a member may choose per lobby, and whether a host may state a preference for its members' modes. A host cannot see or enforce those modes; it sees only `unready` reason 3.
36. **The release of the modes, and B** (review M6; pending the owner). The owner's words: decision 16d, "Member signing modes, selectable by members and hosts", "C is the default (owner confirmed, 2026-11-13). Members and hosts can still choose A or B"; 16e, "Understudies in 1.0.0"; 16f, "A UI/UX review pass after 1.0.0, to add all these modes and settings gracefully". Taken here, pending the owner: **Slice 1** offers what the core builds now, the gates with `at_join` (C) as the default and `auto` (A) behind a fresh sign-in; **1.0.0** has the full A/B/C choice, `when_unlocked` and B. B needs a core change for P4.3 (14.3, "Mode B": a per-seat "ask when full" flag with a notice, keeping rule 3). If the owner chooses otherwise, the program answers each value it does not offer with `501 not_in_this_release`, and nothing else changes.
37. **Record type `0x000d0024` `signing_setting`** (7.5) is to be assigned in `journal.md` 9.1, with its fields. `not_unlocked_in_time` needs no record of its own: it is saved as its activity entry (14.1, review L5).
38. **Does a restore from the 24 words count as a words check?** The person typed all 24. Not decided: draft 5 leaves `words_not_checked` raised after a restore, as draft 4 did.
39. Closed after review H2: a locked seat stays out of ready checks (composite R5; 14.3, rule 3), and `lobby_starts_soon` tells the person when to ready.
40. **Wording** of every value added in draft 5 (`not_unlocked_in_time`, `unlock_to_take_part`, `removed_by_host`, `standing_by`, `lobby_starts_soon`, `member_refused`, the host's `locked` seat, the session-end reasons, the gate explanations of 14.3, the accountability lines) is proposed with the interface, like every string of section 22, and needs the owner's yes.
41. **Review.** Draft 5 had one review, "accept after fixes". Its fixes are applied here and have not been reviewed again. The browser-security parts (4.4, 5.4, 10.3) were within that review's brief.
42. **Changes this draft asks of the API server of PR 47.**
    - `wrong_passphrase` with `params.retry_after_s` and `params.wrong_in_row`; it sends `params: {}` today.
    - The start token checked before `wallet_exists`; it answers `wallet_exists` to a junk token today (review L1).
    - `first_run_launched_at` answered after a wallet exists (gap 15).
    - `worker-src 'none'` and `clipboard-write=(self)`.
    Until they ship, the interface treats a missing `retry_after_s` as 1.
43. **A squatter's service worker** (5.7, review L6): the defence is chosen once test 23.6 item T14 has run.
44. **The owner's 10-minute recommendation for C after a failed attempt** (formerly D21). The core asks for the ready again at once (composite 12.2, proposed). Keeping the gate open for 10 minutes would need a core change: keep the scoped secret past the check's end, bound to the same digest. The owner chooses between the two, then P4.3 builds it.
45. **The contribution key while locked** is not scoped by the gate (composite 12.2). Where its secret lives while the wallet is locked is a P8 matter.
46. **Switching `member_signing` while running** (confirmation C1). The core takes the setting only when the node is made, so `PUT /api/v1/signing` takes effect at the next start. A core change for P4.3 would allow switching at once: a runtime setter that closes the open gates and sends `unready` reason 3 to Ready seats under `at_join`, keeping rule 4 for answered checks. Once it exists, `takes_effect` becomes `"now"`.
