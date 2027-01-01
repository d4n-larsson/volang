#!/usr/bin/env python3
"""Spec 144: breaks one sequence of the native code generator at a time and says what notices.

    python3 tests/native/breaks.py [WORDS OF A BREAKAGE ...]

Works on a copy in build/breaks, and runs the tests/cases/run/native_* cases there; a breakage of the
encoder also gets its self-test, and one of the memory the other checks of tests/native.py. Not part of
`make test` (about two minutes): for a change to src/native.c or an encoder, and to the cases. A breakage
that nothing notices fails the run, unless it is listed as one that can't be observed.
"""
import concurrent.futures as cf
import os
import re
import resource
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
COPY = os.path.join(ROOT, "build", "breaks")
CASES = os.path.join(ROOT, "tests", "cases", "run")
N, X, V = "native.c", "native_x86_64.c", "vm.c"
UNSEEN = "can't be observed: "

B = [
    # arithmetic
    ("add, subtract, multiply: overflow ignored", N, "    give_if(op(T0, use(T1, pc->c.i)), pc);", "    op(T0, use(T1, pc->c.i));"),
    ("add constant: overflow ignored", N, "give_if(nx_addi(T0, (int)pc->c.i), pc);", "nx_addi(T0, (int)pc->c.i);"),
    ("subtract constant: overflow ignored", N, "give_if(nx_subi(T0, (int)pc->c.i), pc);", "nx_subi(T0, (int)pc->c.i);"),
    ("multiply by constant: overflow ignored", N, "give_if(nx_muli(T0, use(T0, pc->b), (int)pc->c.i), pc);", "nx_muli(T0, use(T0, pc->b), (int)pc->c.i);"),
    ("negate: overflow ignored", N, "give_if(nx_neg(T0), pc);", "nx_neg(T0);"),
    ("subtract: operands the wrong way", N, "case OP(SUB_INT): arithmetic(pc, nx_sub)", "case OP(SUB_INT): arithmetic(pc, nx_add)"),
    ("divide: zero not tested", N, "    nx_test(T1);\n    give_if(NX_EQ, pc);", ""),
    ("divide: -1 not tested", N, "    nx_cmpi(T1, -1);\n    give_if(NX_EQ, pc);", ""),
    ("divide: short form for values of 33 bits", X, "nx_shri(DX, 31);", "nx_shri(DX, 33);"),
    ("divide: remainder as quotient", N, "store(remainder ? T2 : T0, pc->a);", "store(T0, pc->a);"),
    ("divide by constant: not rounded towards zero", N, "    nx_add(T2, T0); /* the quotient", "    /* the quotient"),
    ("divide by constant: shift one too small", N, "while (2L << shift < d)", "while (4L << shift < d)"),
    ("divide by constant: reciprocal one too small", N, "(unsigned long)d) + 1;", "(unsigned long)d);"),
    ("divide by constant: the sign of a negative one lost", N, "if (k < 0) nx_neg(T2);", ""),
    ("divide by constant: remainder by 1 and -1", N, "if (remainder) nx_imm(T0, 0);", "if (remainder) nx_imm(T0, 1);"),
    ("float: subtract as add", X, "{0x58, 0x5C, 0x59, 0x5E}", "{0x58, 0x58, 0x59, 0x5E}"),
    ("float: divide as multiply", X, "{0x58, 0x5C, 0x59, 0x5E}", "{0x58, 0x5C, 0x59, 0x59}"),
    ("float: the register not read again", N, "if ((r = reg_of(pc->a)) >= 0) nx_ld(r, SLOTS, pc->a);", "(void)r;"),
    ("float: negation keeps the sign", N, "        nx_flip(T0);\n", ""),
    ("float: NaN is less", X, "return or_equal ? 3 : 7;", "return or_equal ? 6 : 2;"),
    ("float: < as <=", X, "return or_equal ? 3 : 7;", "return 3;"),
    ("not: gives its operand", N, "nx_xori(T0, 1);", "nx_xori(T0, 0);"),
    # comparisons
    ("jump and compare: < unsigned", N, "order[] = {NX_LT,", "order[] = {2,"),
    ("jump and compare: <= as <", N, "order[] = {NX_LT, NX_LE,", "order[] = {NX_LT, NX_LT,"),
    ("jump and compare: > as >=", N, "NX_LE, NX_GT, NX_GE, NX_EQ", "NX_LE, NX_GE, NX_GE, NX_EQ"),
    ("compare: == as !=", N, "set_bool(op == OPC_EQ_INT ? NX_EQ : NX_NE", "set_bool(op == OPC_EQ_INT ? NX_NE : NX_NE"),
    ("jump if true as jump if false", N, "op == OPC_JT ? NX_NE : NX_EQ", "op == OPC_JT ? NX_EQ : NX_EQ"),
    # data
    ("index: signed compare on reading", N, "*past = nx_jcc(NX_AE);", "*past = nx_jcc(NX_GE);"),
    ("index: the length allowed on reading", N, "*past = nx_jcc(NX_AE);", "*past = nx_jcc(7);"),
    ("index: signed compare on writing", N, "        give_if(NX_AE, pc);\n        nx_ld(T0, l, L_DATA);", "        give_if(NX_GE, pc);\n        nx_ld(T0, l, L_DATA);"),
    ("index: the length allowed on writing", N, "        give_if(NX_AE, pc);\n        nx_ld(T0, l, L_DATA);", "        give_if(7, pc);\n        nx_ld(T0, l, L_DATA);"),
    ("bytes: the length allowed", N, "        give_if(NX_AE, pc);\n        nx_mov(T2, bytes);", "        give_if(7, pc);\n        nx_mov(T2, bytes);"),
    ("variant: tag compared with another", N, "nx_cmpi(T0, pc->a);\n", "nx_cmpi(T0, pc->a + 1);\n"),
    ("variant: the payload not stored", N, "nx_st(use(T1, pc->b), r, V_PAY);", "(void)r;"),
    ("record: a field not stored", N, "nx_st(use(T1, pc->b), r, pc->c.i);", "(void)r;"),
    # slots, registers, liveness
    ("store: the slot not written", N, "    nx_st(r, SLOTS, off);\n    if", "    if (reg_of(off) < 0) nx_st(r, SLOTS, off);\n    if"),
    ("store: the register not written", N, "    if (reg_of(off) >= 0) nx_mov(reg_of(off), r);", ""),
    ("registers not read again after a call or helper", N, "op_of[i] != OPC_HOF_INIT) reload(live[i + 1]);", "op_of[i] != OPC_HOF_INIT) {}"),
    ("registers not read again on entry", N, "        reload(live[i]);\n", ""),
    ("registers not read again after a wide character", N, "    reload(live_at(more));\n", ""),
    ("registers not read again after comparing with a literal", N, "reload(live_at(pc->c.p) | live_at(pc + 1));", ""),
    ("registers not read again after a map loop's value", N, "reload(live_at(to) | live_at(pc + 1));", ""),
    ("liveness: a call's arguments forgotten", N, "m |= mask_of(F->code[i].b + k * 8);", "(void)k;"),
    ("liveness: the jump's target forgotten", N, "if (u->jumps) m |= live[target(i)];", ""),
    ("liveness: the next instruction forgotten", N, "op != OPC_RET_PURE) m = live[i + 1];", "op != OPC_RET_PURE) m = 0;"),
    # calls
    ("call: full stack not tested", N, "    nx_cmp(T0, T1);\n    give_if(NX_AE, pc);\n    step(pc);", "    step(pc);"),
    ("call: without a step", N, "    give_if(NX_AE, pc);\n    step(pc);\n    for", "    give_if(NX_AE, pc);\n    for"),
    (UNSEEN + "marking takes every word for a possible pointer. call: few slots not cleared", N, "nx_st(T0, SLOTS, slots + i * 8);\n    } else", "(void)i;\n    } else"),
    (UNSEEN + "as above. call: many slots not cleared", N, "        nx_sta(T0, T2, T1);\n", ""),
    ("call: many slots, one too many cleared", N, "slots + callee->nparams * 8 - 8);", "slots + callee->nparams * 8 - 16);"),
    ("call: last argument not passed", N, "i < callee->nparams; i++) nx_st(use", "i + 1 < callee->nparams; i++) nx_st(use"),
    ("call: frame without its function", N, "nx_st(T0, SLOTS, frame + FR_FN);", ""),
    ("call: frame without its call", N, "nx_st(T0, SLOTS, frame + FR_CALL);", ""),
    ("call: frame without its parent", N, "nx_st(T0, SLOTS, frame + FR_PARENT);", ""),
    ("call: frame without its return address", N, "nx_st(T0, SLOTS, frame + FR_RPC);", ""),
    ("call: frame without its result slot", N, "nx_sti(SLOTS, frame + FR_RDST, pc->a);", "nx_sti(SLOTS, frame + FR_RDST, 0);"),
    ("call: frame without its code", N, "nx_st(T0, SLOTS, frame + FR_CODE);", ""),
    ("call: frame without its effects", N, "nx_st(T0, SLOTS, frame + FR_EFFECTS);", ""),
    (UNSEEN + "read only for type parameters, which such a callee has none of. call: frame without its type arguments cleared", N, "nx_st(T0, SLOTS, frame + FR_TARGS);", ""),
    (UNSEEN + "only slower. call: a remembered function never handed over", N, "        nx_cmpi(T0, 0);\n        give_if(NX_GT, pc);\n", ""),
    (UNSEEN + "only slower. return: a remembered result not stored", N, "        nx_cmpi(T0, -1);\n        give_if(NX_LT, pc);\n", ""),
    ("return: nothing given back", N, "else load(T0, pc->b);\n        nx_ret();", "else nx_imm(T0, 0);\n        nx_ret();"),
    # steps
    ("steps: a while loop without one", N, "case OPC_TICK: step(pc); return;", "case OPC_TICK: return;"),
    ("steps: a range without one", N, "        step(pc);\n        store(T0, pc->b);", "        store(T0, pc->b);"),
    ("steps: the 65,536th counted twice", N, "if (f->kind == GIVE_STEP) nx_subi(STEPS, 1);", ""),
    ("steps: not read again after a helper", N, "    nx_ldg(STEPS, &steps); /* (vo", "    /* (vo"),
    ("helper: steps not written before", N, "    nx_stg(STEPS, &steps);\n    nx_lea(T0, SLOTS, -FR_SLOTS);", "    nx_lea(T0, SLOTS, -FR_SLOTS);"),
    ("helper: current frame not written before", N, "    nx_stg(T0, &cur_frame);\n", ""),
    ("helper: stack top not written before", N, "    nx_stg(T0, &vsp);\n", ""),
    # coming and going
    ("the saved stack pointer not put back", V, "    nx_sp = sp;\n", "    (void)sp;\n"),
    ("the stack top not put back for the interpreter", V, "    vsp = (long)(slots + frame->code->slots);\n    pc = out.pc;", "    pc = out.pc;"),
    # loops
    (UNSEEN + "nothing reads it. range: the index not kept at the end", N, "        nx_patch(skip, nx_p);\n        store(T0, pc->b);", "        nx_patch(skip, nx_p);"),
    ("list loop: goes one too far", N, "        nx_cmp(T1, T2);\n        skip = nx_jcc(NX_GE);\n        step(pc);", "        nx_cmp(T1, T2);\n        skip = nx_jcc(NX_GT);\n        step(pc);"),
    ("text loop: a wide character as one byte", N, "nx_cmpi(T2, 0x80);", "nx_cmpi(T2, 0x800);"),
    ("text loop: goes one too far", N, "    *end = nx_jcc(NX_GE);", "    *end = nx_jcc(NX_GT);"),
    ("map loop: a key that is gone not skipped", N, "        nx_test(T0);\n        fix(nx_jcc(NX_EQ), TO, to);\n        return;", "        return;"),
    ("a deque's loop taken for a map's", N, "if (!FOR_KEYS(i->node)) return", "if (i->node->b.n->type->kind == TY_LIST) return"),
    ("map, filter, fold: the result in another slot", N, "pc->b + (pc->c.i == B_FILTER ? 40 : 24)", "pc->b + 24"),
    # push
    ("push: a full list written to", N, "        skip = nx_jcc(NX_GE);\n        nx_addi(T1, 1);\n        nx_st(T1, r, L_LEN);", "        skip = nx_jcc(NX_GT);\n        nx_addi(T1, 1);\n        nx_st(T1, r, L_LEN);"),
    ("push: in the next place", N, "        nx_lea(T2, T2, -8);\n        nx_sta(use(T0, pc->b), T2, T1);", "        nx_sta(use(T0, pc->b), T2, T1);"),
    ("push: registers not read again when it grew", N, "        call_helper((void *)h_push, pc);\n        reload(live_at(pc + 1));", "        call_helper((void *)h_push, pc);"),
    # try, generic calls, function values
    ("try: an err unwrapped", N, "        nx_test(T1);\n        skip = nx_jcc(NX_EQ);\n        nx_ret();", "        nx_test(T1);\n        skip = nx_jmp();\n        nx_ret();"),
    ("generic call: the last call's type arguments", V, "if (!gs->valid || gs->ctargs != frame->targs || gs->eff0 != eff0) vm", "if (!gs->valid) vm"),
    ("generic call: full stack not handed over", N, "    nx_test(T0);\n    fix(nx_jcc(NX_EQ), GIVE_STEP, pc);\n", ""),
    ("function value: the result in another slot", N, "    nx_subi(SLOTS, (int)slots);\n    nx_st(T0, SLOTS, pc->a);\n}\n\n/* map,", "    nx_subi(SLOTS, (int)slots);\n    nx_st(T0, SLOTS, pc->b);\n}\n\n/* map,"),
    ("function value: without a step", N, "    step(pc);\n    call_helper(helper, pc);", "    call_helper(helper, pc);"),
    # map, filter and fold in the frame of the last call
    (UNSEEN + "the frame still holds what the first call put there. again: a generic closure's frame", N, "    nx_ld(T1, T2, CL_TARGS);\n    nx_test(T1);\n    fix(nx_jcc(NX_NE), TO, pc);\n", ""),
    (UNSEEN + "the frame still holds what the first call put there. again: with an owner", N, "    nx_ld(T1, T2, __builtin_offsetof(Closure, owner));\n    nx_test(T1);\n    fix(nx_jcc(NX_NE), TO, pc);\n", ""),
    (UNSEEN + "the frame still holds what the first call put there. again: with activations", N, "    nx_ldg(T1, &fx_nacts);\n    nx_test(T1);\n    fix(nx_jcc(NX_NE), TO, pc);\n", ""),
    ("again: a callee without code for it", N, "    nx_test(x);\n    fix(nx_jcc(NX_EQ), TO, pc);\n", ""),
    ("again: one element too many", N, "    fix(nx_jcc(NX_GE), TO, pc); /* that was the last */", "    fix(nx_jcc(NX_GT), TO, pc);"),
    ("again: map into a full list", N, "        nx_ld(T2, to, L_CAP);\n        nx_cmp(i, T2);\n        fix(nx_jcc(NX_GE), TO, pc);\n", ""),
    ("again: filter into a full list", N, "        nx_ld(T2, to, L_CAP);\n        nx_cmp(n, T2);\n        fix(nx_jcc(NX_GE), TO, pc);\n", ""),
    ("again: filter keeps all", N, "    if (op == B_FILTER) {\n        nx_test(T0);\n        none = nx_jcc(NX_EQ);\n        nx_ld(T0, SLOTS, st + 32);", "    if (op == B_FILTER) {\n        nx_test(T0);\n        none = nx_jcc(2);\n        nx_ld(T0, SLOTS, st + 32);"),
    ("again: any and all never decided", N, "        fix(nx_jcc(op == B_ANY ? NX_NE : NX_EQ), TO, pc);\n", ""),
    ("again: all decided as any", N, "nx_jcc(op == B_ANY ? NX_NE : NX_EQ)", "nx_jcc(NX_NE)"),
    ("again: any's element written past its state", N, "    if (op == B_FILTER || op == B_FOLD) nx_st(T2, SLOTS, st + 32);", "    if (op != B_MAP) nx_st(T2, SLOTS, st + 32);"),
    ("any, all: not decided by the first element", V, "op >= B_ANY && st[3] == (op == B_ANY)", "op >= B_ANY && st[2] && st[3] == (op == B_ANY)"),
    ("any, all: the answer of an empty list", V, "op >= B_ANY ? op == B_ALL", "op >= B_ANY ? op == B_ANY"),
    ("again: without a step", N, "    step(pc);\n    if (op == B_MAP) {", "    if (op == B_MAP) {"),
    ("again: fold without its value", N, "    if (op == B_FOLD) nx_st(T0, SLOTS, slots);\n", ""),
    ("again: the callee's captured values cleared", N, "if (!caps || k == caps->n) nx_sti(SLOTS, i * 8, 0);", "nx_sti(SLOTS, i * 8, 0);"),
    (UNSEEN + "a slot is written before it is read. again: the callee's slots not cleared", N, "if (!caps || k == caps->n) nx_sti(SLOTS, i * 8, 0);", "(void)k;"),
    ("literal: length not compared", N, "nx_cmpi(T1, (int)y->len);", "nx_cmp(T1, T1);"),
    ("literal: != as ==", N, "nx_jcc(when_equal ? NX_EQ : NX_NE)", "nx_jcc(when_equal ? NX_EQ : NX_EQ)"),
    ("literal: a long one never equal", N, "nx_jcc(when_equal ? NX_NE : NX_EQ)", "nx_jcc(when_equal ? 0 : NX_EQ)"),
    # the encoder
    ("encoder: a constant of 128 to 255 in one byte", X, "return v >= -128 && v < 128;", "return v >= -128 && v < 256;"),
    ("encoder: a constant under -128 in one byte", X, "return v >= -128 && v < 128;", "return v >= -256 && v < 128;"),
    ("encoder: a constant over 32 bits cut", X, "} else if (v == (int)v) {", "} else if (1) {"),
    ("encoder: a constant over 31 bits signed", X, "v <= 0xFFFFFFFFL) {", "v <= 0x1FFFFFFFFL) {"),
    ("encoder: r12 as a base", X, "    if ((b & 7) == SP) b1(0x24);\n", "    if (b == SP) b1(0x24);\n"),
    ("encoder: an index in r8 and up", X, "(i >> 3) << 1 | b >> 3, op);", "b >> 3, op);"),
    # memory
    ("memory writable and executable", "sys.c", "size, 5 /* PROT_READ | PROT_EXEC */)", "size, 7)"),
    ("memory: never executable, so nothing native", N, "    if (!sys_make_executable(code, used)) {", "    if (1) {"),
    ("refusal ignored", N, "    if (!sys_make_executable(code, used)) {", "    if (!sys_make_executable(code, used) && 0) {"),
]
MS = re.compile(rb"([ (])\d+ms\)")


def limits():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


def case(name):
    base = os.path.join(CASES, name)
    cmd = ["run", "{}"]
    if os.path.exists(base + ".cmd"):
        with open(base + ".cmd", encoding="utf-8") as f:
            cmd = f.read().split()
    try:
        p = subprocess.run([os.path.join(COPY, "build", "vo")] + [base + ".vo" if a == "{}" else a for a in cmd],
                           stdin=subprocess.DEVNULL, capture_output=True, timeout=15, preexec_fn=limits, cwd=COPY)
    except subprocess.TimeoutExpired:
        return name + " (hangs)"
    if p.returncode < 0:
        return name + " (crash)"
    want = 0
    if os.path.exists(base + ".code"):
        with open(base + ".code", encoding="ascii") as f:
            want = int(f.read())
    if p.returncode != want:
        return name
    if os.path.exists(base + ".skip-out"):
        return name if p.stderr else None
    same = True
    for ext, got in ((".out", p.stdout), (".err", p.stderr)):
        expected = b""
        if os.path.exists(base + ext):
            with open(base + ext, "rb") as f:
                expected = f.read()
        same = same and MS.sub(rb"\g<1>0ms)", got).replace(CASES.encode() + b"/", b"") == expected
    return None if same else name


def noticed(whole):
    """What fails: the native_* cases, and with whole also tests/native.py's checks."""
    names = sorted({f.split(".")[0] for f in os.listdir(CASES) if f.startswith("native_")})
    with cf.ThreadPoolExecutor(len(names)) as pool:
        out = [n.replace("native_", "") for n in pool.map(case, names) if n]
    if whole:
        p = subprocess.run([sys.executable, os.path.join(COPY, "tests", "native.py")], capture_output=True, text=True,
                           errors="replace", preexec_fn=limits, env=dict(os.environ, VO_BIN=os.path.join(COPY, "build", "vo")))
        out += sorted(set(re.findall(r"^(maps|refused|refused server|recordings|values|encoder): ", p.stdout, re.M)))
        if p.returncode and not out:
            out.append("native.py")
    return [n.replace("native_", "") for n in out]


def suite():
    """The cases of the whole golden suite that fail."""
    p = subprocess.run(["tests/run.sh"], cwd=ROOT, capture_output=True, text=True, errors="replace",
                       env=dict(os.environ, VO_BIN=os.path.join(COPY, "build", "vo")))
    failed = re.findall(r"^FAIL tests/cases/(\S+)", p.stdout, re.M)
    return [f"only the whole suite: {len(failed)} cases, {failed[0]}"] if failed else []


def build():
    p = subprocess.run(["make", "-C", COPY, "build/vo", "CWARN=-w"], capture_output=True, text=True)
    if p.returncode:
        sys.exit(p.stderr[-1500:])


def main():
    shutil.rmtree(COPY, ignore_errors=True)
    shutil.copytree(ROOT, COPY, symlinks=True, ignore=lambda d, names: [
        n for n in names if n.startswith((".git", "build-", "bench")) and n != ".gitignore" or n in ("node_modules", "breaks", "tmp", "__pycache__", "editors", "site", "examples")
        or n.startswith("run-work")])
    build()
    first = noticed(True)
    print("as it is |", ", ".join(first) or "nothing", flush=True)
    bad = len(first)
    for name, file, old, new in B:
        if sys.argv[1:] and not any(w in name for w in sys.argv[1:]):
            continue
        path = os.path.join(COPY, "src", file)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        if text.count(old) != 1:
            print(f"{name} | the text to replace is there {text.count(old)} times", flush=True)
            bad += 1
            continue
        with open(path, "w", encoding="utf-8") as f:
            f.write(text.replace(old, new))
        build()
        got = noticed(name.startswith(("encoder", "memory", "refusal")))
        if not got and not name.startswith(UNSEEN):
            got = suite()
            bad += not got
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        print(name, "|", ", ".join(got) or "NOTHING", flush=True)
    print(f"breaks: {bad} failures")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
