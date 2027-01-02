"""One CI run's job logs, read job by job through gh.

Used by the tools that refresh the weight files (tools/ctest-weights.py,
tools/msan-weights.py, tools/valgrind-weights.py, tools/node-mutant-weights.py)
for --run RUN_ID. `gh run view ID --log` fails on a run of about 150 jobs, so
the run's jobs are listed (`gh api .../runs/ID/jobs`, every page) and only the
logs of the jobs wanted are read, one call each. Standard library and gh.
"""
import json
import subprocess
import sys

REPO = "repos/gazpacho-wallet/gazpacho"


def gh(*args):
    return subprocess.run(["gh"] + list(args), check=True, stdout=subprocess.PIPE, text=True,
                          errors="replace").stdout


def job_log(job):
    """One job's log. A job log holds terminal escape sequences (the compiler's colours), and gh 2.108
    refuses to print those unless told to: it then prints nothing and fails. An older gh does not know the
    flag, and prints the log without it."""
    path = "%s/actions/jobs/%s/logs" % (REPO, job)
    r = subprocess.run(["gh", "api", "--allow-escape-sequences", path], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, text=True, errors="replace")
    if r.returncode == 0:
        return r.stdout
    if "allow-escape-sequences" in r.stderr:
        return gh("api", path)
    sys.exit("gh api %s failed: %s" % (path, r.stderr.strip()))


def run_logs(run, prefixes):
    """The logs, one string a job, of the run's jobs whose name starts with one of PREFIXES and that got a
    runner (a job cancelled while it waited for one has no steps and no log). Fails if there is none."""
    wanted = " or ".join("startswith(%s)" % json.dumps(p) for p in prefixes)
    jobs = gh("api", "--paginate", "%s/actions/runs/%s/jobs?per_page=100" % (REPO, run),
              "-q", ".jobs[] | select(.name | %s) | select(.steps != []) | .id" % wanted).split()
    if not jobs:
        sys.exit("run %s has no job named %s... that ran" % (run, " or ".join(prefixes)))
    for job in jobs:
        yield job_log(job)
