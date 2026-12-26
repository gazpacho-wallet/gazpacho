# A signing-site check that is complete by construction: what can be proved, where, and at what cost

Status: a design note for the owner, 2026-12-26 (job axsplit). Not a specification and not built. It follows the coordinator's decision D-chat-42: stop iterating on a complete scanner, land what two review rounds agreed on (the pull request this note ships with), and decide the rest from a written comparison.

The record of the attempt is draft pull request [#422](https://github.com/gazpacho-wallet/gazpacho/pull/422), "Signing-site register: close the scanner's blind spots" (kept open, unmerged). Its four reviews (rev422a and rev422b on its first head, rev422c and rev422d on its fix round) are the source of section 2.

## 1. The property wanted

> No code path of a product program reaches a signature primitive or a nonce primitive except through a registered, guarded site.

Spelled out:

- **Product program**: every program the build ships or a person runs (the wallet program and its test builds, the tower, the tower client, the wallet and network tools): 21 today.
- **Primitive**: a function that outputs a signature, a partial or adaptor signature, or a signing nonce that commits a key to one (secp256k1-zkp); and, because every product program links them, the signing functions of OpenSSL's libcrypto and of libsodium. A signature can also be made **by hand** from secret-key arithmetic (`s = k + e·d`), with no primitive at all.
- **Registered site**: a row of `spec/safety-rule.md` 3b.1 (27 today), with its family in the register of automatic spends where it signs one (3b, 3b.2).
- **Guarded**: the content checks of 3b.2 stand before the signature, and the family's admit where it has one.

Three things are **not** this property, and no check of call paths gives them: *what* is signed (the right message with the right key: the content checks and their tests), *how often* (a loop, a retry), and *nonce reuse* (a secret nonce copied and used twice calls no primitive). They are listed in section 5 as limits of every option.

## 2. Every way past a checker that the reviews found

Numbered, with the mechanism of each. "Scan" is a source scan (main's scan by name, or #422's scan by reach, check 9); "link check" is #422's check of the linked objects (check 10). The six kinds the second-opinion audit of #382 found against main's scan come first; then the two review rounds of #422. Probe names in brackets are the reviewers'.

**A. The name is not where the scan looks**

1. **A second call inside a registered function** (audit P1). A per-function yes/no scan sees no change. Needs a count.
2. **A library function that is not on the list** (audit P2; `ECDSA_do_sign`, `EVP_PKEY_sign` [a R16, b M-3]; libgcrypt's `gcry_pk_sign` [d N18b]). A list of names is silent about every name not on it.
3. **A helper in another file** (audit P5): a new caller of a registered signing function, in a file that names no primitive.
4. **A folder the scan skips by name** (audit P6: `vectors`; [a R9, R9c, R22, R23]: a folder whose name starts with `build`, `_deps`, a dot folder, another file extension; [a R21] a new folder with a test-like name).
5. **A header in an exempt folder**, included by a product file (`static inline` in `signer/tests/` [a R8]); a header the walk does not read, or a generated header in the build tree [a R9b]; a `.def` fragment `#include`d [a R10, b H-4].
6. **A test-folder object linked into a product program** (audit P7; [b H-1, a R20]): the scan's exemption of test folders is true only if nothing from them is linked.

**B. The spelling is not what the scan reads**

7. **Maximal munch**: `n-->f(...)` is `n-- > f(...)` to the compiler; a scanner that takes `->` first reads `f` as a member name [b H-2].
8. **Digraphs**: a function body in `<% %>` [a R13, b H-4]; `%:define` [a R13b, b H-4].
9. **A backslash-newline inside a name** [a R19]; with spaces before the newline, which gcc and clang also splice [d L-4, N11].
10. **Token pasting**: `a##_##b`, a three-part paste [a R12, R12b, b H-4].
11. **A pasting macro of a header the scan does not read**: glibc's `__CONCAT(secp256k, 1_schnorrsig_sign32)` from `sys/cdefs.h`, present in every translation unit [c N2b, N4b, N2s, N3]. No scan of the tree alone can know every macro of every system and third-party header.
12. **A `-D` flag** that defines a macro to the primitive's name: no token of the tree shows it [b H-4, d N12, N13].
13. **A local macro with the name of a registered function**, hiding the real one from the scan [a R17].
14. **A shadowing declaration**: a prototype's parameter named like a registered function makes the scan resolve the call to a harmless local node [d N1, N2].
15. **A split string**: `dlsym(h, "secp256k1_schnorrsig_" "sign32")` [a R4].

**C. The call is not a call of the name**

16. **A function pointer**: the primitive assigned, cast, passed, returned, stored in a table (audit P3; [b H-3]: `ax_call5((void *)prim, ...)`, `(fp = prim)(...)`; [c N6, N7, N10]: a wrapper that returns the address, `memcpy` of a pointer, `_Generic`).
17. **A macro that makes the call** (audit P4).
18. **A new consumer of a signing port.** The signer is reached by design through structs of callbacks (the channel signer's `sign_other`, the round signer's `partial`, the key hooks' `sign`). A new function that calls the member is a new path to a signature and names no signing function [a R2, R2b, b M-4].
19. **A port consumer that names no member**: the port struct copied to an array of pointers and slot 2 called; `offsetof`; a twin struct type of the same layout under other member names [c N5, N5b, N12, d N3, N5]. Type punning defeats any pin by name or by type name.
20. **An alias**: `__attribute__((alias("sign32")))`, `weak`, `ifunc`, `#pragma weak`, `#pragma redefine_extname`, `__attribute__((symver))` [a R6, b H-4, d N10].
21. **An asm label**: `__asm__("gz_sg_partial")` on another name [a R5, R7, b H-4].
22. **Inline assembly**: `call secp256k1_schnorrsig_sign32@PLT` [a R15].
23. **A loop round the one pinned call** [a R11, b M-5]; a loop round a port call in a function outside the closure [d N8]; a loop made by a macro (`#define AX_TWICE for (...)`) [d N9]. A count of tokens is not a count of signatures.

**D. No primitive is involved**

24. **A signature made by hand** from secret-key arithmetic of the library (`secp256k1_ec_seckey_tweak_mul`, `_tweak_add`) [a R24, b M-5], from OpenSSL's `EC_POINT_mul` and `BN_mod_mul` [b M-3], or from arithmetic written out on key bytes (no name at all).
25. **Nonce reuse**: a helper that copies a saved secret nonce [a R14b, b M-5]; by a typed copy (catchable by the type's name) or by a byte copy (not catchable).
26. **The same call on another message** [b M-5]: the path is registered, the content is not.

**E. The object or link level reads something other than what ships**

27. **Quoting on the link line**: CMake writes a dashed program's objects in quotes; a parser that splits on spaces dropped 39 of 40 own objects and still printed PASS [b H-1].
28. **A program reclassified as a test program** by one test-folder object among its own [b H-1, a H-4, R20].
29. **A per-file judgement**: a needed symbol accepted because the source *file* already names it, so anything unreadable passes inside a file that already signs [a H-1].
30. **An archive with no `ar` line of this build**, a response file, an `nm` that prints nothing and exits 0 [b M-6]; an `nm` that leaves out some symbols [c F5].
31. **`-Wl,<object>`**: an object passed to the linker as an option word [d N15]; `-Wl,--no-as-needed,-l:libgcrypt.so.20` [d N18b].
32. **A library known by file name**: an archive of test code built under `_deps/` with the output name `utf8proc`; `vendor/libcurl.a` [c F11, F12, M-1, d N16]; an own object under a third-party build folder [c F13, d item 3].
33. **An archive member replaced behind its `ar` line**, same member count [c F16, d F10].
34. **A named section**: `__attribute__((section("x")))` puts the call's relocation in `.relax`, and a reader that takes relocations only from `.text.*` counts zero [c N2b, N4b, N2s, H-3, d N1, N12].
35. **The recompile is not the shipped object.** #422 compiled each signing object again at `-O0` to get a stable count. Ubuntu's gcc defines `_FORTIFY_SOURCE` only when optimising, so code under `#ifdef _FORTIFY_SOURCE` is in the Release object and not in the count [c N3, H-4, d N13]; the same holds for `__SANITIZE_ADDRESS__`, `__has_feature(...)`, `__FAST_MATH__`, `__OPTIMIZE__`.
36. **A source file made at build time** is judged by where the build folder is [d L-2, N17].
37. **Symbol-table rules applied only to objects that already show signing code** [d L-3].

**F. The checker fails where the code is fine** (not a way past, but what made #422 unmergeable)

38. **The archiver's name**: with `CC=clang-18` CMake picks `llvm-ar-18` and `llvm-ranlib-18`; a parser that knows `ar` and `ranlib` by the end of the name failed in every clang job before reading an object [c H-1, d H-1].
39. **Relocation types differ by compiler**: gcc at `-O0` writes a call of a `static` function as `R_X86_64_PC32` against the section, clang as `R_X86_64_PLT32` against the function; 722 to 740 pinned lines differed, and under gcc a static call cannot be told from an address by the relocation type at all [c H-2, d H-1].
40. **Names of function-local statics differ by compiler** (`ops.0` against `gz_xs_ops.ops`) [d H-1].
41. **Run time**: 55 s and 83 s alone, minutes under `ctest -j` on four cores, in five configurations [d M-4].

**What the pattern says.** Of groups A and B, reading C correctly and counting closes items 1, 7, 8, 9, 16 and 17 and part of 2 and 4, for the names on the list (the pull request this note ships with does that; see 3.1); items 3, 5, 6 and 10 to 15 stay open to any scan of source tokens. The reviews of that pull request added one more of group B's kind, where it is the structure and not the spelling that the scan misreads: **a function whose opening the tokenizer does not recognise** (an old-style definition, a macro or attribute after the parameter list, braces from macros or split over a conditional's arms), whose calls it read as declarations; main's scan of lines, kept beside it as a floor, reports those in the `.c` files and for the names it reads, unless the function before is a registered row (it files a call under the last heading it recognised). The re-checks of that fix found exactly that: **the shadow of a row** (a function neither scan could name, placed after a registered function, passed; for three newly registered functions it failed on main and passed here). Two rules answer it: the number of calls the line scan files under a row must equal the pinned number inside it, and a brace block at file scope that the tokenizer cannot name is refused. What is still past both scans after that (each a `limit-` case of the self-test, each passing on main too): (i) braces that come from macros, or a body split over a conditional's arms, where main's scan does not read: a header or `.inc` file, `wallet/vectors`, a name only the longer list holds, a call on a line that begins with a comment, a name and its `(` on two lines; (ii) the same after a row, when the change also moves the row's own call out of the line scan's sight, so that its count is equal again. And one of group F's kind: a registered function's name followed by `(` in a string or a `//` comment inside a row now fails the check (a false alarm, failing closed). Groups C, D and E are not accidents of one tool: C is undecidable in general for a static reader of C (pointers, punning, assembly), D involves no call, and E shows that each layer added to catch what the layer above cannot read brings its own unread inputs. Two rounds added about 2,400 lines of checker and 2,000 pinned lines, and the second round found as many new ways past as the first. A checker of this kind is never finished; it is a list.

## 3. The candidate levels

For each: what it can prove, what it cannot, per compiler, and what it costs to keep.

### 3.1 Source tokens (what main has; improved by this pull request)

- **How**: read `.c`/`.h` files as C tokens; a signing name followed by `(` in a function body is a call; pin counts; refuse any other use of a signing name.
- **Shows**: for the names on its list, written out in the files it reads, and in functions whose opening it recognises: which functions call them, how many times, and that no address of one is taken. An opening it cannot name is refused where it shows a brace; where it shows none (braces from macros, a body split over a conditional), only main's scan of lines and the per-row count stand, in `.c` files (`spec/safety-rule.md` 3b.1). Closes 1, 7, 8, 9, 16 (for listed names), 17 (a macro that names one), 2 (for the listed library functions), the `vectors` case of 4.
- **Cannot prove**: anything of 3, 5, 6, 10 to 15, 18 to 26. It does not see the preprocessor's output, so it cannot be complete even for names.
- **Per compiler**: identical under gcc and clang (it runs no compiler). No build needed; runs in about two seconds.
- **Cost**: about 500 lines of Python and a 30-line pin file. A new signing call changes one pin line and, for a new function, one table row.

### 3.2 Compiler-assisted, on the preprocessed program

All of these read what the compiler read, so groups A and B vanish (macros, `-D`, pasting, digraphs, system headers, generated code, conditionals as built). None resolves group C's indirect calls, and none sees group D.

- **GCC `-fcallgraph-info`** (GCC 10 and later): writes one `.ci` file per translation unit in VCG form, with a node per function and an edge per direct call; indirect calls appear as edges to an "indirect call" marker without a target. **GCC only**: clang has no such option. It is emitted at the build's own optimisation level, so inlined callees fold into their callers (the edge to the primitive stays, attributed to the caller it was inlined into), which is correct for reach and unstable for per-function pins.
- **GCC dumps** (`-fdump-ipa-cgraph`, `-fdump-rtl-expand`): the same information in an unspecified text form that changes between releases. Not a base for a gate.
- **Clang's AST as JSON** (`clang -Xclang -ast-dump=json -fsyntax-only`): the full tree after preprocessing, with every `CallExpr` and its callee declaration, every `DeclRefExpr` (so an address taken is visible as a reference that is not a callee), casts, and attributes (`alias`, `section`, asm labels). **Clang only**, but it can be run as a checker over a gcc build's `compile_commands.json` for any file clang can parse (the tree builds under both). The JSON form is not a stable interface: it has changed between major versions. Output is large (hundreds of megabytes for the tree; minutes of CI time).
- **A clang plugin** (`-fplugin=`, a `RecursiveASTVisitor`): the same facts, filtered in process, fast. C++ against LLVM's internal API, which is not stable across major versions: the plugin is rebuilt and often edited for each clang release, and CI must pin the clang version it is built for.
- **LLVM IR** (`-emit-llvm`, then a pass or a script over the call instructions): post-preprocessing, per function, direct and indirect calls told apart exactly. Clang only. Stable enough in textual form for counting direct calls.
- **What each can prove**: the *direct* call graph of the code as compiled for one configuration, complete for that configuration: every function from which a primitive is reached by direct calls; every place a primitive's or a signing function's address is taken (clang AST, IR). With the rule "an address of a signing function is never taken except at pinned stores", this is a sound over-approximation for pointers that stay in named ports.
- **What none can prove**: who calls through a port (18, 19: the callee of an indirect call is a run-time value; the best a tool can do is "every indirect call whose function type matches", which pins most of the node); assembly (22); hand-made signatures (24); nonce reuse (25); content (26); and anything in an object not compiled from the tree (prebuilt archives: still needs a link-level rule, group E).
- **Per compiler**: every one of these is one compiler's. A gate that runs in the gcc jobs says nothing about the clang build's `#if` arms and the reverse; the answer is to run the checker once, with one compiler, over each configuration's flags, and to state that the property is proved for the source under those flags, not for each binary.
- **Cost**: clang AST JSON by script: about 500 to 800 lines of Python, re-validated at each clang major version, some minutes of CI. Plugin: less run time, more upkeep (C++, LLVM API). GCC callgraph-info: small script, one compiler, no address-taken facts.

### 3.3 Object and link level

- **How**: read the objects on each product program's link line (`nm`, `readelf`, relocations) and require every reference to a primitive to come from a registered function.
- **Proves, in principle**: what is linked is what is read; build flags, generated code and assembly all end as relocations. This is the only static level that sees group A's items 5, 6, 12 and assembly without a list.
- **Cannot prove**: indirect calls (a port call has no relocation); per-function attribution at the shipped optimisation level (inlining, cloning, section merging), which is why #422 recompiled at `-O0` and thereby checked a different object (35); anything inside a shared library chosen at run time (`dlopen`, 15); groups D and, without a great deal of care, E.
- **Per compiler**: relocation types, section naming and local symbol names differ between gcc and clang (39, 40) and between architectures; classing a call needs the instruction bytes or a disassembler. The link line's form differs by generator (Make, Ninja) and by toolchain (`ar`, `llvm-ar`, response files, `-Wl,` words): items 27 to 33 and 38 are all of this kind.
- **Cost**: #422's attempt was about 1,000 lines for this level alone, 840 pinned lines, a minute and a half per configuration, and it failed in three of five CI configurations on its second round. Of the three static levels it has the highest upkeep per unit of assurance.

A **reduced** form keeps most of the value at little cost and has no pins: per product program, the set of *undefined* symbols of each own object and archive member (`nm -u`), and the rule "no object outside the signer's library needs a primitive". It is only meaningful together with 3.4, which is what makes that rule true.

### 3.4 A gate inside the signer that makes the scan unnecessary

Change the code so that the property holds by how the program is linked, and check that one fact.

1. **The keys stay inside.** No secret key, and no secret nonce, exists as bytes outside the signer's library: outside it there are handles. This is the direction the tree already takes (`tools/check-signer-boundary.sh`, the hooks' counts) and what A1b finishes for the close. Without a key, no code outside can sign, by hand or with any library: this is the only measure that covers group D's hand-made signatures and the other crypto libraries (2, 24) for code outside the signer.
2. **One gate.** Inside the signer, one translation unit (`signer/gate.c`) is the only code that calls a `sign` or `nonce` primitive. Its entry takes a **site token**: a value generated from the register (one per row of 3b.1, an X-macro beside `GZ_AX_FAMILIES`), the family where the site signs an automatic spend, and the message. The gate refuses a token the register does not hold, runs the family's admit, counts and logs the signature by site, and only then calls the primitive. Per-site limits that today are words in a table (one partial signature per round item, one commitment per number) can become state the gate holds.
3. **The primitives are not linkable from anywhere else.** The signing modules of secp256k1-zkp are linked into the gate's object and their symbols made local (a relocatable link of `gate.o` with the library, then `objcopy --localize-symbol`, or building those modules with hidden visibility into the signer's library). After that, a call of `secp256k1_schnorrsig_sign32` from any other object **does not link**: the linker is the checker, under every compiler, at every optimisation level, with no pins. Verification primitives stay public.
4. **The check that remains** is small and has no list of dodges to chase: (a) in each product program, the primitives are defined only in the gate's object and undefined nowhere else (`nm`, a dozen lines, the same under gcc and clang); (b) no key type crosses the signer's headers (the boundary script, as today); (c) the register's site tokens equal 3b.1's rows (the existing `ax_register`, checks 1 to 7 and 11).

- **Proves**: every signature made with a wallet key leaves through one function that demanded a registered site token; an unregistered site cannot exist in a linked program. Groups A, B, E, and 16, 17, 20, 21, 22 of C stop mattering: however the call is spelled, aliased or reached, it ends at the gate or fails to link. Port consumers (18, 19) still reach the signer, but through its entry functions, each of which passes its own token and runs its own content checks; the question "who may call `sign_other`" becomes the signer's request validation, where it belongs.
- **Cannot prove**: that a caller inside the signer passes its *own* token (the signer's own files are reviewed code under SAFE-lane rules and mutants; the tokens can be made file-local constants so that using another site's token is a visible edit); what is signed (26); nonce reuse inside the signer (25: but all nonce state is then in one library, and the gate can hold the one-use rule); and anything against code that reads or writes the process's memory at will (C in one address space: a wild write, or code that scans memory for a key). That last limit is removed only by a signer in its own process, which is outside this note.
- **Per compiler**: none of it depends on the compiler. Symbol visibility and `objcopy`/`llvm-objcopy --localize-symbol` behave alike for gcc and clang on ELF.
- **Cost**: a product change in the SAFE lane, in steps: (i) the gate and the tokens inside `signer/`, the signer's own signing functions (15 rows of 3b.1) moved onto it (no behaviour change; mutants on the gate); (ii) the signing done outside the signer today moved behind it: the signing engine's `sign_item` and `sign_digest` with the key hooks' keys (A1b already plans this for the close), the transport's identity signature (`program/net.c`), the wallet's key-path signing (`wallet/tx`: `gz_sg_fund_sign` already fronts part of it), the test command's sweeps; (iii) the link rule and its small check; (iv) the wallet tool's test vectors (`wallet/vectors`) either call the gate with a vectors-only token or move to a test program. Estimated at four to six pull requests of ordinary size; each lands on its own. Upkeep afterwards: one row and one token per new site, which is the register's cost already.

## 4. Recommendation

1. **Build the gate (3.4), in the steps above, before any member holds a balance**, and put it on M5's list beside the close gate. It is the only option under which the property of section 1 is true by construction and stays true without a growing list; it also gives the run-time policy point that D-axfix-3 asks about (a family per signature, checked where the signature is made).
2. **Keep the scan by name (3.1) as it lands in this pull request, as a tripwire and nothing more**, with its limits stated in `spec/safety-rule.md` 3b.1. It is cheap, the same under every compiler, and catches the honest mistake (a new signing call without a row), which is what happened in #382.
3. **Do not build a complete static scanner**, at source or object level. Section 2 is the evidence.
4. **Optional, later, informational only**: a nightly job that runs clang's AST dump over the signer and prints every taken address of a signing function and every indirect call inside `signer/`. Useful to a reviewer; not a gate, because its format moves with clang.

**The limits that would be stated plainly once the gate is built**: one address space (memory-unsafe code anywhere in the process is not excluded); the signer's own code is held by review, tests and mutants, not by the gate; what is signed is the content checks'; nonce reuse inside the signer is the one-use state's; the other crypto libraries can still be called by code that holds no wallet key, which signs nothing of the wallet's.

## 5. Limits common to every option

- **What is signed.** No reach property says the message is right. 3b.2's content checks, their tests (`axc_*`, `ax_round_content`) and their mutants do.
- **How often.** A loop or a retry is a run-time fact; only state at the signing point bounds it (the gate could; a scan cannot).
- **Nonce reuse.** No primitive is called. Held by one-use state and its tests.
- **A hand-made signature inside the boundary.** Arithmetic on key bytes inside the signer is not excluded by any option; it is excluded outside the signer by keeping keys inside.

## 6. Open questions for the owner

1. **[OPTIONS] D-axsplit-5. Build the gate?** (a) yes, on M5's list before balances (recommended); (b) keep the scan by name alone and accept section 2 as known limits; (c) a compiler-assisted reach check (3.2) as the gate instead.
2. **[OPTIONS] D-axsplit-6. How the primitives are made unlinkable** (if 1 (a)): (a) localise the symbols after a relocatable link (`objcopy`; one more build step, both toolchains have it); (b) build the signing modules of secp256k1-zkp a second time with hidden visibility inside the signer's library (no post-processing; a second copy of some library code); (c) a naming rule only, checked by `nm` (weaker: it detects, it does not prevent). Recommended: (a), with (c)'s check on top.
3. **[UNCLEAR] D-axsplit-7. The signing outside the signer today**: is moving the transport's identity key and the wallet's key-path signing behind the signer wanted for the first milestone, or only the close (A1b) and the key hooks? The property is only as wide as this answer.
4. **[UNCLEAR] D-axsplit-8. `wallet/vectors`**: the wallet tool signs the published BIP 340 and BIP 341 vectors with their published keys as a self-check. Keep it in a shipped tool (a vectors-only token), or move it to a test program?
5. **[OPTIONS] D-axsplit-9. Site tokens as policy** (with D-axfix-3): should the gate also hold per-site limits as state (one signature per round item, one commitment per number), or only identify the site? Recommended: identify first; add limits one at a time, each with its test.
6. **[UNCLEAR] D-axsplit-10. A separate signer process** would remove the one-address-space limit. Out of scope here; asked so that the gate's interface is not designed against it.
7. **To confirm before any work on 3.2**, if the owner prefers it: the exact behaviour of `-fcallgraph-info` and of clang's JSON dump on CI's versions (gcc 13.3, clang 18). The statements in 3.2 are from the tools' documentation, not from a run in this tree.
