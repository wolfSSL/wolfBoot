#!/usr/bin/env python3
# check-reset-entry.py: fail when a Cortex-M reset entry writes to memory other
# than peripheral registers before it branches on, such as a stack push ahead
# of a supply selection that must precede any RAM write.
#
# usage: check-reset-entry.py <elf> <entry>
#        check-reset-entry.py --selftest
#
# Every store in <entry> must use a base register last loaded from a literal
# in the peripheral range (0x40000000 and up), and nothing may push or use sp.

import re
import subprocess
import sys

PERIPH_MIN = 0x40000000

INSN = re.compile(r"^\s*([0-9a-f]+):\s+(?:[0-9a-f]{4,8}\s+){1,2}\s*(\S+)\s*(.*)$")
LITERAL = re.compile(r"\[pc, #-?\d+\]\s*@\s*\(([0-9a-f]+)")


def disasm(elf, entry):
    out = subprocess.run(["arm-none-eabi-objdump", "-d", elf],
                         capture_output=True, text=True, check=True).stdout
    m = re.search(r"^[0-9a-f]+ <%s>:\n(.*?)(?:\n\n|\Z)" % re.escape(entry),
                  out, re.S | re.M)
    if not m:
        raise SystemExit("check-reset-entry: %s not found in %s" % (entry, elf))
    return m.group(1).splitlines()


def check(lines):
    words = {}
    insns = []
    for ln in lines:
        m = INSN.match(ln)
        if not m:
            continue
        addr, op, args = int(m.group(1), 16), m.group(2), m.group(3)
        if op == ".word":
            words[addr] = int(args.split()[0], 16)
        else:
            insns.append((addr, op, args))
    errors = []
    regs = {}
    for addr, op, args in insns:
        if op.startswith(("push", "stm")) or re.search(r"\bsp\b", args):
            errors.append("%08x: %s %s uses the stack" % (addr, op, args))
            continue
        dst = args.split(",")[0].strip()
        if op.startswith("ldr"):
            lit = LITERAL.search(args)
            regs[dst] = words.get(int(lit.group(1), 16)) if lit else None
        elif op.startswith("str"):
            base = re.search(r"\[(r\d+)", args)
            val = regs.get(base.group(1)) if base else None
            if val is None or val < PERIPH_MIN:
                errors.append("%08x: %s %s may write RAM" % (addr, op, args))
        elif re.match(r"(mov|add|sub|and|orr|bic|eor|lsl|lsr)", op):
            regs[dst] = None
    return errors


def selftest():
    good = """ 8000ad0:\t4808      \tldr\tr0, [pc, #32]\t@ (8000af4 <isr_reset+0x24>)
 8000ad2:\t6801      \tldr\tr1, [r0, #0]
 8000ae4:\t6001      \tstr\tr1, [r0, #0]
 8000af0:\tf000 b8fe \tb.w\t8000cf0 <isr_reset_c>
 8000af4:\t5802480c \t.word\t0x5802480c""".splitlines()
    bad = """ 8000cf0:\tb538      \tpush\t{r3, r4, r5, lr}
 8000cf2:\tf7ff feed \tbl\t8000ad0 <hal_init>""".splitlines()
    ram = """ 8000ad0:\t4808      \tldr\tr0, [pc, #4]\t@ (8000ad8 <x+0x8>)
 8000ad2:\t6001      \tstr\tr1, [r0, #0]
 8000ad8:\t20000000 \t.word\t0x20000000""".splitlines()
    assert check(good) == []
    assert len(check(bad)) == 1
    assert len(check(ram)) == 1
    print("check-reset-entry: selftest passed")


if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]:
        selftest()
        sys.exit(0)
    if len(sys.argv) != 3:
        sys.exit("usage: check-reset-entry.py <elf> <entry>")
    errs = check(disasm(sys.argv[1], sys.argv[2]))
    for e in errs:
        print("check-reset-entry: " + e)
    if errs:
        sys.exit(1)
    print("check-reset-entry: %s writes peripheral registers only" % sys.argv[2])
