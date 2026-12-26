#!/usr/bin/env python3
"""Test for tools/presign/model.py, the pre-signing map's model.

    python3 -I tests/tools/test_presign.py

Runs the model's self-checks (channel.md 11.2's state_blob_size and per-1,000-payment totals,
CLAIM-SAFETY 5.1's rung counts and low fees, the LH-1 spec's per-update figures and ladders, COVER-1.0's rung
bytes, reproduced exactly), then checks that each table of docs/design-2026-12/PRESIGN-MAP.md
sections 3, 4.3a, 4.6a, 4.6b and 4.6c holds exactly the model's rows, in order, and that the figures section 0 quotes are the
model's. Standard library only; no network.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(ROOT, "tools", "presign", "model.py")
DOC = os.path.join(ROOT, "docs", "design-2026-12", "PRESIGN-MAP.md")
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def run(*args):
    return subprocess.run([sys.executable, "-I", TOOL, *args], capture_output=True, text=True)


r = run("--check")
check(r.returncode == 0 and "checks passed" in r.stdout, "model self-checks pass")

r = run()
check(r.returncode == 0, "model prints its tables")
doc = open(DOC, encoding="utf-8").read().splitlines()


def model_tables(out):
    tabs, cur = {}, None
    for ln in out.splitlines():
        if ln.startswith("## ") and ln[4:5] == ".":
            cur = ln[3]
            tabs[cur] = []
        elif cur and ln.startswith("|"):
            tabs[cur].append(ln)
    return tabs


def doc_rows(heading):
    at = [i for i, ln in enumerate(doc) if ln.startswith(heading)]
    if len(at) != 1:
        return None
    out = []
    for ln in doc[at[0] + 1:]:
        if ln.startswith("#"):
            break
        if ln.startswith("|"):
            out.append(ln)
    return out


SECTIONS = {"A": "### 3.1 ", "B": "### 3.2 ", "C": "### 3.3 ", "D": "### 3.4 ", "E": "### 3.7 ",
            "F": "### 4.3a ", "G": "### 4.6a ", "H": "### 4.6b ", "I": "### 4.6c "}
tabs = model_tables(r.stdout)
check(sorted(tabs) == sorted(SECTIONS), f"the model prints tables {''.join(sorted(tabs))}")
for letter, heading in SECTIONS.items():
    rows = doc_rows(heading)
    check(rows is not None, f"the document has one heading {heading.strip()}")
    check(rows == tabs.get(letter), f"table {letter} under {heading.strip()} equals the model's")

# The headline figures of section 0 come from the model's tables.
text = "\n".join(doc)
out = r.stdout
for fig in ("10,272", "2,038", "7,708", "16,348", "28,720", "308,160", "3,081,600", "30,816,000",
            "374,928,000", "861,600", "8,616,000", "86,160,000", "1,048,280,000", "4,225", "11,050",
            "13,328", "1,216", "28.5 ms", "| claim, p = 1,000,000 | 29 | 0 to 5 | 1 to 8 | none | 999,670 |", "| 132 | 11, 1,890 | 11, 14,670 | 11, 99,670 |",
            "| 131 | 0, 1,110 | 3, 7,500 | 6, 50,000 |"):
    check(fig in out, f"the model prints {fig}")
for fig in ("10,272 bytes per channel update", "20,544 bytes", "0.31, 3.1 and 30.8 MB",
            "0.86, 8.6 and 86.2 MB", "375 MB", "1.05 GB", "about 18 kB received", "28,720 bytes received",
            "36,896 bytes", "18,432", "final 12 blocks", "does nothing", "4.2 to 11 kB", "13 to 34 rungs", "13,312 bytes", "28.5 ms", "33 bytes",
            "**the old 1 sat/vB is an observation, never a floor**", "Core 29.1's 0.1 sat/vB", "0.69 sat/vB"):
    check(fig in text, f"the document quotes {fig}")

# The inventory's counts (rev373b N2): rows 1 to 30 in order; 24 pre-signed or prebuilt; 11 built (rows 2, 10 and
# 29 found signed on main by the enumeration of every signing site, spec/safety-rule.md 3b.1).
inv = doc_rows("### 1.1 ") or []
nums_inv = [int(m.group(1)) for m in (re.match(r"\| (\d+) \|", ln) for ln in inv) if m]
check(nums_inv == list(range(1, 31)), "the inventory has rows 1 to 30, in order")
NOT_PRESIGNED = {11, 13, 19, 24, 25, 26}
check(len(set(nums_inv) - NOT_PRESIGNED) == 24, "24 pre-signed or prebuilt classes")
check("There are 30 rows in the inventory. 24 of them" in text, "section 0 states 30 rows and 24 classes")
built = [n for n, ln in zip(nums_inv, [ln for ln in inv if re.match(r"\| \d+ \|", ln)])
         if n not in NOT_PRESIGNED and re.search(r"\| built", ln)]
check(built == [1, 2, 3, 5, 6, 7, 8, 9, 10, 12, 29], f"11 built pre-signed classes (got {built})")
check("11 are built on main" in text, "section 0 states 11 built")

# The tower rule (fix rounds 2 and 3): TR-1 to TR-8 each defined once in 4.6; no fee reading moves a
# late or penalty rung, and none lifts a rung above its height schedule.
for tr in range(1, 9):
    check(len(re.findall(rf"^- \*\*TR-{tr}, ", text, re.M)) == 1, f"TR-{tr} is defined once")
check("No late or penalty rung is chosen by a fee reading" in text
      and "no fee reading lifts any rung above its height schedule" in text,
      "4.1: no fee reading chooses a late or penalty rung, or lifts any rung above its height schedule")
# Fix round 3: round 2's yield (rev373a M-12, rev373b R2-M1), its single-server tip (R2-M2) and its
# 1 sat/vB reference (M-11) are gone; the conflict rule and the confirmed tip are stated.
check("does nothing for that output while a late rung" not in text and "resumes TR-2 at the current tip" not in text,
      "TR-6's yield to a late rung is gone")
check("highest header whose proof of work checks out" not in text, "round 2's single-source tip is gone")
check("conflict exactly when they spend a common outpoint" in text, "the conflict rule is stated")
check("never yields to, or waits on, a rung it does not hold" in text, "no holder waits on a rung it does not hold")
check("One server's headers can never trigger them" in text, "the expensive direction needs a confirmed height")
# Fix round 4 (rev373a M-13, rev373b R3-M1, R3-M2): the height rule is asymmetric, and PSM-3 is no floor.
check("**TR-7, the height: two tips, one per direction**" in text
      and "Ordinary steps follow the ordinary tip" in text and "Expensive, irreversible steps run on the confirmed tip alone" in text,
      "TR-7: ordinary steps on the ordinary tip, expensive steps on the confirmed tip")
check("Every rung of every ladder, every climb step and every" not in text, "round 3's single tip for every step is gone")
check("clock tip" in text and "non-final" in text and "`tip_stalled`" in text,
      "TR-7 states the clock fallback, the step-down on a non-final refusal and the tip_stalled alert")
check("Every input, and what one dishonest or stale source can cause" in text,
      "TR-7 bounds what one dishonest or stale source gains, per input, in both directions")
for h in (25, 26, 27):
    check(len(re.findall(rf"^\| \*\*PS-H{h}\*\* \|", text, re.M)) == 1, f"hostile case PS-H{h} is listed once")
# Fix round 5 (rev373a M-14, M-15, L-13, L-14; rev373b R4-M1, R4-M2, R4-L1): the clock starts only on a gap
# block variance does not explain and runs slow; backed rungs on the confirmed tip alone; no decision on one
# server's mempool answer; the whole rule in one table with a hostile case per cell.
rule = text[:text.index("## 5. Planned or not")]
check("one block per 5 minutes" not in rule and "after 30 minutes with no new header" not in rule
      and "for 30 minutes" not in rule, "round 4's 30-minute, 5-minute clock is gone from sections 0 to 4")
check("h + 1 + ⌊(m − 100)/20⌋" in text and "1 in 22,000" in text, "TR-7 states the 100-minute start and the slow rate")
check("(the higher of the two tips then)" not in text and "anchor" in text,
      "G-2 no longer counts from the higher tip; it counts from the anchor")
check("if that exact transaction is not in its mempool" not in text
      and "re-send every held transaction that is not in the mempool" not in text
      and "down to the first one accepted (TR-7)" not in text,
      "no send is skipped on a mempool answer, and no refusal steps down every path")
check("**placed**" in text and "places nothing" in text, "a rung is placed only by the own node or two servers")
tbl = text[text.index("  - **(c) Every input"):text.index("  - **(d) A reorg**")]
rows = [ln for ln in tbl.splitlines() if ln.strip().startswith("| **")]
INPUT_ROWS = ["**Headers and heights**", "**The commitment's confirmation**", "**Liveness and lag**", "**Mempool acceptance**", "**Refusals and their reasons**",
              "**Fee readings**", "**Transactions seen**", "**The spend status**", "**Time**"]
check([r.split("|")[1].strip().split(" (")[0] for r in rows] == INPUT_ROWS,
      "TR-7 (c) (fix rounds 6 and 7): one table, one row per external input, the commitment's confirmation included")
check(all(len(r.split("|")) == 7 and re.search(r"PS-H\d+", r.split("|")[5]) for r in rows),
      "TR-7 (c): every input row names its hostile cases")
check("**(i)** it cannot cause the loss of the payment" in tbl and "**(ii)** it cannot cause a spend of the member's balance" in tbl
      and "**Everything else is an overpayment of at most one schedule step, or an alert.**" in tbl,
      "TR-7 (c) states the two invariants and the one-step bound")
tabs_i = [ln for ln in tabs.get("I", []) if ln.startswith("| ") and not ln.startswith("| Input") and not ln.startswith("|---")]
model_inputs = []
for ln in tabs_i:
    name = ln.split("|")[1].strip()
    if name not in model_inputs:
        model_inputs.append(name)
check([n.lower().replace("transactions seen", "seen transactions").replace("the spend status", "spend status")
       .replace("liveness and lag", "peer liveness and lag").replace("time", "time (the tower's clock)")
       for n in (x.strip("*") for x in INPUT_ROWS)] == [n.lower() for n in model_inputs],
      "the document's input rows are the model's table I inputs, in order")
check(tabs_i and all(ln.rstrip().endswith("| hold |") for ln in tabs_i) and "EARLY SPEND" not in "\n".join(tabs_i),
      "table I: both invariants hold for every lie of every input")
for h in (28, 29, 30, 31, 32, 33, 34, 35):
    check(len(re.findall(rf"^\| \*\*PS-H{h}\*\* \|", text, re.M)) == 1, f"hostile case PS-H{h} is listed once")
check("only when an expensive step is **due**" in text, "tip_stalled only when an expensive step is due (R4-L1)")
check("## 12. Fix round 5: each fourth re-check finding" in text, "section 12 maps round 5's findings")
# Fix round 6 (rev373a M-16, L-15, L-16, N-12; rev373b R5-M1, R5-L1): no fee reading from the highest server, the own
# node never dropped, TR-5 never skips a send, a full source set for the invariants.
check("## 13. Fix round 6: each fifth re-check finding" in text, "section 13 maps round 6's findings")
check("Each reading takes the higher of the servers" not in text and "take the highest server's" not in rule,
      "R5-M1: no fee reading takes the highest server's")
check("is the **lowest** current reading of the own node" in text and "**at least two sources** give one" in text,
      "4.1 item 3 (fix round 7, R6-M2): the lowest current reading of any two or more sources, the own node counting as one")
check("raises `node_lag` and submits through its servers" not in text and "**The own node is never dropped**" in text,
      "M-16: the own node is never dropped as a submit path")
check("do not send the own lower rung while it is there" not in rule.replace("round 5's \"do not send", ""),
      "R5-L1: TR-5 never skips a send on what is reported present")
check("**full source set**" in text and "`sources_short`" in text, "the invariants' source set and the standing alert")
psm3 = [ln for ln in doc if ln.startswith("| **PSM-3** |")]
check(len(psm3) == 1 and "assume the stricter" not in psm3[0] and "skip rungs" not in psm3[0]
      and "never removes a rung from the send set" in psm3[0], "PSM-3 only alerts for ladders; no assumed 1 sat/vB floor")
check("re-signs live at the new floor" not in text and "rungs 0 to 5 and 7 are skipped" not in text,
      "no other sentence keeps the 1 sat/vB floor (rev373b R3-M2)")
check("When the sources disagree" in text, "TR-7 says what happens when servers disagree")
check("REF_POLICY = OLD_POLICY" not in open(TOOL, encoding="utf-8").read(), "the model's reference is not the old 1 sat/vB")
where = text[text.index("**Where each row goes**"):text.index("- **D-presign-11**")]
check("D-presign-29, -30, -31, -33" in where.split("To #374")[1].split("\n")[0]
      and "D-presign-32" in where.split("To #359")[1].split("\n")[0]
      and "D-presign-34" in where.split("Watchtower-wide")[1].split("\n")[0],
      "rows 29, 30, 31, 33 go to #374; 32 to #359; 34 watchtower-wide")
check("or earlier only if every lower valid rung" not in text, "round 1's escape clause is gone (rev373a M-8)")
check("a rung in the mempool, unmined, is a block left out" not in text, "round 1's mempool ratchet is gone (R1-M2)")

# Decision labels: numbered from D-presign-11 (D-presign-1 to -10 are docs/notes/presigned-safety.md's),
# each defined once in section 7.
defs = re.findall(r"^- \*\*(D-presign-\d+)\*\* `\[(DEVIATION|UNCLEAR|OPTIONS|CRITICAL)\]", text, re.M)
nums = [int(d.split("-")[-1]) for d, _ in defs]
check(nums and nums == list(range(11, 11 + len(nums))), "decisions D-presign-11 onwards, in order, once each")
used = {int(n) for n in re.findall(r"D-presign-(\d+)", text)}
check(used <= set(range(1, 11)) | set(nums), "every D-presign label cited is defined here or in presigned-safety.md")
EXCLUDED = ("tr" + "ust", "stak" + "ing")
check(not re.search("|".join(r"\b" + w for w in EXCLUDED), text, re.I), "the document avoids the words the brief excludes")

# Fix round 7 (rev373a M-17, M-18, L-17, L-18, N-13; rev373b R6-M1, R6-M2, R6-L1): c needs a proof, the own node is
# one source on every input, and every fact the procedure names is a row or derived from rows.
check("## 14. Fix round 7: each sixth re-check finding" in text, "section 14 maps round 7's findings")
for h in (36, 37):
    check(len(re.findall(rf"^\| \*\*PS-H{h}\*\* \|", text, re.M)) == 1, f"hostile case PS-H{h} is listed once")
check("10. **The commitment's confirmation**" in rule and "**Only a proven inclusion counts:**" in rule
      and "**The confirmed c**" in rule and "**The ordinary c**" in rule, "4.1 item 10: c only from a proven inclusion, two c's")
check("**What the own node is taken as right about**" in rule and "**any two of them; the own node counts as one source, like a server**" in rule
      and "own node one of them" not in text and "own node being one of them" not in text
      and "the own node's chain wins" not in rule and "its chain wins" not in rule,
      "4.1 item 1: the own node is one counted source; its chain no longer wins")
check("depth(X)`, which no decision read, is gone" in rule and "and, once the chain ports read it" not in rule,
      "N-13: depth(X) is gone")
check("**Completeness: every fact the procedure names**" in tbl and "**Not from the world**" in tbl,
      "TR-7 (c): the completeness list")
check("or of a penalty (sent from the first proven confirmation" in tbl, "invariant (i) names penalties")
check("when the parent is below `mempoolminfee`" not in rule, "L-18: no mempoolminfee reading decides a live child's package")
own_rows = [ln for ln in tabs_i if "| the own node" in ln]
check(len(own_rows) == 15 and all(ln.rstrip().endswith("| hold |") for ln in own_rows),
      "table I: 15 own-node faults, every one holding both invariants")

if failures:
    print(f"{len(failures)} failure(s)")
    sys.exit(1)
print("all passed")
