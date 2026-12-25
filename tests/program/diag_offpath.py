"""DG-T6a's OFF-path check: the machine code a hook runs with the mode off,
read from the objects, every callee followed (spec/diagnostics.md 10.4
rule 1; D-offcost-9, D-offcost-17 to -19). Used by diag_hooks.py offpath and
offpath-neg; standard library and binutils (objdump) only; x86-64.

Three sets of objects, all at the same flags (GZP_OFFPATH_FLAGS, -O2, no
sanitizer):

  model  the hook sources with the mode OFF a constant (GZP_DIAG_OFFPATH):
         what is left of each hook is its OFF path; gzd_begin() is a call to
         a marker (gzd_offpath_begin), as a real OFF build calls gzd_begin;
  real   diag.c as every build compiles it (the real gzd_begin, out of line)
         and a probe holding the real gzd_on() as a function of its own;
  out    the hook sources compiled out (GZP_DIAG_OUT): the reference the
         OFF build is measured against (D-208-15: OFF costs what it does
         beyond compiled out).

Per hook, its OFF path is the code reachable from its entry; a hook named
in FACTS has state known once the run's mode is decided (t_request: the
early buffer sealed), and a conditional branch on such a variable takes
only its known side (the rest is the hook's start-up path, checked apart
with its own bound). Then every call on the OFF path is classified:

  another hook       allowed; a plain hook's cost is charged to the caller
                     (instructions added); a hook with an exception (loops,
                     listed calls) may be called only where the caller
                     lists that call with its reason (HOOK_CALLS);
  gzd_begin          the marker: the real gzd_begin's body is read and
                     charged (no loop, no call, no system call, at most
                     BEGIN_MAX instructions);
  a function of the  followed: its whole body read with the same rules and
  objects            charged to the hook (instructions, loops, calls),
                     however the compiler inlined it;
  the wrapped port   an indirect call, from a forwarder only;
  anything else      a function the objects do not hold (libc and the
                     like): allowed only when the hook's exception lists it
                     and EXTERNAL gives its reason and bound; otherwise the
                     check fails (closed).

Never allowed on an OFF path: a system call instruction, a cycle-counter
read (rdtsc), a call to the trace's clock (gzpd_us) unless listed, a
recursive call, an indirect jump, and code the parser cannot read.

A hook that opens GZD_HOOK_SCOPE runs in the compiled-out build too: when
the compiled-out objects hold it and the compiled-out program can reach it
(from a symbol the program's other objects use, through the references of
the code it reaches), it is measured against itself compiled out: what the
OFF build adds (instructions, loops, calls) must meet the plain rules; what
both make is the same work in both builds (not followed).
"""
import os
import re
import subprocess

OFF_MAX = 40  # a plain hook's OFF path, its callees included: a load, a branch, a few stores
BEGIN_MAX = 24  # the real gzd_begin's body, whole (an acquire load, a compare, return 0; with the mode on a few stores)
ON_MAX = 4  # the real gzd_on: one relaxed load
BEGIN = "gzd_offpath_begin"
CLOCK = {"gzpd_us"}
CLOCK_CALLS = {"clock_gettime", "gettimeofday", "time", "clock", "timespec_get"}
SYSCALL_INSNS = {"syscall", "sysenter", "int", "int3"}
COUNTER_INSNS = {"rdtsc", "rdtscp", "rdpmc"}
PREFIXES = {"lock", "rep", "repz", "repnz", "repe", "repne", "notrack", "bnd", "data16", "cs", "ds", "es", "ss",
            "addr32", "rex", "rex.W", "xacquire", "xrelease"}
REPS = {"rep", "repz", "repnz", "repe", "repne"}
NOPS = {"nop", "nopw", "nopl", "xchg", "endbr64", "data16", "cs"}
# Instructions that leave the flags as they were (the facts' branch reading).
FLAG_KEEP = re.compile(r"^(mov|lea|push|pop|nop|endbr|cmov|set|bswap|xchg|cltq|cqto|cwtl|movs|movz|movabs)")
REG = re.compile(r"%(r[0-9]+[dwb]?|[re]?[abcd]x|[abcd][lh]|[re]?[sd]il?|[re]?[sb]pl?)")

# State known once the run's mode is decided, per hook: (variable, value,
# why). A branch on it takes only its known side; the other side is the
# hook's start-up path (STARTUP), never its OFF path once the mode is decided.
FACTS = {
    # B16: the early buffer is sealed by gzpc_early_end when the program
    # decides the mode (once per run, at start); from then on a request with
    # the mode off is forwarded with no clock read and no record.
    "t_request": (("early_sealed", 1, "sealed once per run when the mode is decided (gzpc_early_end)"),),
}
# The start-up path of a hook with FACTS: the whole function, its callees
# followed, with its own bounds (instructions, loops, calls besides hooks).
STARTUP = {
    # B16, before the mode is decided (the chain opens before the data folder,
    # review of PR 50, L1): each request is kept in the early buffer, a few
    # plain records (GZPC_EARLY_CAP), under its lock; the server's index and
    # the subject parsed (a pass over the servers, the URL's digits).
    # gcc 15: 727 instructions, 11 loops; clang 21: 317, 8 (the rule above).
    "t_request": (910, 11, {"strlen", "strncmp", "strstr", "strchr", "bcmp", "memcmp", "memset", "memcpy",
                            "pthread_mutex_lock", "pthread_mutex_unlock"}),
}
# Calls a function the objects do not hold, each with its reason and bound.
# A hook may make one only where its exception (OFF_EXCEPT, STARTUP) lists it.
EXTERNAL = {
    "memset": "libc; no system call, no allocation; at each listed call a size fixed by a type (at most "
              "sizeof(gzpd_exec_t)) or by the step's own act_n (at most GZPD_LIST_MAX entries)",
    "memcpy": "libc; no system call, no allocation; a size fixed by a type (the summary's counts, one record)",
    "strlen": "libc; no system call; a server's base URL or a path (bounded by the caller's buffer)",
    "strncmp": "libc; no system call; at most the length of a base URL or a fixed prefix",
    "strcmp": "libc; no system call; a fixed-string compare of a file's name (per open, B18)",
    "strrchr": "libc; no system call; one pass over a path (per open, B18)",
    "strstr": "libc; no system call; one pass over a request's URL (start-up path only, B16)",
    "strchr": "libc; no system call; one pass over a request's URL (start-up path only, B16)",
    "memcmp": "libc; no system call; a fixed-size compare (per open, B18)",
    "bcmp": "libc; no system call; a fixed-size compare (per open, B18)",
    "pthread_mutex_lock": "a futex system call only when contended; the early buffer's lock, taken before the "
                          "mode is decided and once at gzpc_early_end (start-up only, B16)",
    "pthread_mutex_unlock": "as pthread_mutex_lock",
    "gzpd_export_wipe_all": "diag_export.c (12.4): every export wiped at the run's stop; with none made (the mode "
                            "off) a pass over an empty table; once per run",
}

# The bounds are instruction counts of one compiler, so they are kept per
# compiler and major version (D-offreg-9, kept when PR 417's check came in:
# D-offm1-6): OFF_EXCEPT below holds for every compiler in OFF_COMPILERS, and
# a compiler whose figures differ gets rows of its own in
# OFF_EXCEPT_BY_COMPILER. Objects made by any other compiler (read from their
# .comment) FAIL the check, naming these tables: a new compiler is a change to
# what CI gates, in a pull request of its own with its measured counts, never
# a flaky failure after an image update. CI's compilers: gcc 13
# (ubuntu-24.04's) and clang 18 (configs.sh); the build server's: gcc 15 and
# clang 21, where the bounds below were measured.
OFF_COMPILERS = {("gcc", 13), ("clang", 18), ("gcc", 15), ("clang", 21)}
OFF_EXCEPT_BY_COMPILER = {}  # (compiler, major): {hook: (instructions, loops, calls)}, over OFF_EXCEPT


def compiler_of(objs):
    """(name, major) of the compiler that made the objects, from their .comment section, or None."""
    for o in objs:
        r = subprocess.run(["objdump", "-s", "-j", ".comment", o], stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL, text=True)
        text = "".join(re.findall(r"^ [0-9a-f]+ (?:[0-9a-f]+ +){1,4}(.*)$", r.stdout, re.M)) if r.returncode == 0 else ""
        dump = re.sub(r"\s+", "", text)
        m = re.search(r"clangversion(\d+)\.", dump)
        if m:
            return ("clang", int(m.group(1)))
        m = re.search(r"GCC:\(.*?\)(\d+)\.", dump)
        if m:
            return ("gcc", int(m.group(1)))
    return None


def use_compiler(cc):
    """The bounds of compiler cc in force (OFF_EXCEPT updated in place); 1 if cc is in OFF_COMPILERS."""
    OFF_EXCEPT.update(OFF_EXCEPT_BY_COMPILER.get(cc, {}))
    return int(cc in OFF_COMPILERS)


# Hooks whose OFF path is more than OFF_MAX by design, each with its reason
# and its own bounds: (instructions, loops, calls a function the objects do
# not hold), its callees included. Instructions: 1.25 times the larger of
# gcc 15's and clang 21's count, rounded up to 5 (D-offcost-18; CI's gcc 13
# and clang 18 not measured here); loops: the larger of PR 407's bound
# (gcc 13, clang 18) and the count measured; calls exactly. A hook the
# compiled-out build runs too is bounded beyond its compiled-out copy, with
# no loop more.
OFF_EXCEPT = {
    # B18: the file classes, kept from each open whatever the mode, so a mode
    # turned on later in the run names the files already open: per open,
    # never per step or per read and write. Run in both builds: 0
    # instructions beyond compiled out (gcc 15, clang 21).
    "gzpf_class_of": (40, 0, {"strcmp", "strncmp", "strrchr", "strlen", "memcmp", "bcmp"}),
    # B3, B13 (D-offcost-10): the held-action FIFO is kept with the mode off
    # (per submit, passed[] cleared and a pass over the step's list; per
    # action handed over, a search of it), so a mode turned on later in the
    # run attributes the actions still held. Bounded by GZPD_LIST_MAX.
    "gzpd_submit_begin": (20, 1, {"memset"}),
    "gzpd_submit_end": (170, 1, set()),
    "gzpd_carry": (95, 1, set()),
    # B18 (D-offcost-10): the append's file.summary, cleared per journal
    # append with the mode off, and scanned at its end (emit: a pass over the
    # GZPF__CALLS counts, all 0 with the mode off, before gzd_begin).
    "gzpf_summary_begin": (80, 2, {"memset", "memcpy"}),
    "gzpf_summary_end": (55, 1, set()),
    "gzpf_summary_hold": (95, 1, {"memcpy"}),
    "gzpf_summary_release": (60, 1, set()),
    # Called only with an entry open or act[] set (gzpd_step_end), never on
    # the OFF path; act[]'s clear is sized by act_n, 0 with the mode off.
    "gzpd_step_end_on": (120, 1, {"memset"}),
    # B19: a held API call's step looked up in a table of 64 (per API
    # answer, not per step).
    "gzpc_api_response": (55, 2, set()),
    # B16: once per run, when the program decides the mode: the early buffer
    # written (only with the mode on: http_write's gzd_begin), cleared and
    # sealed, under its lock.
    "gzpc_early_end": (55, 2, {"pthread_mutex_lock", "pthread_mutex_unlock", "memset"}),
    # The diagnostics' run control (diag_prog.c), once per run or per request
    # of the person, never per step or per call: the build default by the
    # network's name (3.2), the wallet's wrappers set up, the run's start and
    # stop, the person's mode request (20.5's PATCH).
    "gzpd_mode_resolve": (45, 0, {"strcmp"}),
    "gzpd_wallet_wrap": (100, 0, {"memset"}),
    "gzpd_program_start": (170, 0, {"strcmp"}),
    "gzpd_program_stop": (40, 0, {"gzpd_export_wipe_all"}),
    "gzpd_program_set": (70, 0, set()),
}
# A hook with an exception may be called from another hook's OFF path only
# where listed here, with the reason (reviews of PR 407: an exception's loop
# must not reach a plain hook unseen). Such a call is not charged: the
# reason says why it is not taken with the mode off, or the callee's own
# exception bounds it.
HOOK_CALLS = {
    "gzpd_step_end": {"gzpd_step_end_on": "only with an entry open or act[] set, never with the mode off"},
    "gzpd_program_stop": {"gzpf_summary_release": "once per run, at stop; bounded by its own exception"},
    "gzpd_journal_start": {"gzpf_summary_release": "once per journal open (per run): a start's summary decided; "
                                                   "bounded by its own exception"},
    "gzpf_open_class": {"gzpf_class_of": "per open (B18), never per read or write; bounded by its own exception"},
    "gzpd_program_start": {"gzpd_mode_resolve": "once per run: the mode decided (3.1); bounded by its own "
                                                 "exception"},
}

# Calls a hook's OFF path code holds that the mode off never takes, each with
# the reason: not followed (the callee is the mode-on path's: the writer, the
# key, the run's start and stop). Run control only (once per run, or per
# request of the person: diag_prog.c); never a per-step or per-call hook.
NOT_OFF = {
    "gzpd_program_start": {"writer_start": "only when the mode resolves on (P.on)",
                           "gzd_start": "writer_start's, where the compiler inlines it: only when the mode resolves on",
                           "printf": "the 'mode is on' line, only when the mode resolves on",
                           "fflush": "after that line only"},
    "gzpd_program_set": {"writer_start": "the person turning the mode on (20.5's PATCH), once per request",
                         "gzd_start": "writer_start's, where the compiler inlines it: the same request",
                         "gzd_set_key": "the same request, with the mode turned on",
                         "printf": "the same request's line", "fflush": "after that line only"},
    "gzpd_program_stop": {"gzd_stop": "only with P.on (the mode on): the writer stopped"},
}
# Hooks that run only to turn the mode on: a caller must list its call in
# NOT_OFF (checked: a call from any other OFF path fails).
ON_ONLY = {"writer_start": "starts the writer and makes the run's first entries: called only to turn the mode on"}


class Insn:
    __slots__ = ("addr", "mn", "ops", "rep", "reloc", "reloc_at", "end")

    def __init__(self, addr, mn, ops, rep):
        self.addr, self.mn, self.ops, self.rep, self.reloc, self.reloc_at, self.end = addr, mn, ops, rep, None, 0, 0


class Code:
    """{function: [Insn]} of a set of objects, the problems met reading
    them, and their local data symbols {(object, section): [(value, size,
    name)]}."""

    def __init__(self, objs):
        self.funcs, self.obj_of, self.problems, self.data = {}, {}, [], {}
        for o in objs:
            self._read(o)

    def _read(self, o):
        base = os.path.basename(o)
        out = subprocess.run(["objdump", "-d", "-r", "--no-show-raw-insn", "-M", "att", o], capture_output=True,
                             text=True, check=True).stdout
        cur = None
        for line in out.splitlines():
            m = re.match(r"^[0-9a-f]+ <([^>]+)>:$", line)
            if m:
                cur = m.group(1)
                if cur in self.funcs:  # the same static name in two objects: keep both apart
                    cur = "%s@%s" % (cur, base)
                self.funcs[cur], self.obj_of[cur] = [], base
                continue
            if line.startswith("Disassembly of section"):
                cur = None
                continue
            if cur is None or not line.strip() or line.strip() == "...":
                continue
            m = re.match(r"^\s+([0-9a-f]+):\s+(R_X86_64_\w+)\s+(\S+)$", line)
            if m:
                if self.funcs[cur]:
                    self.funcs[cur][-1].reloc = m.group(3)
                    self.funcs[cur][-1].reloc_at = int(m.group(1), 16)
                continue
            m = re.match(r"^\s+([0-9a-f]+):\s+(\S.*)$", line)
            if not m:
                self.problems.append("%s: %s: a line not read: %r" % (base, cur, line))
                continue
            toks = m.group(2).split()
            rep = False
            while toks and toks[0] in PREFIXES:
                rep = rep or toks[0] in REPS
                toks = toks[1:]
            if not toks:  # a prefix alone (padding)
                continue
            mn, ops = toks[0], " ".join(toks[1:]).split("#")[0].strip()
            if mn.startswith("(bad)") or not re.match(r"^[a-z][a-z0-9.]*$", mn):
                self.problems.append("%s: %s: an instruction not read: %r" % (base, cur, line))
                continue
            ins = Insn(int(m.group(1), 16), mn, ops, rep)
            if self.funcs[cur]:
                self.funcs[cur][-1].end = ins.addr
            self.funcs[cur].append(ins)
        syms = subprocess.run(["objdump", "-t", o], capture_output=True, text=True, check=True).stdout
        for line in syms.splitlines():
            m = re.match(r"^([0-9a-f]+)\s+l\s+O\s+(\S+)\s+([0-9a-f]+)\s+(\S+)$", line)
            if m:
                self.data.setdefault((base, m.group(2)), []).append(
                    (int(m.group(1), 16), int(m.group(3), 16), m.group(4)))

    def find(self, name):
        """The function's instructions (a static function's local copy,
        name.isra.0 and the like, if the name itself is not there)."""
        if name in self.funcs:
            return name, self.funcs[name]
        for f, v in self.funcs.items():
            if f.split("@")[0].split(".")[0] == name:
                return f, v
        return None, None

    def var(self, fn, ins):
        """(variable, offset in it) a rip-relative operand names: a symbol,
        or a section offset resolved through the object's local symbols.
        The relocation's addend is taken back to the operand's address by
        the distance from its field to the instruction's end."""
        m = re.match(r"^([\w.]+?)([-+]0x[0-9a-f]+)?$", ins.reloc or "")
        if not m or not ins.end or not ins.reloc_at:
            return None
        sym, off = m.group(1), int(m.group(2) or "0", 16) + (ins.end - ins.reloc_at)
        if not sym.startswith("."):
            return sym, off
        for value, size, name in self.data.get((self.obj_of.get(fn), sym), ()):
            if value <= off < value + max(size, 1):
                return name, off - value
        return None


def base_name(f):
    return f.split("@")[0].split(".")[0]


def _reg(r):
    r = r.lstrip("%")
    m = re.match(r"^r([0-9]+)[dwb]?$", r)
    if m:
        return "r" + m.group(1)
    r = r[1:] if len(r) == 3 and r[0] in "re" else r
    return {"al": "ax", "ah": "ax", "bl": "bx", "bh": "bx", "cl": "cx", "ch": "cx", "dl": "dx", "dh": "dx",
            "sil": "si", "dil": "di", "bpl": "bp", "spl": "sp"}.get(r, r)


def call_target(code, fn, ins):
    """The callee of a call or a tail jump: a name, '*' (indirect), or None
    (a jump within the function)."""
    if ins.ops.startswith("*"):
        return "*"
    if ins.reloc and not ins.reloc.startswith("."):
        return re.sub(r"[-+]0x[0-9a-f]+$", "", ins.reloc).split("@")[0]
    m = re.match(r"^([0-9a-f]+) <([^>+]+)(\+0x[0-9a-f]+)?>$", ins.ops)
    if m:
        return m.group(2)
    return "?"


def region(code, fn, insns, facts=()):
    """What the function's code from its entry reaches: (instructions,
    loops, calls [(name, kind)], bad [what], facts used). Loops: the loop
    headers (targets of the back edges of a depth-first walk, so a loop the
    compiler lays out with several back edges counts once) and each
    repeated string instruction. facts: ((variable, value, why), ...): a
    conditional branch on a known variable takes only its known side."""
    at = {ins.addr: i for i, ins in enumerate(insns)}
    targets = set()
    for ins in insns:
        m = re.match(r"^([0-9a-f]+) <", ins.ops)
        if ins.mn.startswith("j") and m and int(m.group(1), 16) in at:
            targets.add(at[int(m.group(1), 16)])
    known = {(f[0], 0): f[1] for f in facts}
    used, regs, flags, flags_var = set(), {}, None, None
    succ, calls, bad, reps = [], [], [], set()
    for i, ins in enumerate(insns):
        if i in targets:
            regs, flags = {}, None
        mn, ops = ins.mn, ins.ops
        nxt = [i + 1] if i + 1 < len(insns) else []
        m = re.match(r"^([0-9a-f]+) <", ops)
        local = int(m.group(1), 16) if m else None
        if mn.startswith("call"):
            calls.append((i, call_target(code, fn, ins)))
            regs, flags = {}, None
            succ.append(nxt)
            continue
        if mn.startswith("jmp"):
            if ops.startswith("*"):
                # A tail call through a pointer (a forwarder's port), or a
                # switch's jump table, whose targets the code does not show:
                # the objects are compiled with -fno-jump-tables, so one here
                # is a call to the port, allowed in a forwarder only.
                calls.append((i, "*"))
                succ.append([])
            elif ins.reloc and not ins.reloc.startswith("."):
                calls.append((i, call_target(code, fn, ins)))
                succ.append([])
            elif local is not None and local not in at:
                calls.append((i, call_target(code, fn, ins)))
                succ.append([])
            else:
                succ.append([at[local]] if local is not None else [])
            continue
        if mn.startswith("j") or mn.startswith("loop"):
            t = [at[local]] if local is not None and local in at else []
            if local is not None and local not in at:  # a conditional tail call
                calls.append((i, call_target(code, fn, ins)))
            take = None
            if flags is not None and mn in ("je", "jz", "jne", "jnz"):
                take = (flags == 0) == (mn in ("je", "jz"))
                used.add(flags_var[0])
            succ.append(t if take is True else nxt if take is False else nxt + t)
            flags = None
            continue
        if mn.startswith(("ret", "ud2", "hlt")):
            succ.append([])
            continue
        if mn in SYSCALL_INSNS:
            bad.append("a system call instruction (%s)" % mn)
        if mn in COUNTER_INSNS:
            bad.append("a cycle-counter read (%s)" % mn)
        if ins.rep:
            reps.add(i)
        # The facts: a load of a known variable into a register, and a test
        # or compare of it.
        var = code.var(fn, ins) if "(%rip)" in ops else None
        regs_in = REG.findall(ops)
        dst = _reg(regs_in[-1]) if regs_in and ops.rstrip().endswith(regs_in[-1]) else None
        if mn.startswith("mov") and var in known and dst:
            regs[dst] = (var, known[var])
            succ.append(nxt)
            continue
        if mn.startswith("test") and len(regs_in) == 2 and _reg(regs_in[0]) == _reg(regs_in[1]) \
                and _reg(regs_in[0]) in regs:
            flags_var, flags = regs[_reg(regs_in[0])]
            succ.append(nxt)
            continue
        mi = re.match(r"^\$(-?0x[0-9a-f]+|-?\d+),", ops)
        if mn.startswith("cmp") and mi:
            imm = int(mi.group(1), 0)
            if var in known:
                flags_var, flags = var, known[var] - imm
                succ.append(nxt)
                continue
            if dst in regs and len(regs_in) == 1:
                flags_var, flags = regs[dst][0], regs[dst][1] - imm
                succ.append(nxt)
                continue
        if dst:
            regs.pop(dst, None)
        if not FLAG_KEEP.match(mn):
            flags = None
        succ.append(nxt)
    color, loops = [0] * len(insns), set()
    stack = [(0, 0)] if insns else []
    if insns:
        color[0] = 1
    while stack:
        i, k = stack.pop()
        if k < len(succ[i]):
            stack.append((i, k + 1))
            j = succ[i][k]
            if color[j] == 1:
                loops.add(j)
            elif color[j] == 0:
                color[j] = 1
                stack.append((j, 0))
        else:
            color[i] = 2
    reached = {i for i in range(len(insns)) if color[i]}
    n = sum(1 for i in reached if insns[i].mn not in NOPS)
    if insns and not any(insns[i].mn.startswith(("ret", "jmp", "ud2", "hlt")) for i in reached):
        bad.append("no return reached: the code was not read whole")
    return (n, len(loops) + len(reps & reached), [c for i, c in calls if i in reached],
            [b for b in bad if b], used)


class Checker:
    """The OFF-path check over the three sets of objects."""

    def __init__(self, names, scope_kind, model, real, out, out_reach):
        self.names, self.scope_kind = names, scope_kind  # {hook: kind}, {hook: 'OUT'|'SCOPE'}
        self.model, self.real, self.out, self.out_reach = model, real, out, out_reach
        self.memo, self.used_ext = {}, set()

    def kind(self, name):
        return self.names.get(name)

    def both(self, name):
        """Runs in the compiled-out build too: opens GZD_HOOK_SCOPE, and the
        compiled-out program reaches it."""
        return self.scope_kind.get(name) == "SCOPE" and name in self.out_reach

    def cost(self, fname, stack=(), startup=False, root=None):
        """(instructions, loops, problems [str], via [str]) of a function on an
        OFF path, its callees followed and charged. root: the hook whose
        exception lists what its callees may call."""
        root = root or base_name(fname)
        key = (fname, startup, root)
        if key in self.memo:
            return self.memo[key]
        if fname in stack:
            return 0, 1, ["a recursive call (%s)" % " -> ".join(stack + (fname,))], []
        name = base_name(fname)
        kind = self.kind(name)
        if name == BEGIN or name == "gzd_begin":
            r = self.begin()
            self.memo[key] = r
            return r
        code = self.real if fname.startswith("real:") else self.model
        f, insns = code.find(fname.replace("real:", ""))
        if insns is None:
            return 0, 0, ["%s: not found in the objects" % fname], []
        if not insns:
            return 0, 0, ["%s: no instruction read" % fname], []
        facts = () if startup else FACTS.get(name, ())
        n, loops, calls, bad, used = region(code, f, insns, facts)
        probs = ["%s: %s" % (name, b) for b in bad]
        for v, _, _ in facts:
            if v not in used:
                probs.append("%s: no branch on %s found (FACTS): its OFF path cannot be told from its start-up "
                             "path" % (name, v))
        via = []
        exc = (STARTUP.get(root) if startup else None) or OFF_EXCEPT.get(root)
        listed_ext = exc[2] if exc else set()
        not_off = NOT_OFF.get(root, {})
        for c in sorted(set(calls), key=str):
            cn = base_name(c) if c not in ("*", "?") else c
            if c == "*":
                if kind != "forwarder" or name != root:
                    probs.append("%s: an indirect call or jump (only a forwarder calls its port; a jump table cannot "
                                 "be followed)" % name)
                continue
            if c == "?":
                probs.append("%s: a call whose target was not read" % name)
                continue
            if cn in CLOCK and cn != name:
                probs.append("%s: calls the trace's clock %s (a clock read with the mode off)" % (name, cn))
                continue
            if cn in CLOCK_CALLS and name not in CLOCK:
                probs.append("%s: calls %s (a clock read with the mode off)" % (name, cn))
                continue
            if cn in not_off:
                via.append("%s (not with the mode off)" % cn)
                continue
            if cn == BEGIN:
                if kind in ("forwarder", "inline") and not startup:
                    probs.append("%s: calls gzd_begin (a %s checks gzd_on() inline first)" % (name, kind))
                    continue
            elif cn in self.names and cn != name:
                if cn in OFF_EXCEPT or cn in STARTUP or cn in ON_ONLY:
                    if cn in HOOK_CALLS.get(name, {}) or cn in HOOK_CALLS.get(root, {}):
                        via.append("%s (listed)" % cn)
                    else:
                        probs.append("%s: calls %s, a hook with an exception, and does not list that call "
                                     "(HOOK_CALLS)" % (name, cn))
                    continue
            elif self.model.find(c)[1] is None and self.real.find(c)[1] is None:
                if cn in listed_ext and cn in EXTERNAL:
                    self.used_ext.add(cn)
                    via.append(cn)
                else:
                    probs.append("%s: calls %s, which the objects do not hold and %s" % (
                        name, cn, "its exception does not list" if cn in EXTERNAL else "EXTERNAL does not list "
                        "with a reason and a bound"))
                continue
            cn2, cl, cp, cv = self.cost(c if self.model.find(c)[1] is not None or cn == BEGIN else "real:" + c,
                                        stack + (fname,), startup, root)
            n, loops = n + cn2, loops + cl
            probs += cp
            via.append(cn if cn != BEGIN else "gzd_begin")
        r = (n, loops, probs, via)
        self.memo[key] = r
        return r

    def begin(self):
        """The real gzd_begin, whole: no loop, no call, no system call."""
        f, insns = self.real.find("gzd_begin")
        if insns is None:
            return 0, 0, ["gzd_begin: not found in the real objects"], []
        n, loops, calls, bad, _ = region(self.real, f, insns)
        probs = ["gzd_begin: %s" % b for b in bad]
        if calls:
            probs.append("gzd_begin: calls %s (the mode check calls nothing)" % ", ".join(sorted(map(str, calls))))
        if loops:
            probs.append("gzd_begin: %d loop(s) (at most 0)" % loops)
        if n > BEGIN_MAX:
            probs.append("gzd_begin: %d instructions (at most %d)" % (n, BEGIN_MAX))
        return n, loops, probs, []

    def on(self):
        f, insns = self.real.find("gzp_offpath_real_on")
        if insns is None:
            return ["gzd_on: the probe gzp_offpath_real_on not found in the real objects"], 0
        n, loops, calls, bad, _ = region(self.real, f, insns)
        probs = ["gzd_on: %s" % b for b in bad]
        if calls:
            probs.append("gzd_on: calls %s (one load, inline)" % ", ".join(sorted(map(str, calls))))
        if loops:
            probs.append("gzd_on: %d loop(s) (at most 0)" % loops)
        if n > ON_MAX:
            probs.append("gzd_on: %d instructions (at most %d)" % (n, ON_MAX))
        return probs, n

    def hook(self, name, probe_insns=None):
        """(line, [failure]) for one hook."""
        kind = self.names[name]
        if kind == "inline":
            f, insns = name, probe_insns
        else:
            f, insns = self.model.find(name)
        if insns is None:
            if kind == "internal static":
                return "%-28s %-9s inlined into its callers" % (name, "internal"), []
            return None, ["offpath: %s (%s) not found in the OFF-path objects" % (name, kind)]
        if kind == "inline":
            self.model.funcs.setdefault(name, insns)
        if name in ON_ONLY:
            return "%-28s %-9s runs only to turn the mode on: %s" % (name, kind, ON_ONLY[name]), []
        fails = []
        if self.both(name):
            of, oins = self.out.find(name)
            n, loops, calls, bad, _ = region(self.model, f, insns)
            on_, ol, ocalls, _, _ = region(self.out, of, oins)
            extra = sorted(set(calls) - set(ocalls), key=str)
            probs = ["%s: %s" % (name, b) for b in bad]
            xn, xl = n - on_, loops - ol
            via = []
            for c in extra:
                cn = base_name(c) if c not in ("*", "?") else c
                if c == "*" and kind == "forwarder":
                    continue
                if cn in self.names and cn not in OFF_EXCEPT and cn not in STARTUP and cn not in ON_ONLY:
                    cn2, cl, cp, cv = self.cost(c)
                elif cn == BEGIN:
                    cn2, cl, cp, cv = self.begin()
                elif cn in HOOK_CALLS.get(name, {}) or cn in NOT_OFF.get(name, {}):
                    via.append(cn + " (listed)")
                    continue
                else:
                    probs.append("%s: calls %s, which compiled out does not and which is not a plain hook" % (
                        name, cn))
                    continue
                xn, xl = xn + cn2, xl + cl
                probs += cp
                via.append(cn if cn != BEGIN else "gzd_begin")
            line = "%-28s %-9s %3d instructions beyond compiled out (%d against %d)%s%s  [both builds]" % (
                name, kind, xn, n, on_, ", %d loop(s) more" % xl if xl > 0 else "",
                ", adds " + " ".join(via) if via else "")
            fails += ["offpath: " + p for p in probs]
            bound = OFF_EXCEPT[name][0] if name in OFF_EXCEPT else OFF_MAX
            if xn > bound or xl > 0:
                fails.append("offpath: %s's OFF path beyond compiled out: %d instructions (at most %d), %d loop(s) "
                             "(at most 0)" % (name, xn, bound, max(xl, 0)))
            return line, fails
        n, loops, probs, via = self.cost(f, root=name)
        bound, max_loops = OFF_MAX, 0
        if name in OFF_EXCEPT:
            bound, max_loops = OFF_EXCEPT[name][:2]
        fails += ["offpath: " + p for p in probs]
        if n > bound or loops > max_loops:
            fails.append("offpath: %s's OFF path: %d instructions (at most %d), %d loop(s) (at most %d)" % (
                name, n, bound, loops, max_loops))
        line = "%-28s %-9s %3d instructions%s%s%s" % (
            name, kind, n, ", %d loop(s)" % loops if loops else "", ", via " + " ".join(via) if via else "",
            "  [exception]" if name in OFF_EXCEPT else "")
        if name in STARTUP:
            sb, sl, sext = STARTUP[name]
            sn, sloops, sprobs, svia = self.cost(f, startup=True, root=name)
            fails += ["offpath: %s (start-up path): %s" % (name, p) for p in sprobs]
            if sn > sb or sloops > sl:
                fails.append("offpath: %s's start-up path: %d instructions (at most %d), %d loop(s) (at most %d)" %
                             (name, sn, sb, sloops, sl))
            line += "; start-up path %d instructions, %d loop(s), via %s  [start-up]" % (
                sn, sloops, " ".join(svia) or "-")
        return line, fails


def out_reachable(out_code, out_recs, is_diag_obj):
    """The functions of the compiled-out objects the compiled-out program
    can run: from the symbols its other objects use, through every
    reference (call, jump, address taken) of the code reached."""
    used = {s for o, t, s in out_recs if t == "U" and not is_diag_obj(o)}
    names = {base_name(f): f for f in out_code.funcs}
    todo = [names[s] for s in used if s in names]
    seen = set(todo)
    while todo:
        f = todo.pop()
        for ins in out_code.funcs[f]:
            refs = []
            if ins.reloc:
                v = re.sub(r"[-+]0x[0-9a-f]+$", "", ins.reloc).split("@")[0]
                refs.append(v)
            m = re.match(r"^([0-9a-f]+) <([^>+]+)", ins.ops)
            if m:
                refs.append(m.group(2))
            for r in refs:
                g = names.get(base_name(r)) if not r.startswith(".") else None
                if g and g not in seen:
                    seen.add(g)
                    todo.append(g)
    return {base_name(f) for f in seen}
