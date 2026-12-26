#!/usr/bin/env python3
"""program_slice1_walkthrough (docs/SLICES.md, Slice 1 "Done when"; docs/notes/integration.md 11): the
walkthrough in the interface, on a regtest node of its own.

    python3 -I slice1_walkthrough.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Runs tests/web/slice1-walkthrough.spec.mjs once through tools/slice1-run.py (--ui-runs 1, no API run: that
is program_slice1_life): a host and five members, each a gazpacho-test process from an empty folder, every
action clicked in the web screens in Chromium: wallets with the backup check, the host's coin, the lobby,
a member whose conditions are not met seeing "Join is off" with the reason, a member whose tightened
conditions make its app leave (on its screen and the host's), three members joining ready, the signing,
the funding, every screen Active; the Factories screen (known gap LIFE-2); then a second factory straight
after on the same processes. A screenshot of each stage, the written log and every process's output are
kept under WORK_DIR/run (test artefacts, never committed; PRIVATE/ holds the wallets).

Exits 77 (skipped) without bitcoind (BITCOIN_BIN_DIR, else GZ_BITCOIN_BIN) or without Playwright
(tests/web/node_modules and npx on PATH). Passes on "EXPECTED-RED WALKTHROUGH: " while known gaps stand
(the walkthrough's summary lists them), or on "PASS: the walkthrough"."""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    program, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    # CTest gives every program_* test GZP_TEST_PASSPHRASE_FILE (program/CMakeLists.txt, "The unlock for every
    # program test"): with it the test build makes and unlocks a wallet by itself at its start, the very step a
    # person does here. Taken out of every process this run starts, so each makes its wallet through the API.
    for k in ("GZP_TEST_PASSPHRASE_FILE", "GZP_TEST_KDF_FLOOR"):
        os.environ.pop(k, None)
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir and shutil.which("bitcoind"):
        bindir = os.path.dirname(shutil.which("bitcoind"))
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    if not shutil.which("npx") or not os.path.isdir(os.path.join(ROOT, "tests", "web", "node_modules", "@playwright", "test")):
        print("SKIP: no Playwright (npx, and npm ci in tests/web)")
        return 77
    out = os.path.join(work, "run")
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "slice1-run.py"), "--chain", "regtest",
                        "--program", program, "--bitcoin-bin", bindir, "--out", out, "--ui-runs", "1", "--api-runs", "0",
                        "--no-recover"])
    try:
        with open(os.path.join(out, "ui-run-1", "summary.json")) as f:
            summary = json.load(f)
    except (OSError, ValueError):
        summary = {}
    print("walkthrough summary: %s" % json.dumps({k: summary.get(k) for k in ("result", "error", "known_gaps",
                                                                            "funding_txid", "funding_txid_2")}))
    print("screenshots and logs: %s" % os.path.join(out, "ui-run-1"))
    if r.returncode != 0 or summary.get("result") != "pass":
        print("FAILED: the walkthrough (slice1-run exit %d)" % r.returncode)
        return 1
    gaps = summary.get("known_gaps") or []
    if gaps:
        print("EXPECTED-RED WALKTHROUGH: every step passed except the known gaps: %s" % ", ".join(gaps))
    else:
        print("PASS: the walkthrough in the interface")
    return 0


if __name__ == "__main__":
    sys.exit(main())
