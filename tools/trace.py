#!/usr/bin/env python3
"""Recursive-descent 65816 tracer for LoROM images.

Follows code from the vectors (plus any extra entry points), tracking the
M/X/E flags through REP/SEP/XCE/PHP/PLP. Writes:
  <out>/code_map.json   offsets of instruction starts with their M/X state
  <out>/listing.txt     plain disassembly of everything reached
  <out>/report.txt      coverage, flag conflicts, unresolved indirect jumps

Usage: trace.py ROM OUTDIR [extra_entry ...]   (entries as hex 24-bit, e.g. 0x808000
       optionally suffixed with :MX flags like 0x808000:00 for 16-bit A/X)
"""
import json
import os
import sys

# mnemonic, mode. Modes: imp immM immX imm8 dp dpx dpy abs absx absy long longx
# ind indx indy ldp ldpy sr sry rel rel16 absind absindx absindl blk sig
OPS = """
BRK sig|ORA indx|COP sig|ORA sr|TSB dp|ORA dp|ASL dp|ORA ldp|PHP imp|ORA immM|ASL imp|PHD imp|TSB abs|ORA abs|ASL abs|ORA long
BPL rel|ORA indy|ORA ind|ORA sry|TRB dp|ORA dpx|ASL dpx|ORA ldpy|CLC imp|ORA absy|INC imp|TCS imp|TRB abs|ORA absx|ASL absx|ORA longx
JSR abs|AND indx|JSL long|AND sr|BIT dp|AND dp|ROL dp|AND ldp|PLP imp|AND immM|ROL imp|PLD imp|BIT abs|AND abs|ROL abs|AND long
BMI rel|AND indy|AND ind|AND sry|BIT dpx|AND dpx|ROL dpx|AND ldpy|SEC imp|AND absy|DEC imp|TSC imp|BIT absx|AND absx|ROL absx|AND longx
RTI imp|EOR indx|WDM sig|EOR sr|MVP blk|EOR dp|LSR dp|EOR ldp|PHA imp|EOR immM|LSR imp|PHK imp|JMP abs|EOR abs|LSR abs|EOR long
BVC rel|EOR indy|EOR ind|EOR sry|MVN blk|EOR dpx|LSR dpx|EOR ldpy|CLI imp|EOR absy|PHY imp|TCD imp|JML long|EOR absx|LSR absx|EOR longx
RTS imp|ADC indx|PER rel16|ADC sr|STZ dp|ADC dp|ROR dp|ADC ldp|PLA imp|ADC immM|ROR imp|RTL imp|JMP absind|ADC abs|ROR abs|ADC long
BVS rel|ADC indy|ADC ind|ADC sry|STZ dpx|ADC dpx|ROR dpx|ADC ldpy|SEI imp|ADC absy|PLY imp|TDC imp|JMP absindx|ADC absx|ROR absx|ADC longx
BRA rel|STA indx|BRL rel16|STA sr|STY dp|STA dp|STX dp|STA ldp|DEY imp|BIT immM|TXA imp|PHB imp|STY abs|STA abs|STX abs|STA long
BCC rel|STA indy|STA ind|STA sry|STY dpx|STA dpx|STX dpy|STA ldpy|TYA imp|STA absy|TXS imp|TXY imp|STZ abs|STA absx|STZ absx|STA longx
LDY immX|LDA indx|LDX immX|LDA sr|LDY dp|LDA dp|LDX dp|LDA ldp|TAY imp|LDA immM|TAX imp|PLB imp|LDY abs|LDA abs|LDX abs|LDA long
BCS rel|LDA indy|LDA ind|LDA sry|LDY dpx|LDA dpx|LDX dpy|LDA ldpy|CLV imp|LDA absy|TSX imp|TYX imp|LDY absx|LDA absx|LDX absy|LDA longx
CPY immX|CMP indx|REP imm8|CMP sr|CPY dp|CMP dp|DEC dp|CMP ldp|INY imp|CMP immM|DEX imp|WAI imp|CPY abs|CMP abs|DEC abs|CMP long
BNE rel|CMP indy|CMP ind|CMP sry|PEI ind|CMP dpx|DEC dpx|CMP ldpy|CLD imp|CMP absy|PHX imp|STP imp|JML absindl|CMP absx|DEC absx|CMP longx
CPX immX|SBC indx|SEP imm8|SBC sr|CPX dp|SBC dp|INC dp|SBC ldp|INX imp|SBC immM|NOP imp|XBA imp|CPX abs|SBC abs|INC abs|SBC long
BEQ rel|SBC indy|SBC ind|SBC sry|PEA abs|SBC dpx|INC dpx|SBC ldpy|SED imp|SBC absy|PLX imp|XCE imp|JSR absindx|SBC absx|INC absx|SBC longx
"""
TABLE = [tuple(x.split()) for row in OPS.strip().splitlines() for x in row.split("|")]
assert len(TABLE) == 256, len(TABLE)

SIZES = {"imp": 1, "imm8": 2, "dp": 2, "dpx": 2, "dpy": 2, "abs": 3, "absx": 3,
         "absy": 3, "long": 4, "longx": 4, "ind": 2, "indx": 2, "indy": 2,
         "ldp": 2, "ldpy": 2, "sr": 2, "sry": 2, "rel": 2, "rel16": 3,
         "absind": 3, "absindx": 3, "absindl": 3, "blk": 3, "sig": 2}


def fmt_operand(mode, v, pc, size):
    if mode == "imp":
        return ""
    if mode in ("immM", "immX", "imm8"):
        return f"#${v:0{(size-1)*2}X}"
    if mode == "rel":
        t = (pc & 0xFF0000) | ((pc + 2 + (v - 256 if v & 0x80 else v)) & 0xFFFF)
        return f"${t:06X}"
    if mode == "rel16":
        t = (pc & 0xFF0000) | ((pc + 3 + (v - 65536 if v & 0x8000 else v)) & 0xFFFF)
        return f"${t:06X}"
    w = {"dp": 2, "dpx": 2, "dpy": 2, "ind": 2, "indx": 2, "indy": 2, "ldp": 2,
         "ldpy": 2, "sr": 2, "sry": 2, "abs": 4, "absx": 4, "absy": 4,
         "absind": 4, "absindx": 4, "absindl": 4, "long": 6, "longx": 6, "blk": 4,
         "sig": 2}[mode]
    s = f"${v:0{w}X}"
    return {"dpx": s + ",X", "dpy": s + ",Y", "absx": s + ",X", "absy": s + ",Y",
            "longx": s + ",X", "ind": f"({s})", "indx": f"({s},X)",
            "indy": f"({s}),Y", "ldp": f"[{s}]", "ldpy": f"[{s}],Y", "sr": s + ",S",
            "sry": f"({s},S),Y", "absind": f"({s})", "absindx": f"({s},X)",
            "absindl": f"[{s}]"}.get(mode, s)


def rom_off(addr, size):
    """LoROM 24-bit CPU address -> file offset, or None if not ROM."""
    bank, off = addr >> 16, addr & 0xFFFF
    if bank & 0x7F in (0x7E, 0x7F) or bank & 0x7F >= 0x70 and bank & 0x7F < 0x7E and off < 0x8000:
        return None
    if off < 0x8000:
        return None
    o = ((bank & 0x7F) * 0x8000 + off - 0x8000)
    return o if o < size else None


def main():
    rom = open(sys.argv[1], "rb").read()
    out = sys.argv[2]
    os.makedirs(out, exist_ok=True)
    n = len(rom)
    h = 0x7FC0

    def vec(o):
        return int.from_bytes(rom[h + o:h + o + 2], "little")

    # state: (addr, m, x) with m/x = 1 for 8-bit
    work = []
    labels = {}

    def add(addr, m, x, why):
        work.append((addr, m, x))
        labels.setdefault(addr, why)

    add(vec(0x3C), 1, 1, "RESET")
    for nm, o in (("NMI", 0x2A), ("IRQ", 0x2E), ("COP", 0x24)):
        a = vec(o)
        if a >= 0x8000:
            add(a, 1, 1, nm)
    for e in sys.argv[3:]:
        a, _, fl = e.partition(":")
        m, x = (int(fl[0]), int(fl[1])) if fl else (1, 1)
        add(int(a, 16), m, x, "ENTRY")

    seen = {}          # file offset -> set of (m,x)
    insns = {}         # (offset) -> (addr, opcode, length, m, x, text)
    conflicts = []
    unresolved = []
    bad = []
    calls = set()

    while work:
        pc, m, x = work.pop()
        php = []
        e = 0 if pc != vec(0x3C) else 1
        prev = None
        carry = None
        while True:
            o = rom_off(pc, n)
            if o is None:
                bad.append((pc, "left ROM"))
                break
            if (m, x) in seen.setdefault(o, set()):
                break
            if seen[o]:
                conflicts.append((pc, sorted(seen[o]), (m, x)))
            seen[o].add((m, x))
            op = rom[o]
            mn, mode = TABLE[op]
            if mode == "immM":
                size = 2 if m else 3
            elif mode == "immX":
                size = 2 if x else 3
            else:
                size = SIZES[mode]
            if o + size > n:
                break
            raw = rom[o + 1:o + size]
            v = int.from_bytes(raw, "little") if raw else 0
            insns[o] = (pc, op, size, m, x, mn + " " + fmt_operand(mode, v, pc, size)
                        if mode != "imp" else mn)
            nxt = (pc & 0xFF0000) | ((pc + size) & 0xFFFF)
            bank = pc & 0xFF0000

            if mn == "REP":
                if v & 0x20: m = 0
                if v & 0x10: x = 0
                if v & 1: carry = 0
            elif mn == "SEP":
                if v & 0x20: m = 1
                if v & 0x10: x = 1
                if v & 1: carry = 1
            elif mn == "CLC":
                carry = 0
            elif mn == "SEC":
                carry = 1
            elif mn == "XCE":
                old_e = e
                if carry == 0:
                    e = 0
                elif carry == 1:
                    e = 1
                    m = x = 1
                carry = old_e
            elif mn == "PHP":
                php.append((m, x))
            elif mn == "PLP":
                if php:
                    m, x = php.pop()
                else:
                    unresolved.append((pc, "PLP without PHP, flags kept"))
            elif mn in ("ADC", "SBC", "CMP", "CPX", "CPY", "ASL", "LSR", "ROL", "ROR"):
                carry = None

            if mode in ("rel", "rel16") and mn != "PER":
                t = int(insns[o][5].split("$")[1], 16)
                if mn == "BCC" and carry == 1 or mn == "BCS" and carry == 0:
                    pc = nxt          # branch provably not taken
                    continue
                if mn == "BCC" and carry == 0 or mn == "BCS" and carry == 1:
                    pc = t            # branch provably taken
                    labels.setdefault(t, "L")
                    continue
                add(t, m, x, "L")
                if mn in ("BRA", "BRL"):
                    break
            elif mn == "JSR" and mode == "abs":
                t = bank | v
                calls.add(t)
                add(t, m, x, "SUB")
            elif mn == "JSL":
                calls.add(v)
                add(v, m, x, "SUBL")
            elif mn == "JMP" and mode == "abs":
                add(bank | v, m, x, "L")
                break
            elif mn == "JML" and mode == "long":
                add(v, m, x, "L")
                break
            elif mn in ("JMP", "JML", "JSR") and mode in ("absind", "absindx", "absindl"):
                unresolved.append((pc, insns[o][5]))
                if mn == "JSR":
                    pc = nxt
                    continue
                break
            elif mn in ("RTS", "RTL", "RTI", "STP", "BRK", "COP"):
                if mn in ("BRK", "COP"):
                    pc = nxt
                    continue
                break
            pc = nxt

    # outputs
    code = {f"{o:06X}": {"addr": f"{i[0]:06X}", "len": i[2], "m": i[3], "x": i[4]}
            for o, i in sorted(insns.items())}
    json.dump(code, open(os.path.join(out, "code_map.json"), "w"))
    with open(os.path.join(out, "listing.txt"), "w") as f:
        last = None
        for o, i in sorted(insns.items()):
            if last is not None and o != last:
                f.write("\n")
            lab = labels.get(i[0], "")
            hexb = " ".join(f"{b:02X}" for b in rom[o:o + i[2]])
            f.write(f"{i[0]:06X}  {hexb:<12} {'M' if i[3] else 'm'}{'X' if i[4] else 'x'}  "
                    f"{i[5]}{('   ; ' + lab) if lab else ''}\n")
            last = o + i[2]
    covered = sum(i[2] for i in insns.values())
    with open(os.path.join(out, "report.txt"), "w") as f:
        f.write(f"ROM size: {n}\nInstructions: {len(insns)}\n"
                f"Code bytes: {covered} ({100*covered/n:.2f}%)\n"
                f"Call targets: {len(calls)}\n"
                f"Flag conflicts: {len(conflicts)}\n"
                f"Unresolved indirect/other: {len(unresolved)}\n"
                f"Out-of-ROM targets: {len(bad)}\n\n")
        f.write("== per-bank code bytes ==\n")
        per = {}
        for o, i in insns.items():
            per[o // 0x8000] = per.get(o // 0x8000, 0) + i[2]
        for b in sorted(per):
            f.write(f"bank {b:02X}: {per[b]}\n")
        f.write("\n== unresolved ==\n")
        for a, t in unresolved:
            f.write(f"{a:06X}  {t}\n")
        f.write("\n== flag conflicts ==\n")
        for a, s1, s2 in conflicts[:200]:
            f.write(f"{a:06X}  seen {s1} now {s2}\n")
        f.write("\n== out of ROM ==\n")
        for a, t in bad[:200]:
            f.write(f"{a:06X}  {t}\n")
    print(open(os.path.join(out, "report.txt")).read().split("== unresolved")[0])


if __name__ == "__main__":
    main()
