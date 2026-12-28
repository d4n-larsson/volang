"""Spec 144 T009: breaks one sequence of the prototype at a time and says which native_* cases notice.

    python3 specs/144-native-code/prototype/breaks.py DIR [WORDS OF A BREAKAGE ...]

DIR is a copy of the repository at 4a8784af with native-x86-64.patch applied, and `goto op_call;` in
src/vm.c's op_call_generic replaced by `goto call_decl;` (the crash that native_stack found).
"""
import os, re, resource, subprocess, sys, concurrent.futures as cf
MUT = os.path.abspath(sys.argv[1])
REPO = os.path.abspath(__file__).rsplit("/specs/", 1)[0]
R = REPO + "/tests/cases/run/"
SRC = open(MUT + "/src/jit.c").read()
B = [
 ("add: overflow ignored", "op_operand(0x03, AX, pc->c.i); jcc(O, 1, pc);", "op_operand(0x03, AX, pc->c.i);"),
 ("subtract: overflow ignored", "op_operand(0x2B, AX, pc->c.i); jcc(O, 1, pc);", "op_operand(0x2B, AX, pc->c.i);"),
 ("multiply: overflow ignored", "b1(0xC1); jcc(O, 1, pc);", "b1(0xC1);"),
 ("add constant: overflow ignored", "op_imm(0, AX, pc->c.i); jcc(O, 1, pc);", "op_imm(0, AX, pc->c.i);"),
 ("subtract constant: overflow ignored", "op_imm(5, AX, pc->c.i); jcc(O, 1, pc);", "op_imm(5, AX, pc->c.i);"),
 ("multiply by constant: overflow ignored", "d4(pc->c.i); jcc(O, 1, pc);", "d4(pc->c.i);"),
 ("divide: zero not tested", "rr(0x85, CX, CX); jcc(E, 1, pc);", ""),
 ("divide: -1 not tested", "op_imm(7, CX, -1); jcc(E, 1, pc);", ""),
 ("divide: short form for values of 33 bits", "b1(0xE8 | DX); b1(31);", "b1(0xE8 | DX); b1(33);"),
 ("divide by constant: not rounded towards zero", "b1(63); rr(0x03, DX, AX);", "b1(63);"),
 ("divide by constant: shift one too small", "(1L << (sh + 1)) < k", "(1L << (sh + 2)) < k"),
 ("divide by constant: reciprocal one too small", "(unsigned long)k) + 1)", "(unsigned long)k))"),
 ("remainder by constant: quotient given", "if (want == AX) { store(DX", "if (1) { store(DX"),
 ("index: signed compare on reading", "rm(0x3B, CX, AX, 8); jcc(AE, 1, pc);\n        rm(0x8B, AX, AX, 24); b1(0x48); b1(0x8B)", "rm(0x3B, CX, AX, 8); jcc(GE, 1, pc);\n        rm(0x8B, AX, AX, 24); b1(0x48); b1(0x8B)"),
 ("index: the length allowed on reading", "rm(0x3B, CX, AX, 8); jcc(AE, 1, pc);\n        rm(0x8B, AX, AX, 24); b1(0x48); b1(0x8B)", "rm(0x3B, CX, AX, 8); jcc(7, 1, pc);\n        rm(0x8B, AX, AX, 24); b1(0x48); b1(0x8B)"),
 ("index: signed compare on writing", "rm(0x3B, CX, AX, 8); jcc(AE, 1, pc);\n        rm(0x8B, AX, AX, 24); load", "rm(0x3B, CX, AX, 8); jcc(GE, 1, pc);\n        rm(0x8B, AX, AX, 24); load"),
 ("index: the length allowed on writing", "rm(0x3B, CX, AX, 8); jcc(AE, 1, pc);\n        rm(0x8B, AX, AX, 24); load", "rm(0x3B, CX, AX, 8); jcc(7, 1, pc);\n        rm(0x8B, AX, AX, 24); load"),
 ("encoder: a constant of 128 to 255 in one byte", "if (v >= -128 && v < 128)", "if (v >= -128 && v < 256)"),
 ("encoder: a constant under -128 in one byte", "if (v >= -128 && v < 128)", "if (v >= -256 && v < 128)"),
 ("encoder: an offset of 128 to 255 in one byte", "if (d >= -128 && d < 128)", "if (d >= -128 && d < 256)"),
 ("encoder: a constant over 31 bits cut", "else if (v == (int)v) {", "else if (1) {"),
 ("jump: < unsigned", "static const unsigned char cc[] = {LT,", "static const unsigned char cc[] = {B,"),
 ("jump: <= as <", "cc[] = {LT, LE,", "cc[] = {LT, LT,"),
 ("jump: > as >=", "cc[] = {LT, LE, G, GE,", "cc[] = {LT, LE, GE, GE,"),
 ("compare: < unsigned", "case 14: cmp_set(LT,", "case 14: cmp_set(B,"),
 ("compare: >= as >", "case 17: cmp_set(GE,", "case 17: cmp_set(G,"),
 ("compare: == as !=", "case OPC_EQ_INT: cmp_set(E,", "case OPC_EQ_INT: cmp_set(NE,"),
 ("float: subtract as add", "{0x58, 0x5C, 0x59}", "{0x58, 0x58, 0x59}"),
 ("store: the slot not written", "static void store(int r, long off) { rm(0x89, r, BX, off); int s = reg_of(off);", "static void store(int r, long off) { int s = reg_of(off); if (s < 0) rm(0x89, r, BX, off);"),
 ("store: the register not written", "if (s >= 0 && s != r) rr(0x8B, s, r); }\nstatic void op_operand", "(void)s; }\nstatic void op_operand"),
 ("registers not read again after a call or helper", "o != OPC_FOR_STR_STEP) reload(live[i + 1]);", "o != OPC_FOR_STR_STEP) {}"),
 ("registers not read again on entry", "cf->nat[i] = p;\n        reload(live[i]);", "cf->nat[i] = p;"),
 ("liveness: a call's arguments forgotten", "m |= bit(cf->code[i].b + j * 8);", "(void)j;"),
 ("liveness: the jump's target forgotten", "if (jumps(o)) m |= live[(Instr *)cf->code[i].c.p - cf->code];", ""),
 ("call: full stack not tested", "absm(0x3B, AX, &vstack_end); jcc(AE, 1, pc);", ""),
 ("call: without a step", "absm(0x3B, AX, &vstack_end); jcc(AE, 1, pc);\n        step(pc);", "absm(0x3B, AX, &vstack_end); jcc(AE, 1, pc);"),
 ("call: slots not cleared", "for (long i = c->nparams; i < c->slots; i++) rm(0x89, AX, BX, sl + i * 8);", ""),
 ("call: last argument not passed", "for (long i = 0; i < c->nparams; i++) { r = use", "for (long i = 0; i + 1 < c->nparams; i++) { r = use"),
 ("call: frame without its function", "movi(AX, (long)c->decl); rm(0x89, AX, BX, fr + FR_FN);", ""),
 ("call: frame without its call", "movi(AX, (long)pc->node); rm(0x89, AX, BX, fr + FR_CALL);", ""),
 ("call: frame without its parent", "rm(0x89, AX, BX, fr + FR_PARENT);", ""),
 ("call: frame without its return address", "rm(0x89, AX, BX, fr + FR_RPC);", ""),
 ("call: frame without its result slot", "d4(pc->a);\n        op_imm(0, BX, sl);", "d4(0);\n        op_imm(0, BX, sl);"),
 ("call: frame without its code", "rm(0x89, AX, BX, fr + FR_CODE);", ""),
 ("return: nothing given back", "else load(AX, pc->b); b1(0xC3);", "b1(0xC3);"),
 ("steps: a loop without a step", "case OPC_TICK: step(pc); return;", "case OPC_TICK: return;"),
 ("steps: a range without a step", "*a = (unsigned char)(p - a - 1);\n        step(pc); store(AX, pc->b);", "*a = (unsigned char)(p - a - 1);\n        store(AX, pc->b);"),
 ("steps: the 65,536th counted twice", "if (fix[i].kind == 2) { rex(0, R15); b1(0xFF); b1(0xCF); }", ""),
 ("steps: not read again after a helper", "rr(0x8B, SP, R14);\n    absm(0x8B, R15, &steps);", "rr(0x8B, SP, R14);"),
 ("helper: steps not written before", "absm(0x89, R15, &steps);\n    rm(0x8D, AX", "rm(0x8D, AX"),
 ("helper: current frame not written before", "absm(0x89, AX, &cur_frame);\n    rm(0x8D, AX, BX, F->slots", "rm(0x8D, AX, BX, F->slots"),
 ("helper: stack top not written before", "rm(0x8D, AX, BX, F->slots * 8); absm(0x89, AX, &vsp);", ""),
 ("builtin: saved stack pointer not put back", "jit_sp = sp;\n", ""),
 ("range: the index not kept at the end", "rm(0x89, AX, BX, pc->b); if ((r = reg_of(pc->b)) >= 0) rr(0x8B, r, AX);", ""),
 ("list loop: goes one too far", "op_imm(0, CX, 1); load(AX, pc->b); rm(0x3B, CX, AX, 8);\n        b1(0x7C);", "op_imm(0, CX, 1); load(AX, pc->b); rm(0x3B, CX, AX, 8);\n        b1(0x7E);"),
 ("text loop: a wide character as one byte", "b1(0xA8); b1(0x80); b1(0x75);", "b1(0xA8); b1(0x00); b1(0x75);"),
 ("text match: length not compared", "rm(0x81, 7, AX, 8); d4(y->len);", "rr(0x3B, AX, AX);"),
 ("text match: always unequal", "b1(0x80); modm(7, AX, (long)__builtin_offsetof(Str, data)); b1(y->data[0]);", "b1(0x80); modm(7, AX, (long)__builtin_offsetof(Str, data)); b1(0);"),
 ("variant: tag compared with another", "b1(0x81); modm(7, AX, 8); d4(pc->a);", "b1(0x81); modm(7, AX, 8); d4(pc->a + 1);"),
 ("not: gives its operand", "op_imm(6, AX, 1);", "op_imm(6, AX, 0);"),
 ("map: result in the wrong slot", "rm(0x8B, CX, BX, -8);", "rm(0x8B, CX, BX, -16);"),
 ("memory writable and executable", "vo_syscall3(10, (long)base, AREA, 5)", "vo_syscall3(10, (long)base, AREA, 7)"),
 ("refusal ignored", "if (vo_syscall3(10, (long)base, AREA, 5) < 0) return;", "vo_syscall3(10, (long)base, AREA, 5);"),
]
cases = ["int", "index", "values", "slots", "calls", "stack", "steps", "steps_calls"]
ms = re.compile(rb"([ (])\d+ms\)")
def limits():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
def case(c):
    base = R + "native_" + c
    cmd = open(base + ".cmd").read().split() if os.path.exists(base + ".cmd") else ["run", "{}"]
    try:
        p = subprocess.run([MUT + "/build/vo"] + [base + ".vo" if a == "{}" else a for a in cmd], stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=15, preexec_fn=limits, cwd=MUT + "/build")
    except subprocess.TimeoutExpired:
        return c + " (hangs)"
    want = int(open(base + ".code").read()) if os.path.exists(base + ".code") else 0
    out = ms.sub(rb"\g<1>0ms)", p.stdout).replace(R.encode(), b"")
    if p.returncode < 0: return c + " (crash)"
    return None if p.returncode == want and (os.path.exists(base + ".skip-out") or out == open(base + ".out", "rb").read()) and not p.stderr else c
def native():
    p = subprocess.run([sys.executable, REPO + "/tests/native.py"], capture_output=True, timeout=900, preexec_fn=limits,
                       env=dict(os.environ, VO_BIN=MUT + "/build/vo"))
    return sorted({l.split(":")[0] for l in p.stdout.decode("utf-8", "replace").splitlines() if re.match(r"(maps|refused|values): ", l)}) if p.returncode else []
def build(text):
    open(MUT + "/src/jit.c", "w").write(text)
    p = subprocess.run(["make", "-C", MUT, "build/vo", "CWARN=-w"], capture_output=True, text=True)
    if p.returncode: sys.exit(p.stderr[-1500:])
def run():
    with cf.ThreadPoolExecutor(8) as pool: return [c for c in pool.map(case, cases) if c]
only = sys.argv[2:]
missed = 0
try:
    build(SRC); print("as it is |", run(), native(), flush=True)
    for name, old, new in B:
        if only and not any(o in name for o in only): continue
        if SRC.count(old) != 1: print("?? count", SRC.count(old), name, flush=True); continue
        build(SRC.replace(old, new))
        got = run()
        if name in ("memory writable and executable", "refusal ignored"): got += native()
        missed += not got
        print(name, "|", ", ".join(got) or "NOT CAUGHT", flush=True)
finally:
    open(MUT + "/src/jit.c", "w").write(SRC)
print("not caught:", missed)
