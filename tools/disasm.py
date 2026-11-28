#!/usr/bin/env python3
"""Generate ca65 source for LoROM banks from execution logs + static tracing.

usage: disasm.py ROM OUTDIR EXEC_LOG... [--banks 00,01,08,0D]

Dynamic logs (from emu/runner) are ground truth for code locations and M/X
flags. Static tracing extends them along branch/call/jump targets without ever
overlapping dynamic code. Everything not claimed as code is emitted as .byte,
so the rebuilt ROM is byte-identical regardless of how good the analysis is.
"""
import importlib.util
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("trace", os.path.join(here, "trace.py"))
T = importlib.util.module_from_spec(spec)
spec.loader.exec_module(T)
TABLE, SIZES = T.TABLE, T.SIZES

BRANCH = {"BPL", "BMI", "BVC", "BVS", "BCC", "BCS", "BNE", "BEQ", "BRA"}
SPECIAL_NAMES = {0x008005: "Reset", 0x00A299: "NMI", 0x00A06D: "IRQ", 0x0088C4: "COP_Handler"}


def foff(addr, size):
    """24-bit LoROM address -> file offset (None if not ROM)."""
    bank, off = (addr >> 16) & 0x7F, addr & 0xFFFF
    if off < 0x8000 or bank >= 0x40:
        return None
    o = bank * 0x8000 + off - 0x8000
    return o if o < size else None


def faddr(o):
    return ((o >> 15) << 16) | 0x8000 | (o & 0x7FFF)


class Insn:
    __slots__ = ("o", "op", "mn", "mode", "len", "m", "x", "v", "dyn")


def decode(rom, o, m, x):
    op = rom[o]
    mn, mode = TABLE[op]
    if mode == "immM":
        n = 2 if m else 3
    elif mode == "immX":
        n = 2 if x else 3
    else:
        n = SIZES[mode]
    if o + n > len(rom) or ((o ^ (o + n - 1)) >> 15):
        return None                     # runs off the end of the bank
    i = Insn()
    i.o, i.op, i.mn, i.mode, i.len, i.m, i.x = o, op, mn, mode, n, m, x
    i.v = int.from_bytes(rom[o + 1:o + n], "little")
    i.dyn = False
    return i


def target(i):
    """Control-flow target (24-bit) of an instruction, or None."""
    pc = faddr(i.o)
    bank = pc & 0xFF0000
    if i.mode == "rel":
        d = i.v - 256 if i.v & 0x80 else i.v
        return bank | ((pc + 2 + d) & 0xFFFF)
    if i.mode == "rel16" and i.mn == "BRL":
        d = i.v - 65536 if i.v & 0x8000 else i.v
        return bank | ((pc + 3 + d) & 0xFFFF)
    if i.mn in ("JSR", "JMP") and i.mode == "abs":
        return bank | i.v
    if i.mn in ("JSL", "JML") and i.mode == "long":
        return i.v
    return None


def ends_flow(i):
    return i.mn in ("BRA", "BRL", "JMP", "JML", "RTS", "RTL", "RTI", "STP") or \
        (i.mn in ("JMP", "JML") and i.mode != "abs")


def next_flags(i):
    m, x = i.m, i.x
    if i.mn == "REP":
        if i.v & 0x20: m = 0
        if i.v & 0x10: x = 0
    elif i.mn == "SEP":
        if i.v & 0x20: m = 1
        if i.v & 0x10: x = 1
    return m, x


# Code that the game copies into WRAM before running it: (ram start, rom file offset, length).
RAM_MAPS = [(0x7E4100, 0x97E, 0x100)]


def load_logs(paths, rom):
    dyn = {}
    for p in paths:
        for line in open(p):
            f = line.split()
            addr = int(f[0], 16)
            o = foff(addr, len(rom))
            for rs, ro, n in RAM_MAPS:
                if rs <= addr < rs + n:
                    o = ro + addr - rs
            if o is None:
                continue
            m, x = int(f[1][0]), int(f[1][1])
            dyn.setdefault(o, (m, x))
    return dyn


def analyse(rom, dyn, banks):
    insns = {}          # o -> Insn
    owner = {}          # byte offset -> start offset of owning instruction
    stats = {"conflicts": 0}

    def commit(i):
        for b in range(i.o, i.o + i.len):
            if b in owner and owner[b] != i.o:
                return False
        if i.o in insns:
            return True
        for b in range(i.o, i.o + i.len):
            owner[b] = i.o
        insns[i.o] = i
        return True

    # pass 1: dynamic instructions are ground truth
    for o, (m, x) in sorted(dyn.items()):
        if (o >> 15) not in banks:
            continue
        i = decode(rom, o, m, x)
        if i and commit(i):
            i.dyn = True
        else:
            stats["conflicts"] += 1

    # pass 2: static extension from every known instruction's successors
    work = []

    def push(addr, m, x):
        o = foff(addr, len(rom))
        if o is not None and (o >> 15) in banks:
            work.append((o, m, x))

    for i in list(insns.values()):
        m, x = next_flags(i)
        t = target(i)
        if t is not None:
            push(t, m, x)
        if not ends_flow(i):
            push(faddr(i.o + i.len), m, x)
    for a in SPECIAL_NAMES:
        push(a, 1, 1)
    # vectors
    for off in (0x24, 0x2A, 0x2E, 0x34, 0x3A, 0x3C, 0x3E):
        a = int.from_bytes(rom[0x7FC0 + off:0x7FC2 + off], "little")
        if a >= 0x8000:
            push(a, 1, 1)

    tables = {}         # table file offset -> [target 24-bit addresses]
    table_bytes = set()
    JUNK = {"BRK", "COP", "WDM", "STP"}

    def plausible(o, m, x):
        """Straight-line decode from o must hit no junk and no mid-instruction overlap."""
        for _ in range(10):
            if o in insns:
                return True
            if o in owner or o in table_bytes or o >= len(rom):
                return False
            i = decode(rom, o, m, x)
            if i is None or i.mn in JUNK:
                return False
            if any(b in owner or b in table_bytes for b in range(o, o + i.len)):
                return False
            if ends_flow(i):
                return True
            m, x = next_flags(i)
            o += i.len
        return True

    def find_tables():
        found = 0
        for i in list(insns.values()):
            if not (i.mn in ("JMP", "JSR") and i.mode == "absindx"):
                continue
            tbase = foff((faddr(i.o) & 0xFF0000) | i.v, len(rom))
            if tbase is None or tbase in tables or (tbase >> 15) not in banks:
                continue
            ents = []
            o = tbase
            while o + 2 <= len(rom) and ((o >> 15) == (tbase >> 15)):
                if o in insns or o in owner or (len(ents) and o in table_bytes):
                    break
                w = rom[o] | (rom[o + 1] << 8)
                if w < 0x8000:
                    break
                to = foff((faddr(o) & 0xFF0000) | w, len(rom))
                if to is None or (to in owner and to not in insns):
                    break
                if to not in insns and not plausible(to, i.m, i.x):
                    break
                ents.append((faddr(o) & 0xFF0000) | w)
                o += 2
            if ents:
                tables[tbase] = ents
                for k in range(tbase, tbase + 2 * len(ents)):
                    table_bytes.add(k)
                for t in ents:
                    push(t, i.m, i.x)
                found += 1
        return found

    def run_static(work):
        while work:
            o, m, x = work.pop()
            while True:
                if (o >> 15) not in banks or o >= len(rom):
                    break
                if o in insns or o in owner or o in table_bytes:
                    break               # known code, or lands mid-instruction / in a table
                i = decode(rom, o, m, x)
                if i is None or not commit(i):
                    break
                t = target(i)
                if t is not None:
                    push(t, *next_flags(i))
                m, x = next_flags(i)
                if ends_flow(i):
                    break
                o += i.len

    while True:
        run_static(work)
        if not find_tables():
            break
    return insns, owner, tables, stats


def fmt_operand(i, label_for):
    v, mode = i.v, i.mode
    pc = faddr(i.o)
    t = target(i)
    if t is not None:
        lab = label_for(t)
        if lab:
            return lab
        if i.mode in ("rel", "rel16"):
            return f"${t:06X}"
        return f"${t & 0xFFFF:04X}" if i.mode == "abs" else f"${t:06X}"
    if mode == "imp":
        return ""
    if mode in ("immM", "immX", "imm8"):
        return f"#${v:0{(i.len - 1) * 2}X}"
    if mode == "sig":
        return f"${v:02X}"
    if mode == "rel16":      # PER
        d = v - 65536 if v & 0x8000 else v
        tt = (pc & 0xFF0000) | ((pc + 3 + d) & 0xFFFF)
        lab = label_for(tt)
        return lab or f"${tt:04X}"
    if mode == "abs":
        return f"a:${v:04X}" if v < 0x100 else f"${v:04X}"
    s = {"absx": (lambda: f"a:${v:04X},x" if v < 0x100 else f"${v:04X},x"),
         "absy": (lambda: f"a:${v:04X},y" if v < 0x100 else f"${v:04X},y"),
         "long": (lambda: f"f:${v:06X}" if v <= 0xFFFF else f"${v:06X}"),
         "longx": (lambda: f"f:${v:06X},x" if v <= 0xFFFF else f"${v:06X},x"),
         "dp": lambda: f"${v:02X}", "dpx": lambda: f"${v:02X},x", "dpy": lambda: f"${v:02X},y",
         "ind": lambda: f"(${v:02X})", "indx": lambda: f"(${v:02X},x)",
         "indy": lambda: f"(${v:02X}),y", "ldp": lambda: f"[${v:02X}]",
         "ldpy": lambda: f"[${v:02X}],y", "sr": lambda: f"${v:02X},s",
         "sry": lambda: f"(${v:02X},s),y", "absind": lambda: f"(${v:04X})",
         "absindx": lambda: f"(${v:04X},x)", "absindl": lambda: f"[${v:04X}]"}
    return s[mode]()


def emit_bank(rom, bank, insns, tables, label_for, labels_at, out):
    tabs = {o: ents for o, ents in tables.items() if o >> 15 == bank}
    base = bank * 0x8000
    lines = [f"; Super Punch-Out!! (USA) - bank ${bank:02X}. GENERATED by tools/disasm.py",
             f'.segment "BANK{bank:02X}"', ".a8", ".i8"]
    am, xm = 1, 1
    o = base
    end = base + 0x8000
    while o < end:
        lab = labels_at.get(o)
        if lab:
            lines.append(f"{lab}:  ; ${faddr(o):06X}")
        if o in tabs:
            ents = tabs[o]
            for k in range(0, len(ents), 4):
                lines.append("    .word " + ",".join(f".loword({label_for(t)})" if label_for(t) else f"${t & 0xFFFF:04X}" for t in ents[k:k + 4]))
            o += 2 * len(ents)
            continue
        i = insns.get(o)
        if i and o + i.len <= end:
            if i.m != am:
                lines.append(".a8" if i.m else ".a16"); am = i.m
            if i.x != xm:
                lines.append(".i8" if i.x else ".i16"); xm = i.x
            t = target(i)
            raw = i.mn in ("MVN", "MVP") or (i.mode in ("rel", "rel16") and not label_for(t if t is not None else 0)
                                             and i.mn != "PER")
            if raw:
                lines.append("    .byte " + ",".join(f"${b:02X}" for b in rom[o:o + i.len]) + "  ; " + i.mn.lower())
            else:
                operand = fmt_operand(i, label_for)
                lines.append(f"    {i.mn.lower()} {operand}".rstrip())
            o += i.len
            continue
        # data run: up to the next instruction or label, max 16 bytes per line
        j = o + 1
        while j < end and j not in insns and j not in labels_at and j not in tabs and j - o < 16:
            j += 1
        lines.append("    .byte " + ",".join(f"${b:02X}" for b in rom[o:j]))
        o = j
    open(out, "w").write("\n".join(lines) + "\n")


def main():
    args = sys.argv[1:]
    banks_arg = None
    if "--banks" in args:
        k = args.index("--banks")
        banks_arg = args[k + 1]
        del args[k:k + 2]
    rom_path, outdir, logs = args[0], args[1], args[2:]
    rom = open(rom_path, "rb").read()
    dyn = load_logs(logs, rom)
    if banks_arg:
        banks = {int(b, 16) for b in banks_arg.split(",")}
    else:
        banks = {o >> 15 for o in dyn}
    insns, owner, tables, stats = analyse(rom, dyn, banks)

    # labels
    targets = {}
    for i in insns.values():
        t = target(i)
        if t is not None:
            targets[t] = "sub" if i.mn in ("JSR", "JSL") else targets.get(t, "loc")
            if i.mn in ("JSR", "JSL"):
                targets[t] = "sub"
    for ents in tables.values():
        for t in ents:
            targets.setdefault(t, "loc")
    for a in SPECIAL_NAMES:
        targets[a] = SPECIAL_NAMES[a]
    labels_at = {}
    for t, kind in targets.items():
        o = foff(t, len(rom))
        if o is not None and o in insns:
            labels_at[o] = SPECIAL_NAMES.get(t) or f"{kind}_{t:06X}"

    def label_for(t):
        o = foff(t, len(rom))
        return labels_at.get(o) if o is not None else None

    os.makedirs(outdir, exist_ok=True)
    for b in sorted(banks):
        emit_bank(rom, b, insns, tables, label_for, labels_at, os.path.join(outdir, f"bank_{b:02X}.s"))
    code = sum(i.len for i in insns.values())
    dynn = sum(1 for i in insns.values() if i.dyn)
    print(f"banks {sorted(banks)}: {len(insns)} instructions ({dynn} dynamic, {len(insns)-dynn} static), "
          f"{code} code bytes, {len(labels_at)} labels, {stats['conflicts']} dynamic conflicts")
    for b in sorted(banks):
        n = sum(i.len for i in insns.values() if i.o >> 15 == b)
        print(f"  bank {b:02X}: {n} code bytes of 32768 ({100*n/32768:.1f}%)")


if __name__ == "__main__":
    main()
