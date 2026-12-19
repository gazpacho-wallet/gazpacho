#!/usr/bin/env python3
"""Read-only signet check of the gazpacho program (opt-in: GZ_LIVE_TESTS).

    python3 -I signet_check.py PATH_TO_GAZPACHO_TEST WORK_DIR

The test build (gazpacho-test), unlocked with the harness's test passphrase file: a
program starts locked and, with no interface, would wait for an unlock forever
(local-api 4.7). The wallet is a new one in WORK_DIR, holding nothing.

Against public chain servers, reading only (nothing is broadcast):
  - a signet server is accepted: its block 0 is signet's, its tip is read, and
    the wallet's first address is looked up;
  - a mainnet server is refused for a signet program (its block 0 differs).
Needs the network. Exits 0 if every check passes. The signet server is the
first of the host config's `servers` (tools/signet_host.py) when it names any.
"""
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import unlock_args  # noqa: E402

SIGNET = "https://mempool.space/signet/api"
# The first public server of this host's config, if it names any (tools/signet_host.py: servers).
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import signet_host  # noqa: E402
try:
    SIGNET = (signet_host.load().server_urls() or [SIGNET])[0]
except (signet_host.ConfigError, OSError) as _e:      # a broken host config: a FAIL line, not a traceback
    print("FAIL host config: %s" % _e, flush=True)
    sys.exit(1)
MAINNET = "https://mempool.space/api"

failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what, flush=True)
    if not cond:
        failures.append(what)


def run(exe, d, url):
    r = subprocess.run(unlock_args([exe, "--data-dir", d, "--role", "host", "--listen", "127.0.0.1:0", "--no-interface",
                                    "--chain-url", url, "--check-chain"]),
                       capture_output=True, text=True, timeout=120, stdin=subprocess.DEVNULL)
    print(r.stdout + r.stderr, flush=True)
    return r.returncode, r.stdout + r.stderr


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    if not os.path.basename(exe).startswith("gazpacho-test"):
        print("FAIL: give the test build (gazpacho-test): the release program waits locked for an unlock")
        return 1
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    code, out = run(exe, os.path.join(work, "a"), SIGNET)
    m = re.search(r"chain network=signet (?:servers=\d+ )?tip=(\d+) hash=([0-9a-f]{64})", out)
    check(code == 0 and m is not None and int(m.group(1)) > 200000, "a signet server is accepted and its tip read")
    check(re.search(r"wallet network=signet first-address=tb1p[0-9a-z]{58}", out) is not None,
          "the wallet's first address is a signet taproot address")
    check(re.search(r"wallet-outputs count=\d+ total_sat=\d+", out) is not None,
          "the wallet's first address is looked up (read-only)")
    code, out = run(exe, os.path.join(work, "b"), MAINNET)
    check(code == 5 and "is on mainnet, not signet: refused" in out, "a mainnet server is refused (exit %s)" % code)
    if failures:
        print("FAIL: %d check(s)" % len(failures))
        return 1
    print("PASS: signet read-only check")
    return 0


if __name__ == "__main__":
    sys.exit(main())
