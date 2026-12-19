#!/usr/bin/env python3
"""The Bitcoin Core version floor for every regtest run: 29.2.

Below 29.2 a node's mempool can be left corrupt after a reorg
(CVE-2025-62861, fixed in 29.2). Our exits rely on TRUC sibling eviction and
package replacement in that mempool, so a run on an older node proves
nothing about them. Every regtest driver, the program tests' regtest kit and
CI check the node with this tool before they use it.

usage: tools/core-floor.py BITCOIND_BIN_DIR

Runs BITCOIND_BIN_DIR/bitcoind -version and exits 0 when it reports v29.2 or
later, printing the version found. Exits 1, with a line saying why, when the
version is lower, when there is no bitcoind, or when its output names no
released version (a release candidate or a development build; fail closed).

Nodes kept deliberately older to test older relay policy (the 29.0 node of
program_regtest_helpers, which tests the 1 sat/vB defaults) are not checked.
"""
import os
import re
import subprocess
import sys
import time

FLOOR = (29, 2, 0)
FLOOR_NAME = "29.2"
REASON = "CVE-2025-62861: mempool corruption on reorg; our exits rely on sibling eviction"


def version_once(exe):
    """(major, minor, patch), or a string saying why -version named none."""
    try:
        r = subprocess.run([exe, "-version"], capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError) as e:
        return "bitcoind -version did not run: %s" % e
    first = (r.stdout or "").splitlines()[:1]
    # A release only: a candidate or a development build (v29.2.0rc1, v29.99.0-abc) is refused.
    m = re.search(r"\bversion v(\d+)\.(\d+)(?:\.(\d+))?(?=\s|$)", first[0]) if first else None
    if r.returncode != 0 or not m:
        err = " ".join((r.stderr or "").split())[:300]
        return "bitcoind -version names no released version (exit %d): %r%s" % (
            r.returncode, first[0] if first else "", "; stderr: %r" % err if err else "")
    return int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)


def version_of(bindir, tries=3):
    """(major, minor, patch) from bitcoind -version, or a string saying why there is none.

    A run of -version that names no version is tried again, up to `tries` runs in
    all (a busy CI runner once had one exit 1 with no output); the verdict still
    needs a released version from one of them."""
    exe = os.path.join(bindir, "bitcoind")
    if not os.path.isfile(exe) or not os.access(exe, os.X_OK):
        return "no bitcoind in %s" % bindir
    for i in range(tries):
        v = version_once(exe)
        if not isinstance(v, str):
            return v
        if i + 1 < tries:
            time.sleep(1)
    return v + " (%d runs)" % tries


def check(bindir):
    """(ok, message)."""
    v = version_of(bindir)
    if isinstance(v, str):
        return False, "FAIL: Bitcoin Core floor %s: %s" % (FLOOR_NAME, v)
    name = "%d.%d.%d" % v
    if v < FLOOR:
        return False, ("FAIL: Bitcoin Core %s is below the floor %s (%s); give a %s or later node"
                       % (name, FLOOR_NAME, REASON, FLOOR_NAME))
    return True, "Bitcoin Core %s: at or above the floor %s" % (name, FLOOR_NAME)


def main(argv):
    if len(argv) != 2:
        sys.exit(__doc__)
    ok, msg = check(argv[1])
    print(msg, file=sys.stdout if ok else sys.stderr)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
