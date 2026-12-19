#!/usr/bin/env python3
"""decgate: which decisions of a pull request are not yet in the register.

    python3 -I tools/decisions/decgate.py PR_NUMBER [REGISTER] [--body-file FILE]

Reads the pull request body with `gh pr view PR_NUMBER --repo gazpacho-wallet/gazpacho --json body` (or from
FILE, for offline use), and lists every decision label in it: the ID that
opens a line tagged [DEVIATION], [UNCLEAR], [OPTIONS] or [CRITICAL], with
its tags. An ID that a tagged line only cites mid-sentence, and no line
defines, is listed too, marked "cited only". Lines in HTML comments and
fenced code are skipped, as in PR #219's check.

Given REGISTER (the private markdown register), it also names the labels no
register row holds (a row's range D-x-3..7 holds D-x-3 to D-x-7).

Prints labels, tags and line numbers only, never the body's text. Never
writes to GitHub: its one call is `gh pr view`.

Exit: 0 every label is in the register (or no register given); 1 some are
missing; 2 the body or the register could not be read.
Tagged lines without an ID are named as warnings (the pull request check
fails on them).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import declib  # noqa: E402


def parse_args(argv):
    args = list(argv)
    body_file = None
    if "--body-file" in args:
        i = args.index("--body-file")
        if i + 1 >= len(args):
            raise ValueError("--body-file needs a file")
        body_file = args[i + 1]
        del args[i:i + 2]
    if not args or len(args) > 2 or any(a.startswith("-") for a in args):
        raise ValueError("usage: decgate.py PR_NUMBER [REGISTER] [--body-file FILE]")
    declib.check_pr(args[0])
    return args[0], (args[1] if len(args) > 1 else None), body_file


def main(argv):
    try:
        pr, register, body_file = parse_args(argv)
        body = declib.load_body(pr, body_file)
        reg = declib.read_register(register) if register else None
    except (ValueError, RuntimeError, OSError) as e:
        print("decgate: " + declib.redact(str(e)), file=sys.stderr)
        return 2
    labelled, unlabelled = declib.decisions_in_body(body)
    known = declib.register_ids(reg) if reg else set()
    missing = []
    for d in labelled:
        state = ""
        if reg is not None:
            if d["label"] in known:
                state = "  in register"
            else:
                state = "  MISSING"
                missing.append(d["label"])
        where = f"line {d['line']}" if d["defined"] else f"line {d['line']}, cited only"
        print(f"{d['label']}  {' '.join('[' + t + ']' for t in d['tags'])}  ({where}){state}")
    for no, _ in unlabelled:
        print(f"warning: line {no}: a tagged line without a decision ID")
    summary = f"PR #{pr}: {len(labelled)} decision labels, {len(unlabelled)} tagged lines without an ID"
    if reg is not None:
        summary += f", {len(missing)} not in the register"
    print(summary)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
