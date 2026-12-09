"""Compares the tower wire tables in spec/watchtower.md 3.4 with the code's
(test_tower_wire --dump): every kind's required records and every record's
type, name and size. Run: wire_table.py SPEC TEST_BINARY."""
import re
import subprocess
import sys

SIZES = {"`u8`": (1, 1), "`u16`": (2, 2), "`u32`": (4, 4), "`u64`": (8, 8)}


def size_of(cell):
    cell = cell.strip()
    if cell in SIZES:
        return SIZES[cell]
    m = re.fullmatch(r"([\d,]+) to ([\d,]+)", cell)
    if m:
        return int(m.group(1).replace(",", "")), int(m.group(2).replace(",", ""))
    n = int(cell.replace(",", ""))
    return n, n


def spec_tables(path):
    text = open(path, encoding="utf-8").read()
    sec = text.split("### 3.4 ", 1)[1].split("\n## ", 1)[0]
    kinds, records = {}, {}
    part = sec.split("**Kinds.**", 1)[1].split("**Records.**", 1)
    for line in part[0].splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) == 5 and cells[0].isdigit() and cells[0] != "2":
            req = [] if cells[3] == "—" else [int(x.split()[0]) for x in cells[3].split(",")]
            kinds[int(cells[0])] = sorted(req)
    for line in part[1].split("**Parts**", 1)[0].splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) == 4 and cells[0].isdigit():
            records[int(cells[0])] = (cells[1].strip("`"), size_of(cells[2]))
    return kinds, records


def main():
    kinds, records = spec_tables(sys.argv[1])
    out = subprocess.run([sys.argv[2], "--dump"], capture_output=True, text=True, check=True).stdout
    ck, cr = {}, {}
    for line in out.splitlines():
        f = line.split()
        if f[0] == "record":
            cr[int(f[1])] = (f[2], (int(f[3]), int(f[4])))
        elif f[0] == "kind":
            ck[int(f[1])] = sorted(int(x) for x in f[2:])
    bad = 0
    if kinds != ck:
        print("kinds differ:\n spec %s\n code %s" % (kinds, ck))
        bad = 1
    if records != cr:
        print("records differ:\n spec %s\n code %s" % (records, cr))
        bad = 1
    print("wire_table: %s (%d kinds, %d records)" % ("ok" if not bad else "MISMATCH", len(kinds), len(records)))
    return bad


if __name__ == "__main__":
    sys.exit(main())
