# The interface in a browser

TEST ONLY. These Playwright tests drive the interface (`web/`) in a real browser against `gz-api-fake`, the API server with the fake backend, which is not a wallet. They are the Slice 1 walkthrough of `spec/local-api.md` 23.1 item 1 as far as it can run before the program is wired to the API (P6): every flow goes through the real HTTP server, its browser checks, its sessions and its event stream; only the wallet behind it is pretend.

| File | What it covers |
|---|---|
| `first-run.spec.mjs` | The start link and its token; create a wallet with the six suggested words; the 24 words (shown on request, hidden with the tab, gone after Done, after leaving and on `pagehide`); the backup check and a failed check; restore, a wrong word, a weak password; no start link; the hijack warning |
| `signin.spec.mjs` | A wrong password and the delay; sign-out against lock; lock during a call; idle sign-out with events flowing; a fresh sign-in on demand; a second tab |
| `flows.spec.mjs` | Add a host by address; terms and fit; join; the waiting view; the signing moment; a refusal at the app's own check; signing that did not finish; funding; the live factory; conditions (tighten, loosen); several lobbies; pause; host a lobby (preview, open with the password, seats, removal, a member seen to leave at its check, early start, funding by itself, live); cancel; node busy; the chain view in doubt; the event stream dropping and resuming; the program not answering |
| `signing.spec.mjs` | Draft 5: the password with a ready under `at_join`, a locked seat after a restart and "Mark ready in all", the signing setting saved for the next start, Slice 1 accountability, the host's locked seats, a junk start token |
| `multiprocess.spec.mjs` | A host and two members, real `gazpacho-test` processes through their own interfaces: one lobby opened, joined and readied up to the ready check, a refusal seen by the host. Needs `GZ_PROGRAM`; fixme until P6a (`GZ_P6A`) |
| `slice1-walkthrough.spec.mjs` | The Slice 1 walkthrough on a real chain (`SLICES.md`, "Done when"): a host and three members make their wallets in the interface, the host is paid and opens a lobby, a fourth member tightens its conditions and its app leaves (seen on its screen and the host's), three join ready, sign, the host funds, and every screen shows the factory Active. Run by `tools/slice1-run.py` (regtest or signet), which pays the host, records screenshots and a written log, and runs the same flow again through the local API; skipped otherwise. A party signed out by the idle rule during a long wait (the coin, the funding, its burial) signs in again with its password, as a person would; the log and a screenshot say so. Only the idle rule's sign-out is healed (the program's own "signed out (idle)" line), a bounded number of times per wait; any other sign-out fails the run. `--idle-ms` (regtest, `gazpacho-test --test-idle-ms`, at least 180000) rehearses it |
| `slice1-idle.spec.mjs` | The walkthrough's sign-in-again rules (`slice1-idle.mjs`) without a chain: only the idle line counts, the cap on sign-ins in one wait, and a password fill that fails gives an error without the value |
| `tabs.spec.mjs` | Three tabs on one session: the third, over the stream cap, follows relayed events and takes over when a streaming tab closes, or after 30 s when the streaming tabs crash during the signing moment |
| `quality.spec.mjs` | The headers the files are served with; no request to any other host; mainnet refused; unknown states; keyboard; labels; phone width; contrast in light and dark |
| `helpers.mjs` | Starts `gz-api-fake --story` and sends it the story's lines; a forwarder that plays a failing tunnel; the page fixture |
| `check_static.py` | Not a browser test: the static rules for the files in `web/` (CTest `web_static_check`) |

Every test's page is watched by the fixture in `helpers.mjs`: each request must go to the local API's own origin, no address may carry a fragment, a secret-looking query or a 64-hex segment, and the page must raise no script error and no content-security-policy report.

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
