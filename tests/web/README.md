# The interface in a browser

TEST ONLY. These Playwright tests drive the interface (`web/`) in a real browser against `gz-api-fake`, the API server with the fake backend, which is not a wallet. They are the Slice 1 walkthrough of `spec/local-api.md` 23.1 item 1 as far as it can run before the program is wired to the API (P6): every flow goes through the real HTTP server, its browser checks, its sessions and its event stream; only the wallet behind it is pretend.

| File | What it covers |
|---|---|
| `first-run.spec.mjs` | The start link and its token; create a wallet with the six suggested words; the 24 words (shown on request, hidden with the tab, gone after Done, after leaving and on `pagehide`); the backup check and a failed check; restore, a wrong word, a weak password; no start link; the hijack warning |
| `signin.spec.mjs` | A wrong password and the delay; sign-out against lock; lock during a call; idle sign-out with events flowing; a fresh sign-in on demand; a second tab |
| `flows.spec.mjs` | Add a host by address; terms and fit; join; the waiting view; the signing moment; a refusal at the app's own check; signing that did not finish; funding; the live factory; conditions (tighten, loosen); several lobbies; pause; host a lobby (preview, open with the password, seats, removal, a member seen to leave at its check, early start, funding by itself, live); cancel; node busy; the chain view in doubt; the event stream dropping and resuming; the program not answering |
| `signing.spec.mjs` | Draft 5: the password with a ready under `at_join`, a locked seat after a restart and "Mark ready in all", the signing setting saved for the next start, Slice 1 accountability, the host's locked seats, a junk start token |
| `payments.spec.mjs` | The payment screens (test builds; `gz-api-fake --payments`): the balance, look at an invoice and pay it with the password, a wrong one, a lost answer pressed again, a payment that fails, the box closed before and after Pay was pressed (it cancels, or the payment goes on and is led to), a second channel, every reason an invoice cannot be paid, a hostile note as text, receive, the list; and a program without these calls, where no link to them is shown |
| `payment-states.spec.mjs` | Every state of a channel, a payment (sent and received) and an invoice, row by row from the tables of `docs/ux/PAYMENT-STATES.md`: its words on the page, no amount to send where a channel does not pay, an unknown amount never as 0, an unknown outcome never as a failure |
| `multiprocess.spec.mjs` | A host and two members, real `gazpacho-test` processes through their own interfaces: one lobby opened, joined and readied up to the ready check, a refusal seen by the host. Needs `GZ_PROGRAM`; fixme until P6a (`GZ_P6A`) |
| `slice1-walkthrough.spec.mjs` | The Slice 1 walkthrough on a real chain (`SLICES.md`, "Done when"): a host and three members make their wallets in the interface, the host is paid and opens a lobby, a member whose conditions are not met sees "Join is off" with the reason, another tightens its conditions and its app leaves (seen on its screen and the host's), three join ready, sign, the host funds, and every screen shows the factory Active; every seated party's Factories screen lists it and its screen shows the lobby, the tree with the party's place and the confirmations, which count up on a mined block with no click; then a second factory straight after on the same processes, and every party stopped, started again and signed in: both factories listed with the same ids. CTest `program_slice1_walkthrough` runs it once on regtest (skipped without Playwright). Run by `tools/slice1-run.py` (regtest or signet), which pays the host, records screenshots and a written log, and runs the same flow again through the local API; skipped otherwise. A party signed out by the idle rule during a long wait (the coin, the funding, its burial) signs in again with its password, as a person would; the log and a screenshot say so. Only the idle rule's sign-out is healed (the program's own "signed out (idle)" line), a bounded number of times per wait; any other sign-out fails the run. `--idle-ms` (regtest, `gazpacho-test --test-idle-ms`, at least 180000) rehearses it |
| `slice1-idle.spec.mjs` | The walkthrough's sign-in-again rules (`slice1-idle.mjs`) without a chain: only the idle line counts, the cap on sign-ins in one wait, and a password fill that fails gives an error without the value |
| `tabs.spec.mjs` | Three tabs on one session: the third, over the stream cap, follows relayed events and takes over when a streaming tab closes, or after 30 s when the streaming tabs crash during the signing moment |
| `quality.spec.mjs` | The headers the files are served with; no request to any other host; mainnet refused; unknown states; keyboard; labels; phone width; contrast in light and dark |
| `s15-factories.spec.mjs` | Slice 1.5, the factories view (UX plan SC-2, SC-10, SC-11): the list with each next date first, a live member factory and its way out, ended and never-funded factories (never "over" while still watched), a neighbour's leaving (important, not at risk), the chain servers disagreeing; dates first with the earlier or later end of the estimate (UX-S9) |
| `s15-recover.spec.mjs` | Slice 1.5, the host's recovery (15.6; SC-3 to SC-6): planned, the preview's transactions, totals and address, a wrong password, the confirm's echo sent once, progress to done, Activity with the sweep's saved copy; `preview_expired` shows the new plan and never resends; each preview error in words |
| `s15-leave-alone.spec.mjs` | Slice 1.5, leaving alone (16.3; SC-7, SC-8): nothing inside and "Cheaper: wait", a wrong password that starts nothing (kind A), every step to buried, late and outbid at risk, the preview's refusals; every way the exit engine ends it (`ended_how`) and `at_risk`, never "on chain" unless every step is buried; the cost said from the fee; an expired preview shown new |
| `s15-stuck-funding.spec.mjs` | Slice 1.5, a stuck funding (15.7; SC-9): the host's levels with the deadline date, speed up by an extra transaction (preview, then kind B), no handle, the spend-back sent and done; the member's view with no button; the host setting `speed_up_output` |
| `s15-home.spec.mjs` | Slice 1.5 on Home and in Activity (SC-1, SC-12; owner Q10, Q11): "What the app will do by itself" (empty, not in this build, a member in a lobby, the host's acts apart, Recover now, Leave now), the attention words the audit found missing, the notification that names nothing, "Done by the app alone" with the watcher, the mark of a report written while locked, and no amount or saved copy shown as fact until it is checked on chain |
| `helpers.mjs` | Starts `gz-api-fake --story` and sends it the story's lines; a forwarder that plays a failing tunnel; the page fixture |
| `check_static.py` | Not a browser test: the static rules for the files in `web/` (CTest `web_static_check`) |

Every test's page is watched by the fixture in `helpers.mjs`: each request must go to the local API's own origin, no address may carry a fragment, a secret-looking query or a 64-hex segment, and the page must raise no script error and no content-security-policy report.

The Slice 1.5 specs turn on the fake's Slice 1.5 scene with the line `s15` (`ports/api/fake/fake_backend.c`, "the Slice 1.5 scene"): its fields marked "proposed" are the UX plan's proposed spec edits (`docs/ux/SLICE-1.5-2-UX.md` section 4.2), not yet in `spec/local-api.md`. They pin the page's clock and time zone, so dates read the same everywhere. The fake's leaving answers `exit_progress` in the program's shape and with the exit engine's names from `ports/api/exit_names.c` (the program asserts at compile time that its numbers still match, and `check_static.py` fails if a name has no words). The real program lists its factories from the journal (`program/factories.c`; 16.1), with the Slice 1 fields; the walkthrough checks those screens against it.

The fake's story is driven over its standard input (`tools/gz-api-fake/main.c`): `step` moves the lobbies on by one stage; the other lines are listed at `gz_fake_cmd` in `ports/api/fake/fake_backend.h`.

Run on a server or in CI, never on a workstation holding a wallet:

    cmake -B build && cmake --build build --target gz-api-fake
    cd tests/web
    npm ci
    npx playwright install chromium
    GZ_API_FAKE=$PWD/../../build/ports/api/gz-api-fake npx playwright test
    GZ_BROWSERS=chromium,firefox,webkit ...     # where those engines install

To click through the screens yourself against the fake, with the story moving on by itself every three seconds:

    ./build/ports/api/gz-api-fake --data-dir ./gz-demo-data --story --auto-ms 3000

and open the file it names. The sign-in password of a `--locked` run is the fixture in `ports/api/fake/fake_backend.h`.
