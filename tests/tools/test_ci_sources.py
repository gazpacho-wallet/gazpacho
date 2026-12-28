#!/usr/bin/env python3
"""Tests for CI's shared third-party sources (.github/actions/ci-sources;
docs/notes/ci.md, "Shared sources").

    python3 -I tests/tools/test_ci_sources.py

1. sources.sh against a stand-in upstream repository, stand-in tarballs and a
   stand-in curl: a good shared copy is used without its host; a copy with
   another commit, with an object missing, with a changed byte, with a changed
   tarball, with a file more or less, or with a link is refused, and nothing
   is set up from it; a missing copy is fetched; a fetch that fails twice
   works on the third try, and one that always fails fails after five.
2. sources.sh check: the checkout a configure made is refused at another
   commit, with a changed file (also one the index hides), or with a file more.
3. This repository's own pins can be read, and no pause or try is missing.
4. The workflows: every job that configures the project takes its sources
   through the action, one job of ci.yml and of deep-checks.yml packs them
   and cannot fail for it, no cache holds them, and every apt, npm,
   Playwright, pip, curl and git download is one that is tried again. A copy
   whose download failed is dropped with a warning, and a change to the
   action runs the workflows that use it.
Standard library only; nothing is built and no network is used.
"""
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ACTION = os.path.join(ROOT, ".github", "actions", "ci-sources")
SOURCES, RETRY = os.path.join(ACTION, "sources.sh"), os.path.join(ACTION, "retry.sh")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def read(*p):
    with open(os.path.join(ROOT, *p), encoding="utf-8") as f:
        return f.read()


def write(path, data, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data.encode() if isinstance(data, str) else data)
    os.chmod(path, mode)


T = tempfile.mkdtemp(prefix="ci-sources-")
BASE_ENV = {"PATH": os.environ["PATH"], "HOME": os.path.join(T, "home0"), "LC_ALL": "C", "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
            "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid"}


def git(cwd, *a, **kw):
    r = subprocess.run(["git", "-C", cwd] + list(a), env=BASE_ENV, capture_output=True, check=True, **kw)
    return r.stdout.decode("latin-1").strip()


# --- the stand-ins ------------------------------------------------------------
up = os.path.join(T, "upstream")
os.makedirs(up)
git(up, "init", "-q")
git(up, "config", "uploadpack.allowAnySHA1InWant", "true")
write(os.path.join(up, "src", "a.c"), "int a;\n")
write(os.path.join(up, ".gitignore"), "*.o\n")
git(up, "add", "-A")
git(up, "commit", "-q", "-m", "one")
write(os.path.join(up, "src", "a.c"), "int a = 2;\n")
git(up, "commit", "-q", "-am", "two")
PIN = git(up, "rev-parse", "HEAD")
write(os.path.join(up, "src", "a.c"), "int a = 3;\n")
git(up, "commit", "-q", "-am", "three")
OTHER = git(up, "rev-parse", "HEAD")
URL = "file://" + up
PACK = "secp256k1-zkp-%s.pack" % PIN
TARS = {"libsodium-1.0.1.tar.gz": b"sodium\n", "utf8proc-2.0.0.tar.gz": b"utf8proc\n"}
sha = {n: hashlib.sha256(b).hexdigest() for n, b in TARS.items()}
tree = os.path.join(T, "tree")
write(os.path.join(tree, "CMakeLists.txt"),
      "FetchContent_Declare(secp256k1-zkp\n  GIT_REPOSITORY %s\n  GIT_TAG        %s\n)\n" % (URL, PIN))
write(os.path.join(tree, "ports", "storage", "crypto", "CMakeLists.txt"),
      "set(GZ_SODIUM_VERSION 1.0.1)\nset(GZ_SODIUM_SHA256 %s)\nset(GZ_UTF8PROC_VERSION 2.0.0)\nset(GZ_UTF8PROC_SHA256 %s)\n"
      % (sha["libsodium-1.0.1.tar.gz"], sha["utf8proc-2.0.0.tar.gz"]))
for n, b in TARS.items():
    write(os.path.join(T, "served", n), b)
bindir = os.path.join(T, "bin")
# curl: serves the stand-in tarballs, after refusing CURL_FAILS times; git: refuses GIT_FAILS fetches first.
COUNT = """n=$(cat "$COUNTS/%(who)s" 2>/dev/null || echo 0); n=$((n + 1)); echo "$n" > "$COUNTS/%(who)s"
[ "$n" -gt "${%(var)s:-0}" ] || { echo "%(who)s: 403" >&2; exit 22; }
"""
write(os.path.join(bindir, "curl"), "#!/bin/sh\n" + COUNT % {"who": "curl", "var": "CURL_FAILS"} +
      'while [ $# -gt 1 ]; do [ "$1" = -o ] && out=$2; shift; done\ncp "%s/served/${1##*/}" "$out"\n' % T, 0o755)
write(os.path.join(bindir, "git"), '#!/bin/sh\ncase " $* " in *" fetch "*)\n' + COUNT % {"who": "git", "var": "GIT_FAILS"} +
      ';; esac\nexec "%s" "$@"\n' % shutil.which("git"), 0o755)
runs = [0]


def sources(mode, where, git_fails=0, curl_fails=0, src=tree):
    """Run sources.sh with a home, counters and a GITHUB_ENV of its own."""
    runs[0] += 1
    d = os.path.join(T, "run%d" % runs[0])
    for x in ("home", "counts", "tmp"):
        os.makedirs(os.path.join(d, x))
    env = dict(BASE_ENV, PATH=bindir + ":" + BASE_ENV["PATH"], HOME=os.path.join(d, "home"), TMPDIR=os.path.join(d, "tmp"),
               COUNTS=os.path.join(d, "counts"), GITHUB_ENV=os.path.join(d, "env"), GIT_FAILS=str(git_fails),
               CURL_FAILS=str(curl_fails), GZ_RETRY_DELAYS="0 0 0 0")
    r = subprocess.run(["bash", SOURCES, mode, src, where], env=env, capture_output=True, text=True)

    def count(w):
        p = os.path.join(d, "counts", w)
        return int(open(p).read()) if os.path.exists(p) else 0
    r.git, r.curl, r.env, r.home = count("git"), count("curl"), env, env["HOME"]
    r.set_up = os.path.exists(os.path.join(r.home, ".gitconfig")) or os.path.exists(env["GITHUB_ENV"])
    return r


# --- 1. pack and use ------------------------------------------------------------
shared = os.path.join(T, "shared")
r = sources("pack", shared)
check(r.returncode == 0 and sorted(os.listdir(shared)) == sorted([PACK] + list(TARS)), "pack: the three pinned files " + r.stderr)


def cmake_clone(run):
    """What CMake does: clone the pinned URL, check out the pin."""
    d = os.path.join(run.home, "clone")
    a = subprocess.run(["git", "clone", "-q", "--no-checkout", URL, d], env=run.env, capture_output=True, text=True)
    b = subprocess.run(["git", "-C", d, "checkout", "-q", PIN, "--"], env=run.env, capture_output=True, text=True)
    return d if a.returncode == 0 and b.returncode == 0 else None


r = sources("use", shared)
check(r.returncode == 0 and r.git == 0 and r.curl == 0, "use: a good shared copy, nothing downloaded " + r.stderr)
check("::warning::" not in r.stdout + r.stderr, "use: a good shared copy gives no warning")
os.rename(up, up + ".away")
d = cmake_clone(r)
check(d is not None and git(d, "rev-parse", "HEAD") == PIN and open(os.path.join(d, "src", "a.c")).read() == "int a = 2;\n",
      "use: a later clone of the pinned URL works with its host gone, at the pinned commit")
os.rename(up + ".away", up)
dep = open(r.env["GITHUB_ENV"]).read().strip()
check(dep.startswith("GZ_DEPS_DIR=") and sorted(os.listdir(dep.split("=", 1)[1])) == sorted(TARS), "use: GZ_DEPS_DIR holds the tarballs")


def copy():
    d = os.path.join(T, "copy%d" % runs[0])
    shutil.copytree(shared, d)
    return d


def refused(d, what, says):
    r = sources("use", d)
    check(r.returncode == 1 and says in r.stderr and not r.set_up and r.git == 0 and r.curl == 0,
          "refused, nothing fetched or set up: %s (%s)" % (what, r.stderr.strip().split("\n")[-1]))


def pack_of(objects, *flags):
    return subprocess.run(["git", "-C", up, "pack-objects", "-q", "--stdout"] + list(flags), input=objects.encode(), env=BASE_ENV,
                          capture_output=True, check=True).stdout


d = copy()
write(os.path.join(d, PACK), pack_of("%s\n^%s\n" % (OTHER, PIN), "--revs"))
refused(d, "a pack of another commit under the pinned name", "")
d = copy()
only = git(up, "rev-list", "--objects", "--no-object-names", OTHER, "--not", PIN) + "\n" + \
    git(up, "rev-parse", OTHER + "^{tree}", OTHER + ":src", OTHER + ":.gitignore", OTHER + ":src/a.c") + "\n"
write(os.path.join(d, PACK), pack_of("".join(sorted(set(only.splitlines(True))))))
refused(d, "a whole, sound pack of another commit", "is not in the pack")
d = copy()
write(os.path.join(d, PACK), pack_of("\n".join(git(up, "rev-parse", PIN, PIN + "^{tree}", PIN + ":src", PIN + ":.gitignore").split()) + "\n"))
refused(d, "the pinned commit with one file's content missing", "does not hold the whole pinned commit")
d = copy()
b = bytearray(open(os.path.join(d, PACK), "rb").read())
b[len(b) // 2] ^= 1
write(os.path.join(d, PACK), bytes(b))
refused(d, "a pack with one bit changed", "not a sound git pack")
for n in TARS:
    d = copy()
    write(os.path.join(d, n), "other\n")
    refused(d, "a changed " + n, "pinned SHA-256")
d = copy()
write(os.path.join(d, "extra"), "")
refused(d, "a file more", "other files")
d = copy()
os.remove(os.path.join(d, PACK))
refused(d, "the pack missing beside the tarballs (a stale or partial copy)", "other files")
d = copy()
os.rename(os.path.join(d, PACK), os.path.join(T, "elsewhere.pack"))
os.symlink(os.path.join(T, "elsewhere.pack"), os.path.join(d, PACK))
refused(d, "a link in place of the pack", "not a regular file")

nowhere = os.path.join(T, "nowhere")
r = sources("use", nowhere)
check(r.returncode == 0 and r.git == 1 and r.curl == 2 and cmake_clone(r) is not None, "a missing copy is fetched " + r.stderr)
check(r.stdout.count("::warning::") == 1, "a missing copy is fetched with a visible warning")
os.makedirs(nowhere)
r = sources("use", nowhere)
check(r.returncode == 0 and r.git == 1 and r.stdout.count("::warning::") == 1, "an empty folder counts as missing, with the warning")
r = sources("use", os.path.join(T, "none"), git_fails=2)
check(r.returncode == 0 and r.git == 3 and cmake_clone(r) is not None, "the git fetch fails twice, then works")
r = sources("use", os.path.join(T, "none"), git_fails=99)
check(r.returncode == 1 and r.git == 5 and not r.set_up, "a git fetch that always fails: five tries, then an error")
r = sources("use", os.path.join(T, "none"), curl_fails=4)
check(r.returncode == 0 and r.curl == 6, "libsodium's two hosts refuse twice each, then work")
r = sources("pack", os.path.join(T, "packed"), curl_fails=99)
check(r.returncode == 1 and not os.path.exists(os.path.join(T, "packed")), "a pack that fails leaves no half copy")
two = os.path.join(T, "two")
shutil.copytree(tree, two)
write(os.path.join(two, "CMakeLists.txt"), read("CMakeLists.txt").replace("GIT_TAG  ", "GIT_TAG_NOT  "))
check(sources("use", shared, src=two).returncode == 1, "a tree whose pin cannot be read is refused")

# --- 2. the checkout a configure made --------------------------------------------


def built(change=None, at=PIN):
    b = os.path.join(T, "build%d" % runs[0])
    s = os.path.join(b, "_deps", "secp256k1-zkp-src")
    os.makedirs(os.path.dirname(s))
    git(T, "clone", "-q", "--no-checkout", URL, s)
    git(s, "checkout", "-q", at, "--")
    if change:
        change(s)
    return sources("check", b)


check(built().returncode == 0, "check: the pinned commit, clean")
check("not the pinned" in built(at=OTHER).stderr, "check: another commit is refused")
check("differs" in built(lambda s: write(os.path.join(s, "src", "a.c"), "int a = 9;\n")).stderr, "check: a dirty tree is refused")


def hidden(s):
    git(s, "update-index", "--assume-unchanged", "src/a.c")
    write(os.path.join(s, "src", "a.c"), "int a = 9;\n")


check("differs" in built(hidden).stderr, "check: a change the index hides is refused")
check("differs" in built(lambda s: write(os.path.join(s, "x.o"), "")).stderr, "check: an ignored file more is refused")
check(sources("check", os.path.join(T, "nobuild")).returncode == 1, "check: no checkout is refused")

# --- 3. this repository's pins, the pauses ----------------------------------------
os.makedirs(os.path.join(T, "bad"))
write(os.path.join(T, "bad", "x"), "")
r = sources("use", os.path.join(T, "bad"), src=ROOT)
check("other files" in r.stderr, "this repository's own pins are read")
pauses = [int(x) for x in re.search(r"GZ_RETRY_DELAYS-([0-9 ]+)\}", read(".github", "actions", "ci-sources", "retry.sh")).group(1).split()]
check(len(pauses) == 4 and sum(pauses) >= 180 and min(pauses) >= 10, "five tries over three minutes")
r = subprocess.run(["bash", RETRY, "sh", "-c", "exit 7"], env=dict(BASE_ENV, GZ_RETRY_DELAYS="0 0 0 0"), capture_output=True)
check(r.returncode == 7, "retry.sh ends with the command's own status")

# --- 4. the workflows ---------------------------------------------------------------


def code(text):
    return "\n".join(l for l in text.split("\n") if not l.lstrip().startswith("#"))


USES = re.compile(r"uses: \./(?:\S+/)?\.github/actions/(?:gz-build|ci-sources)$", re.M)
NEEDS = re.compile(r"cmake (?:-B|-S)|python3 -I tools/mutate-[\w-]+\.py(?! --check-manifests)|deep-checks\.py mutate")
found = 0
for path in sorted(glob.glob(os.path.join(ROOT, ".github", "workflows", "*.yml"))):
    name, text = os.path.basename(path), code(open(path, encoding="utf-8").read())
    for job in re.split(r"(?m)^(?=  [\w-]+:$)", text[text.index("\njobs:\n"):])[1:]:
        m = NEEDS.search(job)
        if m:
            found += 1
            u = USES.search(job)
            check(u is not None and u.start() < m.start(), "%s, %s: takes the shared sources before it configures" % (name, job.split(":")[0].strip()))
check(found >= 12, "the jobs that configure were found (%d)" % found)
gz = code(read(".github", "actions", "gz-build", "action.yml"))
check(0 < gz.find("sources.sh\" use .") < gz.find("cmake -B") < gz.find("sources.sh\" check ."), "gz-build: use, configure, check")
for name in ("ci-sources", "gz-build"):
    text = code(read(".github", "actions", name, "action.yml"))
    get = re.search(r"id: shared\n((?:      .*\n)+)", text)
    check(get and "continue-on-error: true" in get.group(1) and "digest-mismatch: error" in get.group(1),
          name + ": a download with a wrong digest fails its step, not the job")
    drop, use = text.find('[ "$SHARED" = success ] || rm -rf "$RUNNER_TEMP/ci-sources"'), text.find('sources.sh" use ')
    check("SHARED: ${{ steps.shared.outcome }}" in text and 0 < drop < use, name + ": what a failed download left is deleted before sources.sh, which warns")
for name in ("deep-checks.yml", "regtest-helpers.yml", "regtest-mass-exit.yml"):
    paths = re.search(r"\n    paths:\n((?:      - .*\n)+)", code(read(".github", "workflows", name)))
    check(paths and "      - .github/actions/ci-sources/**\n" in paths.group(1), name + ": a change to the shared sources runs it")
scope = re.search(r"grep -Eq '([^']+)' <<< \"\$changed\"", read(".github", "workflows", "wallet-break-checks.yml"))
check(scope and re.search(scope.group(1), ".github/actions/ci-sources/sources.sh") and not re.search(scope.group(1), "docs/notes/ci.md"),
      "wallet-break-checks.yml: a change to the shared sources runs it")
for name in ("ci.yml", "deep-checks.yml"):
    text = code(read(".github", "workflows", name))
    step = re.search(r"id: sources\n((?:        .*\n)+)", text)
    up_ = re.search(r"steps\.sources\.outcome == 'success'\n((?:        .*\n)+)", text)
    check(step and "continue-on-error: true" in step.group(1) and "timeout-minutes: 4" in step.group(1) and "sources.sh pack" in step.group(1),
          name + ": the packing step cannot fail its job")
    check(up_ and "continue-on-error: true" in up_.group(1) and "name: ci-sources" in up_.group(1), name + ": nor can the hand-over")
for path in sorted(glob.glob(os.path.join(ROOT, ".github", "**", "*.yml"), recursive=True)):
    name, text = os.path.relpath(path, ROOT), code(open(path, encoding="utf-8").read())
    for m in re.finditer(r"uses: actions/cache\S*.*\n(?:\s+(?:with|path|key|restore-keys):.*\n)+", text):
        check("ci-sources" not in m.group(0) and "gz-sources" not in m.group(0) and "tarballs" not in m.group(0), name + ": no cache holds the sources")
    for line in text.split("\n"):
        if re.search(r"\bcurl -", line):
            check("--retry 4 --retry-delay 45 --retry-all-errors" in line, name + ": curl tries again: " + line.strip()[:60])
        if re.search(r"\bgit (?:-C \S+ )?(?:fetch|clone)\b", line):
            check("retry.sh" in line, name + ": tried again: " + line.strip()[-60:])
        if re.search(r"\bnpm ci\b|playwright install|pip install", line):
            check("retry.sh" in line, name + ": tried again: " + line.strip()[-50:])
        if "apt-get" in line and not name.endswith("gz-build/action.yml"):
            check(False, name + ": packages go through apt.sh: " + line.strip()[:60])

shutil.rmtree(T, ignore_errors=True)
print("%d failure(s)" % len(failures))
sys.exit(1 if failures else 0)
