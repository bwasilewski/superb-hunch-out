#!/usr/bin/env python3
"""Static recompiler: 65816 basic blocks -> C functions (see port/recomp.h).

usage: recomp.py ROM OUTDIR EXEC_LOG... [--banks 00,01,08,0D]

Uses the same code map as tools/disasm.py. Each block becomes
    uint32_t blk_XXXXXX(Cpu *c)
returning the next 24-bit PC (or GUARD_FAIL if the M/X/E state at entry doesn't
match the translation, in which case the runtime interprets instead).
"""
import importlib.util
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("disasm", os.path.join(here, "disasm.py"))
D = importlib.util.module_from_spec(spec)
spec.loader.exec_module(D)

COND = {"BPL": "!(c->p & FLAG_N)", "BMI": "(c->p & FLAG_N)", "BVC": "!(c->p & FLAG_V)",
        "BVS": "(c->p & FLAG_V)", "BCC": "!(c->p & FLAG_C)", "BCS": "(c->p & FLAG_C)",
        "BNE": "!(c->p & FLAG_Z)", "BEQ": "(c->p & FLAG_Z)"}
ALU_A = {"LDA": "op_lda", "ORA": "op_ora", "AND": "op_and", "EOR": "op_eor", "ADC": "op_adc",
         "SBC": "op_sbc", "CMP": "op_cmp"}
ALU_X = {"LDX": "op_ldx", "LDY": "op_ldy", "CPX": "op_cpx", "CPY": "op_cpy"}
SIMPLE = {"CLC": "c->p &= ~FLAG_C;", "SEC": "c->p |= FLAG_C;", "CLI": "c->p &= ~FLAG_I;",
          "SEI": "c->p |= FLAG_I;", "CLD": "c->p &= ~FLAG_D;", "SED": "c->p |= FLAG_D;",
          "CLV": "c->p &= ~FLAG_V;", "NOP": "", "WDM": "",
          "TXS": "op_txs(c);", "TCS": "op_tcs(c);", "TSC": "op_tsc(c);", "TCD": "op_tcd(c);",
          "TDC": "op_tdc(c);", "XBA": "op_xba(c);", "PHP": "push8(c, c->p);",
          "PHB": "push8(c, c->db);", "PHK": "push8(c, c->pb);", "PHD": "push16(c, c->d);",
          "PLB": "op_plb(c);", "PLD": "op_pld(c);"}
SIZED_X = {"INX": "op_inx", "INY": "op_iny", "DEX": "op_dex", "DEY": "op_dey", "TAX": "op_tax",
           "TAY": "op_tay", "TXY": "op_txy", "TYX": "op_tyx", "TSX": "op_tsx",
           "PHX": "op_phx", "PHY": "op_phy", "PLX": "op_plx", "PLY": "op_ply"}
SIZED_M = {"TXA": "op_txa", "TYA": "op_tya", "PHA": "op_pha", "PLA": "op_pla"}
SHIFT = {"ASL", "LSR", "ROL", "ROR", "INC", "DEC"}
TERMINATORS = {"BPL", "BMI", "BVC", "BVS", "BCC", "BCS", "BNE", "BEQ", "BRA", "BRL", "JMP", "JML",
               "JSR", "JSL", "RTS", "RTL", "RTI", "BRK", "COP", "WAI", "STP", "PLP", "XCE", "MVN", "MVP"}


def ea_expr(i):
    v = i.v
    return {"dp": f"ea_dp(c, 0x{v:02X})", "dpx": f"ea_dpx(c, 0x{v:02X})", "dpy": f"ea_dpy(c, 0x{v:02X})",
            "abs": f"ea_abs(c, 0x{v:04X})", "absx": f"ea_absx(c, 0x{v:04X})",
            "absy": f"ea_absy(c, 0x{v:04X})", "long": f"ea_long(0x{v:06X})",
            "longx": f"ea_longx(c, 0x{v:06X})", "ind": f"ea_ind(c, 0x{v:02X})",
            "indx": f"ea_indx(c, 0x{v:02X})", "indy": f"ea_indy(c, 0x{v:02X})",
            "ldp": f"ea_ldp(c, 0x{v:02X})", "ldpy": f"ea_ldpy(c, 0x{v:02X})",
            "sr": f"ea_sr(c, 0x{v:02X})", "sry": f"ea_sry(c, 0x{v:02X})"}[i.mode]


def emit_insn(i, rom):
    """C statements for one instruction; the last one may `return`."""
    mn, mode, v = i.mn, i.mode, i.v
    M, X = 1 if i.m else 0, 1 if i.x else 0
    pc = D.faddr(i.o)
    nxt = D.faddr(i.o + i.len)
    nlo = nxt & 0xFFFF
    t = D.target(i)
    imm = mode in ("immM", "immX")
    out = []
    if mn in ALU_A:
        out.append(f"{ALU_A[mn]}(c, 0x{v:X}, {M});" if imm else f"{ALU_A[mn]}(c, ld(c, {ea_expr(i)}, {M}), {M});")
    elif mn in ALU_X:
        out.append(f"{ALU_X[mn]}(c, 0x{v:X}, {X});" if imm else f"{ALU_X[mn]}(c, ld(c, {ea_expr(i)}, {X}), {X});")
    elif mn == "BIT":
        out.append(f"op_bit_imm(c, 0x{v:X}, {M});" if imm else f"op_bit(c, ld(c, {ea_expr(i)}, {M}), {M});")
    elif mn == "STA":
        out.append(f"st(c, {ea_expr(i)}, c->a, {M});")
    elif mn == "STZ":
        out.append(f"st(c, {ea_expr(i)}, 0, {M});")
    elif mn == "STX":
        out.append(f"st(c, {ea_expr(i)}, c->x, {X});")
    elif mn == "STY":
        out.append(f"st(c, {ea_expr(i)}, c->y, {X});")
    elif mn in SHIFT:
        if mode == "imp":
            out.append(f"op_acc(c, OP_{mn}, {M});")
        else:
            out.append(f"op_rmw(c, OP_{mn}, {ea_expr(i)}, {M});")
    elif mn in ("TSB", "TRB"):
        out.append(f"op_{mn.lower()}(c, {ea_expr(i)}, {M});")
    elif mn in SIMPLE:
        if SIMPLE[mn]:
            out.append(SIMPLE[mn])
    elif mn in SIZED_X:
        out.append(f"{SIZED_X[mn]}(c, {X});")
    elif mn in SIZED_M:
        out.append(f"{SIZED_M[mn]}(c, {M});")
    elif mn == "REP":
        out.append(f"set_p(c, c->p & ~0x{v:02X});")
    elif mn == "SEP":
        out.append(f"set_p(c, c->p | 0x{v:02X});")
    elif mn == "PEA":
        out.append(f"push16(c, 0x{v:04X});")
    elif mn == "PEI":
        out.append(f"op_pei(c, 0x{v:02X});")
    elif mn == "PER":
        d = v - 65536 if v & 0x8000 else v
        out.append(f"push16(c, 0x{(nlo + d) & 0xFFFF:04X});")
    elif mn in ("MVN", "MVP"):
        out.append(f"c->cycles += block_move(c, OP_{mn}, 0x{v & 0xFF:02X}, 0x{v >> 8:02X}); return PBK | 0x{nlo:04X};")
    # ---- block terminators ----
    elif mn in COND:
        out.append(f"if ({COND[mn]}) {{ c->cycles++; return PBK | 0x{t & 0xFFFF:04X}; }}")
        out.append(f"return PBK | 0x{nlo:04X};")
    elif mn == "BRA":
        out.append(f"c->cycles++; return PBK | 0x{t & 0xFFFF:04X};")
    elif mn == "BRL":
        out.append(f"return PBK | 0x{t & 0xFFFF:04X};")
    elif mn == "JMP":
        if mode == "abs":
            out.append(f"return PBK | 0x{v:04X};")
        elif mode == "absind":
            out.append(f"return op_jmp_ind(c, 0x{v:04X});")
        else:
            out.append(f"return op_jmp_indx(c, 0x{v:04X});")
    elif mn == "JML":
        out.append(f"return 0x{v:06X};" if mode == "long" else f"return op_jml_ind(c, 0x{v:04X});")
    elif mn == "JSR":
        ret = (nxt - 1) & 0xFFFF
        if mode == "abs":
            out.append(f"push16(c, 0x{ret:04X}); return PBK | 0x{v:04X};")
        else:
            out.append(f"push16(c, 0x{ret:04X});")
            out.append(f"return PBK | rd16(c, PBK | (uint16_t)(0x{v:04X} + c->x), true);")
    elif mn == "JSL":
        out.append(f"push8(c, c->pb); push16(c, 0x{(nxt - 1) & 0xFFFF:04X}); return 0x{v:06X};")
    elif mn == "RTS":
        out.append("return op_rts(c);")
    elif mn == "RTL":
        out.append("return op_rtl(c);")
    elif mn == "RTI":
        out.append("return op_rti(c);")
    elif mn in ("BRK", "COP"):
        out.append(f"return op_brk(c, 0x{nlo:04X}, {1 if mn == 'COP' else 0});")
    elif mn == "WAI":
        out.append(f"c->waiting = true; return PBK | 0x{nlo:04X};")
    elif mn == "STP":
        out.append(f"c->stopped = true; return PBK | 0x{nlo:04X};")
    elif mn == "PLP":
        out.append(f"set_p(c, pull8(c)); return PBK | 0x{nlo:04X};")
    elif mn == "XCE":
        out.append(f"op_xce(c); return PBK | 0x{nlo:04X};")
    else:
        raise SystemExit(f"unhandled instruction {mn} {mode} at {pc:06X}")
    return out


def main():
    args = sys.argv[1:]
    banks_arg = None
    if "--banks" in args:
        k = args.index("--banks")
        banks_arg = args[k + 1]
        del args[k:k + 2]
    rom_path, outdir, logs = args[0], args[1], args[2:]
    rom = open(rom_path, "rb").read()
    dyn = D.load_logs(logs, rom)
    banks = {int(b, 16) for b in banks_arg.split(",")} if banks_arg else {o >> 15 for o in dyn}
    insns, owner, tables, stats = D.analyse(rom, dyn, banks)

    # ---- leaders ----
    ends = {i.o + i.len for i in insns.values()}
    leaders = set()
    for i in insns.values():
        t = D.target(i)
        if t is not None:
            o = D.foff(t, len(rom))
            if o in insns:
                leaders.add(o)
        if i.mn in TERMINATORS and i.o + i.len in insns:
            leaders.add(i.o + i.len)
        if i.o not in ends:
            leaders.add(i.o)
    for ents in tables.values():
        for t in ents:
            o = D.foff(t, len(rom))
            if o in insns:
                leaders.add(o)
    for a in D.SPECIAL_NAMES:
        o = D.foff(a, len(rom))
        if o in insns:
            leaders.add(o)

    os.makedirs(outdir, exist_ok=True)
    nblocks = 0
    for bank in sorted(banks):
        lines = [f"/* GENERATED by tools/recomp.py - bank ${bank:02X} */", '#include "../recomp.h"', ""]
        regs = []
        for L in sorted(o for o in leaders if o >> 15 == bank):
            i0 = insns[L]
            tm, tx = i0.m, i0.x
            body, costs, o, n = [], [], L, 0
            nbytes = 0
            fall = None
            while True:
                i = insns[o]
                if n and (i.m != tm or i.x != tx):
                    fall = o                      # flag assumption broken: split here
                    break
                M, X = (1 if i.m else 0), (1 if i.x else 0)
                opnd = f"${i.v & 0xFF:02X},${i.v >> 8:02X}" if i.mode == "blk" else D.fmt_operand(i, lambda t: None)
                body.append(f"    /* {D.faddr(o):06X} {i.mn.lower()} {opnd} */")
                cyc = f"CY({i.mn}, {i.mode}, {M}, {X})"
                stmts = emit_insn(i, rom)
                if i.mn in TERMINATORS:
                    # cost is charged before control leaves the block (terminators have no hardware reads)
                    body += [f"    c->cycles += {cyc};"] + ["    " + s for s in stmts]
                else:
                    body += ["    " + s for s in stmts] + [f"    c->cycles += {cyc};"]
                costs.append(cyc)
                n += 1
                nbytes += i.len
                if i.mn == "REP":
                    tm, tx = (0 if i.v & 0x20 else tm), (0 if i.v & 0x10 else tx)
                elif i.mn == "SEP":
                    tm, tx = (1 if i.v & 0x20 else tm), (1 if i.v & 0x10 else tx)
                if i.mn in TERMINATORS:
                    break
                if i.mn in ("STA", "STX", "STY", "STZ") and i.mode in ("abs", "long") and (i.v & 0xFFFF) == 0x420B:
                    fall = o + i.len      # a DMA kick has dynamic cost: let the scheduler re-check the budget
                    break
                nxt = o + i.len
                if nxt not in insns or nxt in leaders or (nxt >> 15) != bank:
                    fall = nxt
                    break
                o = nxt
            if fall is not None:
                body.append(f"    return PBK | 0x{D.faddr(fall) & 0xFFFF:04X};")
            expect = ("FLAG_M" if i0.m else "0") + " | " + ("FLAG_X" if i0.x else "0")
            addr = D.faddr(L)
            name = f"blk_{addr:06X}"
            lines.append(f"static uint32_t {name}(Cpu *c) {{")
            lines.append(f"    GUARD({expect});")
            lines += body
            lines.append("}\n")
            regs.append((addr, name, n, nbytes, "(" + " + ".join(costs[:-1]) + ")" if len(costs) > 1 else "0"))
            nblocks += 1
        lines.append(f"void gen_register_bank_{bank:02X}(RegFn reg) {{")
        for addr, name, n, nbytes, pre in regs:
            lines.append(f"    reg(0x{addr:06X}, {name}, {n}, {nbytes}, {pre});")
        lines.append("}")
        open(os.path.join(outdir, f"blocks_{bank:02X}.c"), "w").write("\n".join(lines) + "\n")
    reg = ["/* GENERATED by tools/recomp.py */", '#include "../recomp.h"']
    reg += [f"void gen_register_bank_{b:02X}(RegFn reg);" for b in sorted(banks)]
    reg += ["void gen_register_all(RegFn reg) {"] + [f"    gen_register_bank_{b:02X}(reg);" for b in sorted(banks)] + ["}"]
    open(os.path.join(outdir, "registry.c"), "w").write("\n".join(reg) + "\n")
    print(f"{nblocks} blocks, {len(insns)} instructions in banks {sorted(banks)}")


if __name__ == "__main__":
    main()
