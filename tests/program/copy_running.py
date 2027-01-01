#!/usr/bin/env python3
"""program_copy_running: the copy the harness takes of a running program's folder (gzp_harness.copy_running).

    python3 -I copy_running.py WORK_DIR

The program renames its diagnostics files into place while a helper copies its folder (program_close_request failed
so once). Here the order is forced: a file is renamed, or removed, after its folder was listed and before any file of
it is copied. No program is run, nothing waits, nothing is tried twice.

  1. diag/002.gzt.tmp renamed: a plain copytree fails (the order is the one that hurt); copy_running does not, and
     leaves out that file only.
  2. The two helpers that copy a running program's folder, payments_harness.Factory.dump and big_factory.sweep_tool,
     go through the same order.
  3. A file of the journal that vanishes, temporary or not, still fails the copy; so does a temporary file of any
     folder but the program's own diag/. Left where it stands, each is copied.
"""
import os
import shutil
import subprocess
import sys
import types

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import big_factory  # noqa: E402
import payments_harness  # noqa: E402
from gzp_harness import Checks, copy_running  # noqa: E402

FILES = ("identity", "journal.gzj", "journal.gzj.tmp", "mark.gzm", "lock", "api.sock", "diag/001.gzt",
         "diag/002.gzt.tmp", "store/keys.gzk.tmp", "store/diag/003.gzt.tmp")
TMP = "diag/002.gzt.tmp"
real_copytree = shutil.copytree


def make(folder):
    shutil.rmtree(folder, ignore_errors=True)
    for f in FILES:
        os.makedirs(os.path.dirname(os.path.join(folder, f)), exist_ok=True)
        with open(os.path.join(folder, f), "w") as out:
            out.write("member regtest\n")
    return folder


def files(folder):
    return sorted(os.path.relpath(os.path.join(d, n), folder) for d, _, ns in os.walk(folder) for n in ns)


def forced(src, rel, to, copy):
    """copy() with src/rel renamed to src/`to` (None: removed) once its folder is listed. (the error or None, moved)"""
    at, moved = os.path.join(src, rel), []

    def copytree(a, b, symlinks=False, ignore=None):
        shutil.copytree = real_copytree            # which calls itself by this name for each folder inside

        def listed(folder, names):
            if folder == os.path.dirname(at) and os.path.basename(at) in names and not moved:
                moved.append(rel)
                os.rename(at, os.path.join(src, to)) if to else os.unlink(at)
            return ignore(folder, names) if ignore else set()
        return real_copytree(a, b, symlinks=symlinks, ignore=listed)
    shutil.copytree = copytree
    try:
        copy()
        return None, moved == [rel]
    except shutil.Error as e:
        return e, moved == [rel]
    finally:
        shutil.copytree = real_copytree


def main():
    work = os.path.abspath(sys.argv[1])
    shutil.rmtree(work, ignore_errors=True)
    check = Checks()
    src, dst = os.path.join(work, "m1"), os.path.join(work, "copy")

    def clean():
        shutil.rmtree(dst, ignore_errors=True)
        return make(src)

    # 1
    clean()
    err, moved = forced(src, TMP, "diag/002.gzt", lambda: shutil.copytree(src, dst))
    check(moved and err is not None and TMP in str(err), "1: a plain copy fails in this order (%s)" % err)
    clean()
    err, moved = forced(src, TMP, "diag/002.gzt", lambda: copy_running(src, dst))
    check(moved and err is None, "1: copy_running does not (%s)" % err)
    check(files(dst) == sorted(set(FILES) - {TMP}), "1: and leaves out that file only (%s)" % files(dst))

    # 2
    f = object.__new__(payments_harness.Factory)
    f.work, f.exe = work, "gazpacho-test"
    w = types.SimpleNamespace(work=os.path.join(work, "w"), args=lambda *a: ["gazpacho-test", "--data-dir", "here"])
    ran = []
    real_run = subprocess.run
    subprocess.run = lambda a, **kw: ran.append(a) or subprocess.CompletedProcess(a, 0, "", "")
    try:
        clean()
        err, moved = forced(src, TMP, "diag/002.gzt", lambda: f.dump(types.SimpleNamespace(name="m1")))
        got = files(os.path.join(work, "jcopy", "m1"))
        check(moved and err is None and len(ran) == 1, "2: the payments harness's dump goes through (%s)" % err)
        check(got == sorted(set(FILES) - {TMP, "lock", "api.sock"}), "2: its copy holds the rest (%s)" % got)
        host = make(os.path.join(w.work, "host"))
        err, moved = forced(host, TMP, "diag/002.gzt", lambda: big_factory.sweep_tool(w, 1))
        check(moved and err is None and len(ran) == 2, "2: the big factory's sweep tool goes through (%s)" % err)
    finally:
        subprocess.run = real_run

    # 3
    for rel in ("journal.gzj", "journal.gzj.tmp", "mark.gzm", "diag/001.gzt", "store/keys.gzk.tmp",
                "store/diag/003.gzt.tmp"):
        clean()
        err, moved = forced(src, rel, None, lambda: copy_running(src, dst))
        check(moved and err is not None and rel in str(err), "3: %s vanishes: the copy fails (%s)" % (rel, err))
    return check.result("program_copy_running", work)


if __name__ == "__main__":
    sys.exit(main())
