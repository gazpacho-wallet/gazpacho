# What the generated mutants of the journal and the lobby show

Status: analysis note and tests (SAFE lane). It changes no mutant list, no
runner and no gate; the options for the nightly at the end are proposals.

The nightly deep checks (`.github/workflows/deep-checks.yml`, run 51060939108
on `main` at 89e2fb8c) end red every night on two tools whose mutants are
generated from the code rather than listed by hand: the journal (518
survivors of 1922) and the lobby (about 105 survivors in each of its six
shards). Nobody had read them, and a nightly that is always red hides real
news. This note says what they are, classifies them, and names the gaps the
tests of this change close.

## 1. How the mutants are made

| | journal | lobby |
|---|---|---|
| tool | `tests/journal/mutate.py` | `tools/lobby-mutate.py` |
| code mutated | `ports/storage/journal.c` (1943 lines) | `core/lobby/{act,fit,host,member,wire}.c` (3327 lines) |
| lines | every line outside comments and `#` lines | the same |
| operators | `==`/`!=`, `<`/`<=`, `>`/`>=` both ways, `&&`/`\|\|`, ` + `/` - `, `++`/`--`, `if (!` to `if (`, `return 0;`/`return 1;`, every integer constant plus one (octal kept octal), and a statement replaced by `;` (any line ending in `;` that does not start a declaration, a `return`, an `if`, a loop, ...) | `==`/`!=`, `<`/`<=`, `>`/`>=`, `&&`/`\|\|`, `return 0;`/`return 1;`, every `!` dropped, every integer constant plus one (not on lines holding a string or an array declarator), and the deletion of a one-line statement that saves, sends, sets a field, writes a record field or returns early; plus 85 named mutants (`NAMED`) |
| mutants | 1922, one shard (`whole`) | 3417, six shards of 569 or 570 (round robin over the tool's own order) |
| build | the mutant's `journal.o` linked into the eight programs below, `-O1`; each survivor rebuilt with ASan, UBSan and leak checks | the mutated file, strict C11 syntax check, then `-O1` with ASan and UBSan (and `-O2` for the simulator) |
| tests run | test_journal, _edges, _restore, _review, _review_b, crosscheck.py (2000 journals), test_journal_fuzz (20000), test_journal_crash; survivors again under the sanitizers | test_lobby_vectors, _v2, _d2, test_lobby, test_lobby_hostile (20000), lobby_model.py (20000), fuzz_lobby (20000), fuzz_lobby_seq (1500), test_lobby_sim_fast x3 |
| a kill | the first test that fails or times out | the same |

Neither tool reads any triage: every survivor is reported, every night.

### Results

| | mutants | killed | survived | do not build | time |
|---|---|---|---|---|---|
| journal, nightly (4 CPUs) | 1922 | 1376 | 518 | 28 | 63 min |
| journal, this server (1 CPU, `--jobs 1`) | stopped after about 920 of 1922 (see below) | | | | 157 min |
| lobby shard 0, nightly (4 CPUs) | 570 | 461 | 105 | 4 | 14 min |
| lobby shard 0, this server (1 CPU, `--jobs 1`) | 570 | 461 | 105 | 4 | 138 min |

The reproduction ran `tools/deep-checks.py mutate SRC TOOL SHARD OF OUT
--jobs 1` as the nightly does (its own Release build with
`GZ_MUTATION_BUILD=ON`), with the same code: nothing in `journal.c`,
`core/lobby`, their tests or the two tools changed between 89e2fb8c and the
reproduced commit. The lobby's reproduction gave the nightly's result exactly:
the same 105 survivors, the same 4 that do not build, the same first kills
by test. The journal's was stopped part way: on this server's one CPU its
plain stage had reached about 920 of the 1922 mutants after 157 minutes (26
of them the full build the tool needs), and the sanitizer stage that follows
(546 survivors, each through seven programs under ASan, the crash sweeps
among them) would have taken many hours more. It confirmed the tool, its
operators, the 1922 mutants in the order the nightly numbers them, the build
and the unmutated baseline; the counts in the table are the nightly's
(decision D-mutgen-5).

Where the journal's kills come from: test_journal 849, test_journal_edges 203,
test_journal_restore 200, test_journal_review 79, the sanitizer stage 28,
test_journal_review_b 11, crosscheck 3, test_journal_crash 2, the fuzzer 1.
The lobby's (shard 0): test_lobby_v2 247, test_lobby 107, test_lobby_vectors
65, test_lobby_d2 34, test_lobby_hostile 6, fuzz_lobby 2; the model, the
sequence fuzzer and the simulator killed nothing that the unit tests had not
killed first.

## 2. Classification

Line numbers here are those of the nightly's commit, 89e2fb8c (main has
since moved some of journal.c's lines down).

Every survivor of the smaller set, lobby shard 0 (105), was read; for the
journal a random sample of 72 of its 518:
`random.Random(20261223).sample(survivors, 72)` over the nightly's
`survivors.txt` lines in their order. Each mutated line was read with its
callers, its tests and the spec, and put in one class:

- **A**: equivalent or unobservable (the same behaviour, a compile-time
  check, a flag only tested for truth, dead state, a check made redundant
  by another named check, a path no input can reach);
- **B**: a real test gap: behaviour changes and no test the runner runs sees
  it;
- **C**: a real bug in the code as it is.

Every survivor's class, its subtype or risk, the reason and a test sketch
are in `docs/notes/generated-mutants/lobby-shard0.tsv` and
`docs/notes/generated-mutants/journal-sample.tsv` (a record of this reading;
no tool reads them).

**Class C: none.** No survivor exposed a bug in the code as it is, also
after the stricter second reading below. Descriptor 0 was run, not only
read (D-mutgen-10): the journal was started on the POSIX table with
standard input closed, once with the folder's lock handed descriptor 0 and
once with the new journal's temporary file handed 0; both starts succeed,
leak nothing and leave no temporary file. Every descriptor test in
journal.c is `< 0` or `>= 0`. Mutant 1223 (`fd < 1`) fails the second start
with ERR_IO, leaks descriptor 0 and leaves the temporary file: a test gap
(B), not a product bug. One latent inconsistency is recorded for the
register (D-mutgen-4, D-mutgen-12): the clear format's restored-start
guard cap (`journal.c:1240`, `GZ_GUARD_MIN_LEN + 8 * 65535 + 8`) leaves out
format 2's four bytes of `payout_high`, so a format-2 guard file with 65535
epochs would be ignored; the node never writes more than `NP_GUARD_MAX`
epochs, so no start can meet it. The second reading also noted two restore
checks the lobby does not make, as hardening rather than bugs, since the
code as it is handles both deterministically (D-mutgen-13): restore takes
two seats with the same `join_seq` (host.c:399), and a member's restore
takes a design-2 ready with no payout index record (member.c:752).

After the second reading (D-mutgen-9, below):

| | A | B | C | total |
|---|---|---|---|---|
| lobby shard 0, act.c | 17 | 3 | 0 | 20 |
| lobby shard 0, fit.c | 0 | 2 | 0 | 2 |
| lobby shard 0, host.c | 16 | 28 | 0 | 44 |
| lobby shard 0, member.c | 19 | 16 | 0 | 35 |
| lobby shard 0, wire.c | 0 | 4 | 0 | 4 |
| **lobby shard 0** | **52** | **53** | **0** | **105** |
| **journal sample** (journal.c) | **26** | **46** | **0** | **72** |

The first reading had lobby 74 A / 31 B and journal 40 A / 32 B.

By area of journal.c (A / B): SHA-256 and helpers 3 / 0; frame and codec
5 / 10; parse and scan 1 / 5; the POSIX table 5 / 5; open and guard 6 / 16;
save and flush 3 / 5; reader, import and restore 3 / 5. Of the 46 B, 26 are in
code that only the sealed format runs.

Two of these were first read as A and the new tests killed them, so they are
counted B: 1164 (line 1151, `offset > kept_end && ...`), where a journal
rolled back past its anchor makes the start rule read past the kept data
(the sanitizer stage sees it; "redundant behind the mark candidate check" was
wrong, since the length it is given then wraps), and 0713 (line 511, `return
-2`), where the batch parser breaks its documented -1 (its callers only test
for a negative value).

Scaled to all 518 journal survivors the sample says about 190 A and 330 B
(the B share is 64 %, with a 95 % interval of roughly 52 to 74 %; the first
reading said 44 %).

The sample and the tables can be checked without the nightly's artifacts,
which expire: `docs/notes/generated-mutants/journal-survivors.txt` and
`lobby-shard0-survivors.txt` are the nightly's `survivors.txt` files (run
51060939108). SHA-256 of each artifact's `survivors.txt`:

| artifact | SHA-256 |
|---|---|
| deep-mutation-journal-0 | `e9f2c6b8d2c8ff60994d859d70411c35eb9f43667c9b91de2c2d3f8139145e2c` |
| deep-mutation-lobby-0 | `e81efb5ff76a916f2783931c85ff850be92e042c262edf773a8c2888b0bf539e` |
| deep-mutation-lobby-1 | `94cc4e2cee66fa961e1defbbb17e09bf0b684e4b216d2ef4bc6d75150bc91596` |
| deep-mutation-lobby-2 | `b81b63caee7c61936d17df2ee72760193a3138c38558ef5a7bafbbe169538703` |
| deep-mutation-lobby-3 | `716ea4f5a755379f6dde774c18aec7973e903bd3db3982a2fc7b73315bd9ac67` |
| deep-mutation-lobby-4 | `e51ccccd3f61fb3db305ff840b2519c909dedc8cafac0cc169e81c4724a42c22` |
| deep-mutation-lobby-5 | `de894023e888590b6b17ae1348934cf147c8470f7bfb4a0b97f397ec5166b3a7` |

### Class A read again, under a stricter rule (D-mutgen-9)

Both reviews re-judged 15 A rows each and found three wrong: 0696 (the
batch parser's documented -1), 1263 (the guard read's bound) and 1223
(descriptor 0). Each had been judged on the happy path only. So every A row
of both tables was read again with this rule: a mutant is A only if it
behaves the same under error injection (any port, OS call or allocation
failing), resource limits (memory and address space, full tables, counts
at their bounds), unusual but valid descriptors (0, 1, 2), hostile peers
and damaged storage, every documented return value, the bytes saved or
sent, the product's own POSIX table (the journal's runner uses only the
in-memory file system), and every platform built today. A difference that
only a test outside the runner sees is B. What stays A: compile-time
checks that still hold, array parameter sizes, a record field number t to
t + 1 where the decoder indexes by t / 2 (checked per row against the
decoder), a flag 1 to 2 that every reader (encoders included) tests only
for truth, write-only state (checked by grep), and checks made redundant
by another named check that also holds under errors.

Result: **36 of the 114 A rows move to B, none to C**: 22 of the lobby's 74
(among them the five that only the node's tests see, D-mutgen-3, and
host.c:694, whose saved seat record differs) and 14 of the journal's 40
(among them the three the reviews found, five in the POSIX table, and
three broken documented returns). Two journal rows stay A as
platform-conditional (0913, 0914: macOS branches, not built; they come back
if macOS is). Each moved row keeps its first reason in the table, beside the
new one. With one A call in eight wrong at the first reading and one in
three at the second's rule, the A tables must not seed equivalence marks
(option (b) below) without a further reading of each mark.

### What the A class is made of

Most A survivors are a handful of shapes the operators produce again and
again, and that no test can kill:

- a record field number plus one (`FLD(10)` to `FLD(11)`, `gz_lf_fixed(&f, 7,
  ...)`): the lobby's records index fields by `t / 2`, so an even field and
  the odd number after it name the same slot (16 of the lobby's 52);
- a flag set to 2 instead of 1 where every reader tests it for truth (8);
- `_Static_assert` conditions that still hold (5);
- a constant one byte too long that writes into the next member of the same
  struct, which is set right after (5);
- array parameter sizes (`p[64]` to `p[65]`) and `sizeof x / sizeof x[1]`;
- the POSIX table's macOS branches (platform-conditional: not built on
  Linux) and the table's few lines that stay equivalent under errors;
- checks made redundant by another one, which the note's tables name by line.

The five lobby survivors that only `tests/node/test_node_lobby.c` sees
(`host.c:355, 362, 372, 373, 380`) were counted A at the first reading; by
the definition of B they are B (D-mutgen-3, resolved).

### The two structural findings

1. **The journal's runner never opened a sealed journal.** The product
   opens its journal sealed (`program/store_journal.c` calls
   `gz_journal_open_sealed`, `gz_journal_import_sealed` and
   `gz_journal_mark_restored_sealed`), but none of the eight programs
   `tests/journal/mutate.py` runs uses a seal table: the sealed scan, frames,
   anchors, guard file, start rule and restore marker were invisible to it.
   That one hole is about a third of the journal's survivors (24 of the 72),
   among them the worst: a mark search that never matches (a corrupted middle
   judged a torn tail and cut, durable batches dropped), anchored batches
   confirmed without their anchor, the newest guard record not reaching the
   start rule. `fuzz_journal_sealed` and the program's store tests do open
   sealed journals, but the runner does not run them. The runner also skips
   `test_journal_sha`, `test_journal_alloc`, `fuzz_journal_model`,
   `fuzz_journal_open` and `journal_tool`.
2. **The production ports were never set in the lobby's tests.** The node
   gives every member a `factory_pub` port (K1 stage 3) and an item cap
   (`max_tree_nodes`, M2); no lobby test set either, so the two lines that
   use them (`member.c:211`, `member.c:482`) could be inverted unseen. One of
   those inversions accepts terms with a forged host signature whenever a
   cap is set.

### Every B survivor

Risk: 5, member money or a seat or signature for the wrong thing; 4, the
journal's integrity or a restore that takes damaged storage; 3, a wrong state
or message a peer sees; 2, liveness; 1, cosmetic.

Lobby shard 0:

| place | risk | what the mutant does that no test sees | killed by this change (measured) |
|---|---|---|---|
| member.c:211 | 5 | factory_pub inverted: a failing port goes on with no factory key bound into the ready, a working one gives "no key" | yes |
| member.c:482 | 5 | with an item cap set, terms that fail their checks (a forged host signature) are accepted, and good terms skip the cap | yes |
| host.c:1060 | 5 | restore of a seat: a payout script taken in a lobby that is not design 2, and in a design-2 lobby a short field 22 copied as 34 bytes | yes (the first) |
| member.c:1108 | 4 | a Retry or Failed after Active, in a lobby that has not ended, is taken: Open saved after Active | yes |
| host.c:1002 | 4 | restore takes a lobby_opened with one of its two signatures missing or of the wrong size, then copies from NULL | yes |
| host.c:1021 | 4 | restore takes a seat without min_members or ready_version, or with one of the wrong size | yes |
| host.c:1076 | 4 | restore takes a start_sent that starts nobody: Signing with no member chosen | yes |
| act.c:354 | 3 | a lobby_ended whose cancel is 385 to 389 bytes reads as valid with scope, state and reason unset | |
| act.c:75 | 3 | an unknown even field 22 is taken in every record type but the seat | |
| host.c:399 | 4 | restore takes two seats with the same join_seq (damaged storage): tied seats reach signing in another order than the start list | |
| host.c:1259 | 4 | a seat save that does not fit is skipped and round_result still returns OK: a seat changed in memory, never saved | |
| member.c:752 | 4 | a restored design-2 ready without a payout record (or the reverse): a reason-130 status retires the index or leaves instead of being ignored | |
| host.c:329 | 4 | a ready check at a full table (32 seats) writes one seat past the array, into the connections (memory safety) | |
| host.c:355 | 3 | a paused lobby at its deadline ends Failed (reason 3), not Cancelled (reason 2); only a node test sees it | |
| host.c:362 | 3 | a funds-blocked lobby outlives its deadline and can start a check late; only a node test sees it | |
| host.c:457 | 3 | with the skip table full, a different blamed member sits out the next check | |
| host.c:694 | 3 | a joined seat saved with min_members 1 (the journal's bytes differ; the host's view shows 1) | |
| host.c:454 | 3 | only the first member blamed for a failed attempt sits out the next check | |
| host.c:848 | 3 | after a Retry the budget timer is ignored in Open: the lobby outlives its budget | |
| host.c:944 | 3 | after a failed open and a re-open the host's own participant has a non-zero payout script | |
| member.c:704, 1023, 1187, 1248 | 3 | never_joined wrong after a cancel, a restore, a watch drop, a tighten: the node reports the wrong slot_closed state | |
| member.c:760 | 3 | the evidence of a third duplicate claim carries stack bytes, not the retired index | |
| member.c:1126 | 3 | a Retry that leaves Funding with the gate closed does not unready the seat | |
| fit.c:89 | 2 | the host's own item cap (M2) is not applied | |
| fit.c:106 | 2 | an 8-level shape leaves no shape: every round refused | |
| member.c:121 | 2 | the 255-send counter wraps | |
| member.c:766 | 2 | the unready after a retirement says reason 1, not 2 | |
| member.c:856 | 2 | a JOIN or READY sent by the host is ignored, not refused | |
| host.c:396 | 2 | a host whose port refused at restore never hands the saved round over | |
| host.c:487 | 2 | a port that refuses only the host binding: starts sent, no round begins | |
| host.c:674 | 4 | at 32 seats the join's count reads one seat past the table (memory safety) | |
| host.c:302 | 2 | after the sign port refuses a ready_check, the next event that is not a seat event retries it and can send one | |
| host.c:372, 373 | 2 | start_due wrong for Open and for paused lobbies; only node tests see it | |
| host.c:380 | 2 | pause_changed always refuses and never re-runs the start rule; only a node test sees it | |
| host.c:437 | 2 | a spent budget's timer carries 1 ms, not 0: queued events run before the lobby ends | |
| host.c:553, 556 | 2 | with the hello table full and a tie on time, another key is evicted | |
| host.c:1271 | 2 | an extra deadline timer after the deadline can retry a refused check | |
| member.c:810 | 2 | payout_wait never clears: an unrelated retry timer re-sends the ready after a refusal | |
| member.c:1258, 1265 | 2 | the idle-lock freeze moves the gate without its hooks: a later locked notice is lost | |
| host.c:1265 | 2 | after a Retry and an end, every member is shown NOT_CHOSEN | |
| wire.c:74, 75 | 1 | a 1-byte outer or current is refused at decode, not as bad terms | |
| wire.c:145 | 1 | an offer without its outer decodes (and fails the terms checks) | |
| wire.c:160 | 1 | an unsigned message decodes with signed_len 0: the public gz_lobby_msg_hash hashes no records | |
| act.c:395 | 1 | gz_lobby_choose returns -2, not its documented -1 (the tree's callers test only the sign) | |
| host.c:473 | 1 | check_open stays set after the window: a late ready shows as answered in the host's view | |
| host.c:940 | 1 | a refused open leaves the terms filled with 0x01, against lobby.h's "as init left it" | |

Journal sample (the mutant's number in the tool's order, then the line):

| mutant, line | risk | what the mutant does that no test sees | killed by this change (measured) |
|---|---|---|---|
| 0424, 280 | 5 | sealed: the mark search never matches: a corrupted middle is cut as a torn tail | yes |
| 0493, 365 | 5 | sealed: marks carry a garbage value: the next open cuts at the first mark | yes |
| 1154, 1131 | 5 | sealed: the newest guard record is dropped from the scan: the start rule cannot see a rollback by its counter | yes |
| 1258, 1231 | 5 | sealed: the guard file is not loaded on a restored start: the node loses the stale-backup evidence | yes |
| 1671, 1627 | 5 | sealed: a batch's anchored flag is not set: anchored batches confirmed without their anchor | yes |
| 1702, 1672 | 5 | sealed: the anchor is never called | yes |
| 1281, 1249 | 4 | clear restored start: any guard.gzg handed to the node without its length, chain or check | yes |
| 0649, 481 | 4 | start_sent dropped from the anchored types | yes |
| 0343, 245 / 0352, 0353, 0355, 247 / 0367, 255 | 4 | sealed frames refused or misread: every sealed journal unreadable | yes |
| 0441, 292 / 0500, 0501, 376 | 4 | sealed batch sizes wrong: every sealed save fails | yes |
| 1468, 1400 | 4 | the sealed open skips its scan | yes |
| 1488, 1426 | 4 | the start rule's has_sync_mark left unset | yes |
| 1592, 1550 / 1704, 1673 | 4 | a sealed guard write or anchor that succeeded read as failed | yes |
| 1873, 1874, 1892 / 1900, 1926 | 4 | sealed mark_restored and import: the restore marker never written, or the call always fails | yes |
| 0712, 511 | 3 | the record-length bound of the batch parser gone: a forged batch reads past its payload | yes (sanitizer stage) |
| 0713, 511 | 1 | the batch parser returns -2, not its documented -1 | yes |
| 1161, 1151 | 3 | sealed: a mark that ends exactly at the kept end is not found: a normal restart refused | yes |
| 1164, 1151 | 3 | sealed: a journal rolled back past its anchor makes the start rule read past the kept data | yes (sanitizer stage) |
| 1311, 1276 | 3 | sealed settle reads 40 bytes before the guard buffer | yes (sanitizer stage) |
| 1339, 1292 | 3 | a guard file of no epochs is judged damaged and never replaced | |
| 1847, 1844 | 3 | an I/O error on the journal's lock in an import reported as LOCKED | |
| 1816, 1797 | 4 | descriptor 0 for the journal in an import or mark_restored taken as an error, with a stale errno: possibly read as "no journal" (marker base 0; the floor ignores the old journal) | yes |
| 1409, 1347 | 2 | the seal table's size check weakened | yes |
| 1263, 1240 | 2 | clear restored start: the guard read's bound wraps to about 4 GB and is allocated first: under a memory or address-space limit the start fails ERR_NO_MEMORY | yes |
| 1223, 1194 | 2 | descriptor 0 for a new journal's temporary file taken as an error: a new wallet cannot start, descriptor 0 leaked, the temporary file left | yes |
| 0916, 803 | 2 | POSIX table: the random source on descriptor 0 taken as an error: creation fails, descriptor 0 leaked | yes |
| 1032, 1000 | 2 | a one-byte short read counted as an I/O error | |
| 0827, 631 | 2 | the scan also tries a mark one byte early: a crafted clear file reads CORRUPT where it is TORN | |
| 0851, 661 | 2 | POSIX table: a failed fchmod leaks the new descriptor | |
| 0894, 758 | 2 | POSIX table: errno not kept across free: an O_DIRECT refusal may not fall back, and the open fails ERR_IO | |
| 0928, 808 | 2 | POSIX table: a random source at end of file loops for ever | |
| 1267, 1240 | 2 | a guard.gzg one byte over the bound is read, not skipped: a read error there fails the restored start | |
| 1313, 1276 | 2 | sealed: a guard file equal to the record is rewritten: a failed write fails the open | |
| 0696, 504 | 1 | the batch parser returns -2, not its documented -1, for a payload shorter than its count | yes |
| 1730, 1702 | 1 | gz_journal_failed returns 2, not its documented 1 | yes |
| 0918, 803 | 1 | POSIX table: the random source returns -2, not the table's documented -1 | |
| 1496, 1438 | 1 | sealed restored start of a journal with no incarnation: the new incarnation is 2, not 1 | |

## 3. The tests of this change

Ranked by risk to member money and to the journal's integrity, the fifteen
worst gaps above have a test, each asserting an outcome, most of them with an
adversary's move:

- `tests/journal/test_journal_edges.c`, a test seal table (no cryptography:
  the clear format's check under a fixed salt over a XORed payload, a mark
  file, a guard file and the storage 6.3 start rule in memory), so the
  journal's own runner opens sealed journals:
  - `test_sealed_round_trip`: what is kept comes back as saved across a
    reopen; one anchor for an anchored group, naming the mark that ends the
    file; the guard record reaches the guard file and the next start rule;
    no clear payload in the file; the table's size check;
  - `test_sealed_damage`: a flipped byte before the last mark is corruption,
    refused with the file untouched; a torn tail is cut; the journal put back
    from a copy older than its anchor is refused BEHIND, and so is a copy
    older than the guard file (BEHIND is the verdict of the test's own start
    rule: the test shows that journal.c gives the rule the right view and
    acts on its verdict, not that `gz_sc_check_start` is right);
  - `test_sealed_restore`: mark_restored and import write the sealed marker
    only after the journals are read (a refused import leaves it), the start
    is a restore, the node gets the guard file (not one for another chain),
    and the restore's first anchored batch ends it;
  - `test_anchored_table`: exactly the anchored types, and their neighbours
    not;
  - `test_restored_guard_file`: a clear restored start hands the node
    guard.gzg only when it is whole, checked and of this chain;
  - `test_forged_record_length`: a batch whose first record claims more bytes
    than the payload holds is refused without a read past it, and a payload
    shorter than its record count gives the documented -1;
  - `test_descriptor_zero` (the in-memory file system's new `fd0_path`):
    each of the journal's files in turn is handed descriptor 0 (the lock,
    the journal, the creation's temporary file, the guard file and its
    temporary file, the restore marker and its temporary file); the journal
    is created, takes batches with guard records, opens again with what was
    confirmed, is marked restored and starts as a restore with its guard
    file; then an open that fails after it got 0. Every time nothing stays
    open, nothing is closed twice and no temporary file is left;
  - `test_descriptor_zero_posix`: the same through the POSIX table on a real
    folder; the process gives up descriptor 0 just before the n-th call
    that makes a descriptor, for every n (25 runs), under a umask that
    leaves the files' 0600 to the table's own fchmod;
  - `test_restored_guard_memory`: a clear restored start succeeds and hands
    the node its guard file with the address space held to what the
    process has plus 64 MiB (Linux), whatever the machine's memory
    (D-mutgen-11);
  - `test_runner_refusal` now asserts `gz_journal_failed` returns its
    documented 1.
- `tests/lobby/test_lobby.c`:
  - `test_member_production_ports`: a failing factory_pub port lets no ready
    leave; a working one binds exactly its key; the item cap refuses terms
    past it, and with it set a hostile host's forged terms are refused;
  - in `test_host_restart`: lobby_opened without either signature or with one
    of the wrong size, a seat without min_members or ready_version or with
    one of the wrong size, a payout script in a lobby that is not design 2:
    all refused as damaged storage;
  - a start_sent that starts nobody is refused;
  - a Retry or Failed after Active, in a lobby that has not ended, is
    refused and saves nothing.

### What they kill

Every survivor of the nightly was run again through the tools' own build and
test code (`tests/journal/mutate.py`'s plain and sanitizer stages,
`tools/lobby-mutate.py`'s sanitizer build), with only the two test programs
this change edits: every survivor had already passed every other test.

| | survivors | killed by the new tests | still surviving |
|---|---|---|---|
| journal (all 518) | 518 | 160 (150 by the plain build, 10 only under the sanitizers) | 358 |
| lobby, all six shards | 644 | 14 | 630 |
| **total** | **1162** | **174** | **988** |

The journal's plain-build kills were measured again at this branch's head
(each survivor applied to the current journal.c, built with the runner's
flags and run against `test_journal_edges`; one, 1884, no longer applies:
its line changed on main). 150 are killed, against 113 before the second
round of tests; the 37 new kills are the 35 descriptor-0, memory-bound and
documented-return survivors the second round aimed at (0696, 0845, 0848,
0857, 0858, 0916, 0917, 0978, 0980, 1001, 1002, 1037, 1038, 1222, 1223, 1263,
1431, 1433, 1439, 1440, 1555 to 1558, 1730, 1816, 1817, 1824 to 1827, 1917 to
1920), each checked to survive the first round's tests, and two descriptor
leaks the POSIX test sees (0860, 0931: a deleted `close`). The 10
sanitizer-only kills are the first measurement's and were not run again.
The killed ids are listed in `docs/notes/generated-mutants/journal-kills.txt`.

In the journal sample, the new tests kill 35 of its 46 B (32 in the plain
build, and 0712, 1164 and 1311 under the sanitizers) and none of its 26 A. The kills sit where the sealed format lives: frames and codec (lines 200
to 400: 35), open, guard and start rule (1100 to 1500: 57), save, flush,
import and restore (1500 to 1943: 20), the anchored table and the parser
(400 to 600: 6), the sealed scan's entry and its helpers (800 to 1000: 5).
The lobby's are few because each targeted line had few survivors: all seven
of the lobby's targeted gaps in shard 0 (host.c:1002, 1021, 1060, 1076;
member.c:211, 482, 1108), and seven more in the other shards (the other
column of host.c:1002, host.c:1022, host.c:1076's constant, member.c:211's
constant, both mutants of member.c:212 that drop the derived factory key,
and member.c:894, which drops the configured item cap).

Still open from the lists above (no test here): the lobby's B of risk 3 and
below (never_joined after a cancel, restore, watch drop or tighten; a full
table of 32 seats; the second blamed member; the budget after a Retry; the
host's payout script after a re-open; lobby_ended's cancel size; an unknown
field 22; the B rows the second reading added, among them the two that
read or write one seat past a full table, host.c:329 and 674, now rated 4:
a full-table test under the sanitizers is the next to write), and in the
journal sample 1032 (short reads), 1339 (a guard file of no epochs), 1847
(the lock's I/O error) and eight of the rows the second reading moved:
0827, 0851, 0894, 0918, 0928, 1267, 1313 and 1496.

## 4. For the nightly: options (D-mutgen-1, with the key of D-mutgen-8; a proposal; no gate changes here)

Today every generated survivor is red every night, so the nightly is always
red and says nothing.

- **(a) A baseline of known survivors per file, with a ratchet.** Each tool's
  survivors are compared with a committed file of known ones, keyed by
  content (the key below), not by line number or the tool's running number,
  which move with every edit. A survivor not in the baseline fails, on a
  changed line or an old one (an old line's mutant that starts to survive
  means a test was weakened or removed); a file's count may only go down,
  and a baselined mutant that is now killed leaves the file in the same
  change. *Lets slip:* every survivor already in the baseline, the real gaps
  among them, until someone works them off; and what the key section below
  lists.
- **(b) Equivalence marks with reasons**, as the hand-written lists have
  (`# equivalent NAME: why`): per mutant, keyed as in (a), and a few pattern
  marks for shapes no test can kill (a lobby record field number t to t + 1
  for even t, `_Static_assert` lines, array parameter sizes, a flag 1 to 2
  only tested for truth), each checked by the tool so a mark that no longer
  matches fails. *Lets slip:* a real survivor that matches a pattern too
  wide; alone, it leaves every real gap red, so the nightly stays red.
- **(c) A kill-rate floor per file** (journal.c 72 %, host.c 81 %, ...).
  *Lets slip:* a new real survivor in a file with slack, or offset by an
  unrelated new kill; it says how many, never which.
- **(d) Only survivors on changed lines fail.** *Lets slip:* every old
  survivor for ever and, worse, an old line's mutant that starts to survive
  because a test was weakened, the regression mutation testing exists to
  catch.

**Recommended: (a) with (b), keyed as below.** The baseline turns the
nightly green without hiding anything: it is the list of open gaps, per
file, in the tree, and can only shrink; a survivor whose key is not in the
baseline is red, and because every mutant's key is unique, a weakened test
that lets a killed mutant survive is red too (the first proposal's key
could not promise this, see below); the marks keep the baseline down to
real gaps, each of which can carry an owner. As a
separate change (a runner change, reviewed as CI): the journal's runner should
also run the journal tests it skips (journal_sha, journal_alloc, the model and
open fuzzers, journal_tool) and a sealed test beside this one
(fuzz_journal_sealed), and the lobby's runner the node's lobby tests or their
equivalent.

### The key (D-mutgen-8, [OPTIONS])

The first proposal keyed a mutant by its file, function, the line's text
before and after the change, and the operator. That key is not unique: over
the nightly's 1922 journal mutants 32 such keys are shared by 76 mutants,
and 16 of them pair a surviving mutant with a killed twin (`frame_open`'s
`return 1;` mutant at line 256 survives, the same at 272 is killed;
`settle_guard`'s `if (fr < 0) return GZ_JOURNAL_ERR_IO;` at 1275 and 1296;
`load_file_guard`'s `free(buf);` at 1245 and 1256). A change that weakened
the test killing the twin would add a survivor whose key is already in the
baseline, and the night would stay green. In the lobby 25 keys are shared
by 65 mutants.

The key proposed instead, for every generated mutant:

    file | function | context | operator | ordinal | occurrence

- *file*: the mutated file's path in the repository;
- *function*: the enclosing function's name (empty at file scope);
- *context*: a hash (SHA-256, 16 hex digits) of the mutated line and the two
  code lines before and after it, as the generator counts code lines (no
  comment, blank or `#` line), white space collapsed;
- *operator*: the generator's operator (the journal's substitution,
  "const+1" or "delete"; the lobby's own label without its column) and a
  hash of the mutated line's text, white space collapsed;
- *ordinal*: which match of that operator on the line (0, 1, ...);
- *occurrence*: the n-th mutant, in file order, with the same five fields
  before it (almost always 0).

The lobby's named mutants are keyed by file, "named" and their label.
`docs/notes/generated-mutants/mutant-key.py` computes the key over
everything the two generators make (it reads their code, runs no test).
Result, at the nightly's commit 89e2fb8c:

| | mutants | first key: shared keys (mutants) | new key without occurrence | new key |
|---|---|---|---|---|
| journal | 1922 | 32 (76), 16 pairing a survivor with a killed twin | 4 (8) | **0 collisions**, 1922 distinct |
| lobby | 3417 | 25 (65) | 0 (0) | **0 collisions**, 3417 distinct |

At this branch's head (journal.c has 1943 mutants on main) the counts are
the same: 0 collisions. The four shared journal keys without the occurrence
index are identical five-line stretches in one function; the index tells
them apart, so the baseline is a set of unique keys and is compared as a
set.

Rules that go with the key:

- the ratchet is checked by CI, not trusted: the baseline file is compared
  with the base branch's, and any added key fails unless the same change
  adds an equivalence mark with a reason for it (SAFE review);
- renaming or splitting a file or a function is a change of its own, with a
  committed map from old keys to new ones, never a regenerated baseline,
  and its total may not rise;
- timeouts and build errors are reported apart from kills, and a rise in
  timeout kills fails (a slower test must not turn survivors into kills);
- the fuzzers' seeds are fixed in the runners, so a baselined mutant does
  not flap.

What the rule would still let slip:

- every survivor already in the baseline, the real gaps among them, until
  worked off (the baseline is their list);
- re-keying: an edit within two code lines of a baselined survivor changes
  its key. It comes back red (noise), and whoever re-keys the entry must
  check it is the same mutant; that is where a new real gap could be traded
  for an old one (the edit-churn swap). The base-branch comparison and the
  reason per changed entry make this visible, not impossible;
- the occurrence index shifts when an identical stretch earlier in the same
  function is added or removed, so a killed twin can take a baselined
  twin's index. Only four stretches in journal.c have twins today, and such
  a change edits that function, so the shift is in its diff;
- mutants the generators never make (operators they lack), and gaps only
  tests outside the runner see (runner scope);
- a pattern equivalence mark that is too wide (option (b)).

Options for the key: (i) the first proposal's (not unique: rejected);
(ii) (i) with the occurrence index alone (unique, but every edit above a
twin renumbers it); (iii) the key above (context, operator, ordinal and
occurrence). Recommended: (iii). Revisit: with D-mutgen-1, when the
coordinator picks the nightly's rule.
