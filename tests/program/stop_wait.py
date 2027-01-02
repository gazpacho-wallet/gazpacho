#!/usr/bin/env python3
"""program_stop_wait: how long the tests wait for a program to stop (gzp_harness.Proc.stop).

    python3 -I stop_wait.py WORK_DIR

program_journal_powercut_full failed once, "restore K=37 start 1: stops cleanly", on a loaded machine: the program had
closed its journal and was in the last syncs of its diagnostics when its 10 seconds were over, and was killed. The wait
now leaves out the time a thread waits for the disk, and only that. The stand-ins here end, on SIGTERM:

  disk    after 3 s in uninterruptible sleep, as in a slow sync (a spawn whose child cannot start yet: the parent of a
          vfork sleeps so): it is waited for, and ends with its own status;
  sleeps  after 3 s asleep, and spins, after 3 s at work: killed after the 1 s they are given;
  disk    again, with a limit of 1 s for the disk: killed too, so no wait is without an end.
"""
import os
import shutil
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, kill_all  # noqa: E402

check = Checks()

STAND_IN = r"""
import os, signal, sys, time
how, fifo = sys.argv[1:]
def end(*_):
    if how == "disk":
        os.posix_spawn("/bin/true", ["true"], {}, file_actions=[(os.POSIX_SPAWN_OPEN, 0, fifo, os.O_RDONLY, 0)])
    elif how == "sleeps":
        time.sleep(3)
    else:
        t = time.monotonic()
        while time.monotonic() - t < 3:
            pass
    os._exit(7)
signal.signal(signal.SIGTERM, end)
print("ready", flush=True)
while True:
    signal.pause()
"""


def main():
    work = os.path.abspath(sys.argv[1])
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    procs = []

    def one(name, how, want, **limits):
        fifo = os.path.join(work, name)
        os.mkfifo(fifo)
        p = Proc(name, [sys.executable, "-I", "-c", STAND_IN, how, fifo], work)
        procs.append(p)
        check(p.wait_for("ready") is not None, "%s: started" % name)
        waited = []
        if how == "disk":
            # the child's open returns once a writer has the FIFO open; held a moment so that it sees it
            def free():
                fd = os.open(fifo, os.O_RDWR | os.O_NONBLOCK)
                time.sleep(1)
                os.close(fd)
            freed = threading.Timer(3, free)
            freed.start()
            seen = threading.Thread(target=lambda: (time.sleep(0.5), waited.append(p.in_disk_wait())))
            seen.start()
        code = p.stop(**limits)
        if how == "disk":
            seen.join()
            freed.join()
            check(waited == [True], "%s: the stand-in does wait as for a disk" % name)
        check(code == want, "%s: exit %s, wanted %s (%s)" % (name, code, want, p.stop_took))

    try:
        one("disk", "disk", 7, timeout=1)
        one("sleeps", "sleeps", None, timeout=1)
        one("spins", "spins", None, timeout=1)
        one("disk-limit", "disk", None, timeout=1, disk_max=1)
    finally:
        kill_all(procs)
    return check.result("program_stop_wait", work)


if __name__ == "__main__":
    sys.exit(main())
