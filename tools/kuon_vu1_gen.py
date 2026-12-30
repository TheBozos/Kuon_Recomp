"""kuon_vu1_gen.py <SLUS_210.07> <out.cpp>: Kuon's VU1 microprograms as native C++ (translated at build time; no VU
is modelled or interpreted).

(From Breath_Of_Fire_Dragon_Quarter_Recomp's tools/bofdq_vu1_gen.py, itself from Onimusha_Recomp's oni_vu1_gen.py: the
same translation and pair model, tools/kuon_vu0_pairs.py. Kuon's executable keeps no symbols, so images are named
by place and every pair is an entry, as Call_Of_Duty_World_At_War_Recomp's cod5_vu1_gen.py does.)

The microprograms lie between the code and the data (0x21c900..0x2249a0, 22 MPGs): DMA packets whose VIF MPG codes
upload a program (an image over 256 pairs in several MPGs to consecutive micro addresses: 0, 0x800, 0x1000, 0x1800;
a few at 0x20). Each image becomes kuon_vu1_<place>(ctx, io, pc), run from pc to the pair after the next E bit; it
returns where an MSCNT goes on. XGKICK calls io.kick with the packet's address (runtime/kuon_vu1.cpp hands the packet
to the GS reader). An image is recognised at run time by the hash of its words, from its first pair to its last.
Anything the translator does not know is refused, so a different image cannot be translated silently.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kuon_vu0_pairs as vu0  # noqa: E402

CODE = (0x21c900, 0x2249a0)  # the VU1 packets and their microprograms, between the code and the data
TEXT_BASE, TEXT_OFFSET = 0x100000, 0x80  # the one PT_LOAD segment

# The EFU: sub-op -> (name, latency in cycles, C++ expression of P's new bits from the source register).
EFU = {
    0x70: ("ESADD", 11, "efuSadd({s})"), 0x71: ("ERSADD", 18, "efuRsadd({s})"),
    0x72: ("ELENG", 18, "efuLeng({s})"), 0x73: ("ERLENG", 24, "efuRleng({s})"),
    0x74: ("EATANxy", 54, "efuAtanXy({s})"), 0x75: ("EATANxz", 54, "efuAtanXz({s})"),
    0x76: ("ESUM", 12, "efuSum({s})"),
    0x78: ("ESQRT", 12, "efuSqrt({f})"), 0x79: ("ERSQRT", 18, "efuRsqrt({f})"), 0x7A: ("ERCPR", 12, "efuRcpr({f})"),
    0x7C: ("ESIN", 29, "efuSin({f})"), 0x7D: ("EATAN", 54, "efuAtan({f})"), 0x7E: ("EEXP", 44, "efuExp({f})"),
}


def elf(path):
    d = open(path, "rb").read()
    word = lambda a: struct.unpack_from("<I", d, a - TEXT_BASE + TEXT_OFFSET)[0]
    return word, []


def images(word, labels):
    """The MPG uploads in CODE, consecutive ones (one to the micro address where the last ended) as one image:
    [(name, {pair index: (lower, upper)}, {micro byte address: label})]."""
    found, a = [], CODE[0]
    while a < CODE[1]:
        code = word(a)
        if (code >> 24) & 0x7F == 0x4A and (a + 4) % 8 == 0:
            num, addr = (code >> 16) & 0xFF or 256, code & 0xFFFF
            # (MPGs that follow each other may have a VIF NOP between them)
            joined = found and addr and found[-1]["end"] == addr and found[-1]["next"] <= a <= found[-1]["next"] + 12                 and all(word(g) == 0 for g in range(found[-1]["next"], a, 4))
            if joined:
                img = found[-1]
            else:
                img = {"at": a, "mem": {}, "entries": {}, "end": 0}
                found.append(img)
            data = a + 4
            for k in range(num):
                img["mem"][addr + k] = (word(data + 8 * k), word(data + 8 * k + 4))
            for value, name in labels:
                if data <= value < data + 8 * num and (value - data) % 8 == 0 and name.startswith("_$"):
                    img["entries"][(addr + (value - data) // 8) * 8] = name
            img["end"] = addr + num
            a = data + 8 * num
            img["next"] = a
            continue
        a += 4
    return [(f"vu1_{img['at']:x}", img["mem"], img["entries"]) for img in found]


def program_hash(mem):
    """FNV-1a 64 over the program's words (lower, upper per pair, from its first pair up to its last)."""
    h = 0xCBF29CE484222325
    for k in range(min(mem), max(mem) + 1):
        for w in mem.get(k, (0, 0)):
            for b in struct.pack("<I", w):
                h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def lower_vu1(p):
    """VU1's lower instructions besides the VU0 translator's; False when it is not one of them."""
    w = p.lo
    if p.up >> 31 & 1:
        return False
    op = (w >> 25) & 0x7F
    it, is_, imm11 = (w >> 16) & 31, (w >> 11) & 31, w & 0x7FF
    simm11 = imm11 - 0x800 if imm11 & 0x400 else imm11
    dest = vu0.dest_of(w)
    if op == 0x00:  # LQ.dest ft, imm(is)
        if it:
            p.lbody.append(f"Vec l = vf[{it}]; vu1Lq(io, l, vi[{is_}] + {simm11}, {dest});")
            p.lwrites.add(it)
            p.commit.insert(0, f"vf[{it}] = l;")
        return True
    if op == 0x01:  # SQ.dest fs, imm(it)
        p.lbody.append(f"vu1Sq(io, vf[{is_}], vi[{it}] + {simm11}, {dest});")
        return True
    if op == 0x04:  # ILW.dest it, imm(is): the field's low 16 bits
        if it:
            p.lbody.append(f"const uint32_t iNext = vu1Ilw(io, vi[{is_}] + {simm11}, {dest});")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if op == 0x05:  # ISW.dest it, imm(is)
        p.lbody.append(f"vu1Isw(io, vi[{it}], vi[{is_}] + {simm11}, {dest});")
        return True
    if op == 0x16:  # FSAND it, imm12: the status flags 4 cycles back and'ed with the value (Kuon: 0x2, the sign)
        imm12 = ((w >> 21) & 1) << 11 | (w & 0x7FF)
        p.reads_mac = True  # (the same window of exact, flag-setting arithmetic before it as the MAC flags' readers)
        p.reads_status = True
        if it:
            p.lbody.append(f"const uint32_t iNext = statusSeen & 0x{imm12:03x}u;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if op == 0x10:  # FCEQ: vi1 = 1 when the clip flags equal the 24-bit value
        p.lbody.append(f"const uint32_t iNext = ((ctx->vu0_clip_flags & 0xFFFFFFu) == 0x{w & 0xFFFFFF:06x}u) ? 1u : 0u;")
        p.commit.insert(0, "vi[1] = iNext;")
        return True
    if op == 0x13:  # FCOR: vi1 = 1 when the clip flags or'ed with the value are all set
        p.lbody.append(f"const uint32_t iNext = (((ctx->vu0_clip_flags | 0x{w & 0xFFFFFF:06x}u) & 0xFFFFFFu) == 0xFFFFFFu) ? 1u : 0u;")
        p.commit.insert(0, "vi[1] = iNext;")
        return True
    if op == 0x11:  # FCSET: the clip flags set to the value
        p.commit.append(f"ctx->vu0_clip_flags = 0x{w & 0xFFFFFF:06x}u;")
        return True
    if op == 0x1C:  # FCGET it: the last two clip judgements (12 bits)
        if it:
            p.lbody.append("const uint32_t iNext = ctx->vu0_clip_flags & 0xFFFu;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if op in (0x2C, 0x2D, 0x2E, 0x2F):  # IBLTZ, IBGTZ, IBLEZ, IBGEZ: vi[is] as a signed 16-bit value
        rel = {0x2C: "<", 0x2D: ">", 0x2E: "<=", 0x2F: ">="}[op]
        p.branch = (f"static_cast<int16_t>(vi[{is_}]) {rel} 0", p.pc + 8 + simm11 * 8)
        return True
    if op in (0x24, 0x25):  # JR is / JALR it, is: to vi[is] (in pairs); JALR's return address past the delay slot
        if op == 0x25 and it:
            p.lbody.append(f"const uint32_t iNext = 0x{(p.pc + 16) // 8:x}u;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        p.lbody.append(f"const uint32_t jumpTo = (vi[{is_}] * 8u) & 0x3FFFu;")
        p.branch = ("true", "jumpTo")
        p.returns = op == 0x25
        return True
    if op == 0x21:  # BAL it, target: the return address (in pairs) past the delay slot
        if it:
            p.lbody.append(f"const uint32_t iNext = 0x{(p.pc + 16) // 8:x}u;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        p.branch = ("true", p.pc + 8 + simm11 * 8)
        p.returns = True
        return True
    if op != 0x40 or (w & 0x3F) < 0x3C:
        return False
    sp = ((w >> 4) & 0x7C) | (w & 3)
    fsf = (w >> 21) & 3
    if sp == 0x34:  # LQI.dest ft, (is++)
        if it:
            p.lbody.append(f"Vec l = vf[{it}]; vu1Lq(io, l, vi[{is_}], {dest});")
            p.lwrites.add(it)
            p.commit.insert(0, f"vf[{it}] = l;")
        if is_:
            p.lbody.append(f"const uint32_t incNext = (vi[{is_}] + 1u) & 0xFFFFu;")
            p.commit.insert(0, f"vi[{is_}] = incNext;")
        return True
    if sp == 0x35:  # SQI.dest fs, (it++)
        p.lbody.append(f"vu1Sq(io, vf[{is_}], vi[{it}], {dest});")
        if it:
            p.lbody.append(f"const uint32_t incNext = (vi[{it}] + 1u) & 0xFFFFu;")
            p.commit.insert(0, f"vi[{it}] = incNext;")
        return True
    if sp == 0x36:  # LQD.dest ft, (--is)
        p.lbody.append(f"const uint32_t decNext = (vi[{is_}] - 1u) & 0xFFFFu;")
        if it:
            p.lbody.append(f"Vec l = vf[{it}]; vu1Lq(io, l, decNext, {dest});")
            p.lwrites.add(it)
            p.commit.insert(0, f"vf[{it}] = l;")
        if is_:
            p.commit.insert(0, f"vi[{is_}] = decNext;")
        return True
    if sp == 0x37:  # SQD.dest fs, (--it)
        p.lbody.append(f"const uint32_t decNext = (vi[{it}] - 1u) & 0xFFFFu;")
        p.lbody.append(f"vu1Sq(io, vf[{is_}], decNext, {dest});")
        if it:
            p.commit.insert(0, f"vi[{it}] = decNext;")
        return True
    if sp == 0x3C:  # MTIR it, fs.fsf: the field's low 16 bits
        if it:
            p.lbody.append(f"const uint32_t iNext = vf[{is_}].u[{fsf}] & 0xFFFFu;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if sp == 0x3E:  # ILWR.dest it, (is)
        if it:
            p.lbody.append(f"const uint32_t iNext = vu1Ilw(io, vi[{is_}], {dest});")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if sp == 0x3F:  # ISWR.dest it, (is)
        p.lbody.append(f"vu1Isw(io, vi[{it}], vi[{is_}], {dest});")
        return True
    if sp == 0x64:  # MFP.dest ft, P
        p.reads_p = True
        if it:
            p.lbody.append(f"Vec l = vf[{it}]; for (int k = 0; k < 4; ++k) if (fieldOn({dest}, k)) l.u[k] = pBits;")
            p.lwrites.add(it)
            p.commit.insert(0, f"vf[{it}] = l;")
        return True
    if sp == 0x68:  # XTOP it
        if it:
            p.lbody.append("const uint32_t iNext = io.top & 0x3FFu;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if sp == 0x69:  # XITOP it
        if it:
            p.lbody.append("const uint32_t iNext = io.itop & 0x3FFu;")
            p.commit.insert(0, f"vi[{it}] = iNext;")
        return True
    if sp == 0x6C:  # XGKICK is: the GIF packet at that address (sent now: the program has written it)
        p.lbody.append(f"io.kick(io, vi[{is_}] & 0x3FFu);")
        return True
    if sp == 0x7B:  # WAITP
        p.waitp = True
        return True
    if sp in EFU:
        _name, latency, expr = EFU[sp]
        p.lbody.append(f"const uint32_t pNext = {expr.format(s=f'vf[{is_}]', f=f'vf[{is_}].u[{fsf}]')};")
        p.p_issue = latency
        return True
    return False


def translate(mem, entries):
    """Every pair reachable from the entries (byte addresses)."""
    pairs, todo = {}, list(entries)
    finals = {idx * 8 + 8 for idx, (lo, up) in mem.items() if up >> 30 & 1}
    while todo:
        pc = todo.pop()
        stop_at = None  # an unconditional branch's delay slot: the last pair of this run
        while pc not in pairs:
            idx = pc // 8
            if idx not in mem:
                if idx > max(mem) or idx < min(mem):
                    break  # the padding after a program's last E bit runs off its end (Vu1mp_drawtris): a fault there
                raise ValueError(f"pc 0x{pc:x} outside the image")
            lo, up = mem[idx]
            p = vu0.Pair(pc, lo, up)
            vu0.upper_insn(p)
            if not lower_vu1(p):
                vu0.lower_insn(p)
            if p.uwrites & p.lwrites:
                raise ValueError(f"pair 0x{pc:x}: upper and lower write the same register")
            pairs[pc] = p
            if p.branch:
                if isinstance(p.branch[1], int):
                    todo.append(p.branch[1])
                if getattr(p, "returns", False):
                    todo.append(pc + 16)  # where the subroutine returns (JR)
                if p.branch[0] == "true":
                    stop_at = pc + 8
                else:
                    todo.append(pc + 16)
            if p.end:
                todo.append(pc + 8)
                break
            if pc in finals or pc == stop_at:
                break
            pc += 8
    return pairs


FIELDS = {8: 0, 4: 1, 2: 2, 1: 3}  # a dest bit -> the field (x y z w)


def fields(dest):
    return [f for bit, f in FIELDS.items() if dest & bit]


def hazards(p):
    """(what the pair reads, what it writes) that the pipeline waits for: (VF register, field) pairs, ("vi", n) for the
    integer registers ILW loads."""
    reads, writes = set(), set()
    w = p.up
    op, dest = w & 0x3F, vu0.dest_of(w)
    ft, fs, fd, bc = (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31, w & 3
    xyz = [0, 1, 2]
    read = lambda reg, fl: reads.update((reg, f) for f in fl if reg)
    write = lambda reg, fl: writes.update((reg, f) for f in fl if reg)
    if op < 0x3C:
        if op == 0x2E:  # OPMSUB
            read(fs, xyz), read(ft, xyz), write(fd, xyz)
        else:
            read(fs, fields(dest)), write(fd, fields(dest))
            if op <= 0x1B:
                read(ft, [bc])
            elif op in (0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2F):
                read(ft, fields(dest))
    else:
        sp = ((w >> 4) & 0x7C) | (w & 3)
        if sp in range(0x00, 0x10) or sp in (0x18, 0x19, 0x1A, 0x1B):
            read(fs, fields(dest)), read(ft, [sp & 3])
        elif sp in range(0x10, 0x18) or sp == 0x1D:  # ITOF, FTOI, ABS
            read(fs, fields(dest)), write(ft, fields(dest))
        elif sp == 0x1F:  # CLIP
            read(fs, xyz), read(ft, [3])
        elif sp == 0x2E:  # OPMULA
            read(fs, xyz), read(ft, xyz)
        elif sp != 0x2F:
            read(fs, fields(dest))
            if sp in (0x28, 0x29, 0x2A, 0x2C, 0x2D):
                read(ft, fields(dest))
    if w >> 31 & 1:
        return reads, writes  # (LOI: the lower word is a number)
    w = p.lo
    op, dest = (w >> 25) & 0x7F, vu0.dest_of(w)
    it, is_, fsf, ftf = (w >> 16) & 31, (w >> 11) & 31, (w >> 21) & 3, (w >> 23) & 3
    vi = lambda *n: reads.update(("vi", k & 15) for k in n if k & 15)
    if op == 0x00:
        write(it, fields(dest)), vi(is_)
    elif op == 0x01:
        read(is_, fields(dest)), vi(it)
    elif op == 0x04:
        vi(is_)
        writes.add(("vi", it & 15))
    elif op in (0x05, 0x28, 0x29):
        vi(it, is_)
    elif op in (0x08, 0x09, 0x18, 0x1A, 0x24, 0x25, 0x2C, 0x2D, 0x2E, 0x2F):
        vi(is_)
    elif op == 0x40:
        f = w & 0x3F
        if f < 0x3C:
            vi(is_) if f == 0x32 else vi(is_, it)
        else:
            sp = ((w >> 4) & 0x7C) | (w & 3)
            if sp == 0x30:
                read(is_, fields(dest)), write(it, fields(dest))
            elif sp == 0x31:  # MR32: each field from the next
                read(is_, [(k + 1) & 3 for k in fields(dest)]), write(it, fields(dest))
            elif sp in (0x34, 0x36):
                write(it, fields(dest)), vi(is_)
            elif sp in (0x35, 0x37):
                read(is_, fields(dest)), vi(it)
            elif sp in (0x38, 0x3A):
                read(is_, [fsf]), read(it, [ftf])
            elif sp == 0x39:
                read(it, [ftf])
            elif sp == 0x3C:
                read(is_, [fsf])
            elif sp == 0x3D:
                write(it, fields(dest)), vi(is_)
            elif sp == 0x3E:
                vi(is_)
                writes.add(("vi", it & 15))
            elif sp == 0x3F:
                vi(it, is_)
            elif sp == 0x64:
                write(it, fields(dest))
            elif sp == 0x6C:
                vi(is_)
            elif sp in EFU:
                read(is_, [fsf] if sp >= 0x78 else [0, 1, 2, 3] if sp == 0x76 else xyz)
    return reads, writes


def stalls(pairs, preds):
    """{pc: the cycles the pair waits before it issues}. A VF field an FMAC or a load wrote, and an integer register ILW
    loaded, can be read 4 cycles after; the divider and the EFU take one operation at a time; WAITQ and WAITP wait for
    them. What is still pending before each pair, along every path to it (the longest where paths join), to a fixed
    point. The game's programs count on these waits: its shadow program reads Q six pairs after the division, one of
    them held a cycle, and took the vertex before's Q without it."""
    known = {pc: hazards(q) for pc, q in pairs.items()}
    after, wait = {}, {pc: 0 for pc in pairs}
    todo = set(pairs)
    while todo:
        pc = min(todo)
        todo.remove(pc)
        q = pairs[pc]
        before = {}
        for b in preds[pc]:
            for k, n in after.get(b, {}).items():
                before[k] = max(before.get(k, 0), n)
        reads, writes = known[pc]
        hold = max([before.get(k, 0) for k in reads], default=0)
        if q.waitq or q.q_issue:
            hold = max(hold, before.get("Q", 0))
        if getattr(q, "waitp", False) or getattr(q, "p_issue", None):
            hold = max(hold, before.get("P", 0))
        wait[pc] = hold
        out = {k: n - hold - 1 for k, n in before.items() if n > hold + 1}
        for k in writes:
            out[k] = 3
        if q.q_issue:
            out["Q"] = q.q_issue - 1
        if getattr(q, "p_issue", None):
            out["P"] = q.p_issue - 1
        if out != after.get(pc):
            after[pc] = out
            todo |= {t for t in pairs if pc in preds[t]} if out or pc in after else set()
    return wait


def fast_program(name, mem):
    """The program's fast form: only where the game starts it is an entry (its first pair, and where it stopped at an E
    bit; a start elsewhere goes to the form above, `any`), so the registers can be locals (kuon_vu1_regs.h) instead of
    the context's memory. The pairs, their waits and their flags are the same."""
    ends = {idx * 8 + 16 for idx, (lo, up) in mem.items() if up >> 30 & 1}
    starts = sorted(pc for pc in ends | {min(mem) * 8} if pc // 8 in mem)
    body = []
    emit_program(name, mem, {}, body, starts)
    first = next(k for k, line in enumerate(body) if line.startswith("        switch (pc)"))
    last = body.index("    finish:")
    text = "\n".join(body[first:last])
    text = re.sub(r"uint32_t clipNext; \{ const uint32_t w = vf\[(\d+)\]\.u\[3\].*?vf\[(\d+)\]\.u\[k\].*?clipNext = .*? \}$",
                  r"const uint32_t clipNext = clip(clipFlags, vf\2, vf\1);", text, flags=re.M)
    text = re.sub(r"for \(int k = 0; k < 4; \+\+k\) if \(fieldOn\((\d+), k\)\) l\.u\[k\] = (.*);$", r"setFields(l, \2, \1);",
                  text, flags=re.M)
    text = re.sub(r"\bvf\[(\d+)\]\.u\[(\d)\]", r"lane<\2>(vf\1)", text)
    text = re.sub(r"\b(efu(?:Sadd|Rsadd|Leng|Rleng|Sum|AtanXy|AtanXz))\(vf\[(\d+)\]\)", r"\1(plain(vf\2))", text)
    text = re.sub(r"\bv([fi])\[(\d+)\]", r"v\1\2", text)
    text = re.sub(r"\b(vu1Lq|vu1Sq|vu1Ilw|vu1Isw)\(io, ", r"\1(mem, ", text)
    text = text.replace("ctx->vu0_clip_flags", "clipFlags").replace("ctx->vu0_i_bits", "iBits")
    if re.search(r"\bv[fi]\[|\.u\[|fieldOn", text):
        raise ValueError(f"{name}: a register the fast form does not know")
    used = {kind: sorted({int(n) for n in re.findall(rf"\bv{kind}(\d+)\b", text)}) for kind in "fi"}
    head = [line.replace("uint32_t cycle = 0, branchTo", "int32_t cycle = 0; uint32_t branchTo")
            .replace("qPending = 0, qReadyAt = 0;", "qPending = 0; int32_t qReadyAt = 0;")
            .replace("pPending = 0, pReadyAt = 0;", "pPending = 0; int32_t pReadyAt = 0;")
            for line in body[:first] if not re.search(r"\*vf = |&acc = |\*vi = ", line)]
    out = head + ["        uint8_t *const mem = io.mem;", "        Vec acc = load(ctx->vu0_acc);",
                  "        uint32_t clipFlags = ctx->vu0_clip_flags, iBits = ctx->vu0_i_bits;"]
    out += [f"        Vec vf{n} = load(ctx->vu0_vf[{n}]);" for n in used["f"]]
    out += [f"        uint32_t vi{n} = ctx->vi[{n}];" for n in used["i"]]
    out += text.split("\n") + body[last:last + 1]
    out += [f"        store(ctx->vu0_vf[{n}], vf{n});" for n in used["f"] if n and re.search(rf"\bvf{n} = ", text)]
    out += [f"        ctx->vi[{n}] = vi{n};" for n in used["i"] if n and re.search(rf"\bvi{n} = ", text)]
    out += ["        store(ctx->vu0_acc, acc);", "        ctx->vu0_clip_flags = clipFlags;", "        ctx->vu0_i_bits = iBits;"]
    return out + body[last + 1:]


def emit_program(name, mem, labels, lines, starts=None):
    """One program as straight-line C++: a label per pair, jumps only at branches (after their delay slot), Q's and P's
    latencies checked where they are read. The arithmetic is flag-free (kuon_vu1.h, fast_*) wherever no flag read sees
    it."""
    size = (max(mem) + 1) * 8
    # Every pair: MSCAL targets are the game's own (0x10, 0x20, ...: a jump table at each image's start, mostly).
    entries = sorted({idx * 8 for idx in mem})
    pairs = translate(mem, entries)
    reached = translate(mem, starts) if starts else pairs  # (the waits and the flags of the whole image, whatever is written out)
    uses_mac = any(p.reads_mac for p in pairs.values())
    uses_p = any(getattr(p, "reads_p", False) or getattr(p, "p_issue", None) or getattr(p, "waitp", False)
                 for p in pairs.values())
    dynamic = any(p.branch and isinstance(p.branch[1], str) for p in pairs.values())
    finals = {pc + 8 for pc, p in pairs.items() if p.end}
    # The MAC flags (and the status flag S, all the status these programs read) are read by FMAND / FMEQ / FSAND from
    # the pipeline 4 pairs back: a read sees the last flag-setting pair at least 4 pairs before it. The fast
    # (flag-free) arithmetic leaves the flags alone, so only the flag-setting pairs a read can see stay exact: from each
    # read, back along every path through the program (fall-throughs, branches after their delay slot, JR to any
    # return point), past the 3 pairs it cannot see, to the first flag-setting pair. A path that reaches an entry
    # with nothing before it sees the flags the last program left (the game does not read them there).
    returns = [q.pc + 16 for q in pairs.values() if getattr(q, "returns", False)]
    preds = {pc: set() for pc in pairs}
    for pc, q in pairs.items():
        prev = pairs.get(pc - 8)
        jumps = prev is not None and prev.branch
        if jumps:
            target = prev.branch[1]
            for t in (returns if isinstance(target, str) else [target]):
                if t in preds:
                    preds[t].add(pc)
        if pc in finals or (jumps and prev.branch[0] == "true"):
            continue
        if pc + 8 in preds:
            preds[pc + 8].add(pc)
    wait = stalls(pairs, preds)
    exact = set()
    if uses_mac:
        writes = lambda q: any("(ctx, " in b for b in q.ubody)
        for pc, q in pairs.items():
            if not q.reads_mac:
                continue
            seen, todo = set(), [(b, 1) for b in preds[pc]]
            while todo:
                at, back = todo.pop()
                if (at, min(back, 4)) in seen:
                    continue
                seen.add((at, min(back, 4)))
                if writes(pairs[at]):  # (nearer than 4 pairs: seen when the pipeline waited between them)
                    exact.add(at)
                    if back >= 4:
                        continue
                todo += [(b, back + 1) for b in preds[at]]
    # The pipeline's slots: a read at cycle c takes slot c & 3, the flags as they were after cycle c - 4 (a pair's, or
    # those of a cycle spent waiting). Only the pairs up to 4 back from a read along every path write the slots; the
    # others' writes were never read (a read sooner after the entry takes the slots' first value, the flags at the call).
    piped, near = set(), set()  # (near: the readers and the pairs up to 3 back, whose waiting cycles are slots too)
    if uses_mac:
        for pc, q in pairs.items():
            if not q.reads_mac:
                continue
            level = {pc}
            for _ in range(4):
                near |= level
                level = {b for at in level for b in preds[at]}
                piped |= level
    reads_status = any(getattr(p, "reads_status", False) for p in pairs.values())
    fast = re.compile(r"\b(add|sub|mul|madd|msub)\(ctx, ")
    convert = re.compile(r"\b(itof|ftoi)\(")  # (kuon_vu1.h's fast_itof / fast_ftoi)
    lines += [f"    uint32_t kuon_vu1_{name}(R5900Context *ctx, Vu1Io &io, uint32_t pc)", "    {",
              "        Vec *vf = ctx->vu0_vf;", "        Vec &acc = ctx->vu0_acc;", "        uint32_t *vi = ctx->vi;",
              "        uint32_t q = ctx->vu0_q_bits, qPending = 0, qReadyAt = 0;", "        bool qWaiting = false;",
              "        uint32_t cycle = 0, branchTo = 0, next = 0;", "        bool branchSet = false;"]
    if uses_p:
        lines += ["        uint32_t pBits = ctx->vu0_p_bits, pPending = 0, pReadyAt = 0;", "        bool pWaiting = false;"]
    if uses_mac:
        lines += ["        uint32_t macPipe[4] = {ctx->vu0_mac, ctx->vu0_mac, ctx->vu0_mac, ctx->vu0_mac};",
                  "        uint32_t statusPipe[4] = {ctx->vu0_status, ctx->vu0_status, ctx->vu0_status, ctx->vu0_status};"]
    lines += ["        switch (pc)", "        {"]
    for e in starts or entries:
        if e in pairs:
            lines.append(f"        case 0x{e:x}u: goto L_{e:x};")
    lines += [f"        default: return any::kuon_vu1_{name}(ctx, io, pc);" if starts else "        default: io.fault = pc; return pc;",
              "        }"]
    if dynamic:
        lines += ["    dispatch:", "        switch (branchTo)", "        {"]
        for pc in sorted(pairs) if not starts else sorted(set(returns) & set(reached)):
            lines.append(f"        case 0x{pc:x}u: goto L_{pc:x};")
        lines += ["        default: io.fault = branchTo; next = branchTo; goto finish;", "        }"]
    commit_in_upper = lambda c: c.startswith("acc") or "= u;" in c or c.startswith("ctx->vu0_clip_flags")
    order = sorted(reached)
    for k, pc in enumerate(order):
        p = pairs[pc]
        lines.append(f"    L_{pc:x}:")
        lines.append("    {")
        if wait[pc]:
            if pc in near:
                lines.append(f"        for (int k = 0; k < {wait[pc]}; ++k, ++cycle) {{ macPipe[cycle & 3] = ctx->vu0_mac; " +
                             ("statusPipe[cycle & 3] = ctx->vu0_status; " if reads_status else "") + "}")
            else:
                lines.append(f"        cycle += {wait[pc]};")
        if p.waitq:
            lines.append("        if (qWaiting) { q = qPending; qWaiting = false; }")
        elif p.reads_q or p.q_issue:
            lines.append("        if (qWaiting && cycle >= qReadyAt) { q = qPending; qWaiting = false; }")
        if getattr(p, "waitp", False):
            lines.append("        if (pWaiting) { pBits = pPending; pWaiting = false; }")
        elif getattr(p, "reads_p", False) or getattr(p, "p_issue", None):
            lines.append("        if (pWaiting && cycle >= pReadyAt) { pBits = pPending; pWaiting = false; }")
        if p.reads_mac:
            lines.append("        const uint32_t macSeen = macPipe[cycle & 3] & 0xFFFFu;")
            if getattr(p, "reads_status", False):
                lines.append("        const uint32_t statusSeen = statusPipe[cycle & 3];")
            lines.append("        (void)macSeen;")
        for b in p.lbody:
            lines.append("        " + b)
        if p.ubody:
            lines.append("        {")
            for b in p.ubody:
                if pc not in exact:
                    if starts:
                        b = re.sub(r"\b(opmula|opmsub)\(", r"fast_\1(", b)
                    b = convert.sub(lambda m: f"fast_{m.group(1)}(", fast.sub(lambda m: f"fast_{m.group(1)}(", b))
                lines.append("            " + b)
            for c in p.commit:
                if commit_in_upper(c):
                    lines.append("            " + c)
            lines.append("        }")
        for c in p.commit:
            if not commit_in_upper(c):
                lines.append("        " + c)
        if p.q_issue:
            lines.append(f"        qPending = qNext; qWaiting = true; qReadyAt = cycle + {p.q_issue};")
        if getattr(p, "p_issue", None):
            lines.append(f"        pPending = pNext; pWaiting = true; pReadyAt = cycle + {p.p_issue};")
        if pc in piped:
            lines.append("        macPipe[cycle & 3] = ctx->vu0_mac;" +
                         (" statusPipe[cycle & 3] = ctx->vu0_status;" if reads_status else ""))
        lines.append("        ++cycle;")
        # This pair is the delay slot of the one before: its branch goes now.
        prev = pairs.get(pc - 8)
        if prev is not None and prev.branch:
            target = prev.branch[1]
            if isinstance(target, str):
                go = "goto dispatch;"
            elif target in pairs:
                go = f"goto L_{target:x};"
            else:  # into another image (a jump table at 0 over this one's start): the runtime goes on there
                go = f"io.fault = 0x{target:x}u; next = 0x{target:x}u; goto finish;"
            lines.append(f"        if (branchSet) {{ branchSet = false; {go} }}")
        if p.branch:
            cond, target = p.branch
            to = target if isinstance(target, str) else f"0x{target:x}u"
            lines.append(f"        branchSet = {cond}; branchTo = {to};" if cond != "true" else f"        branchSet = true; branchTo = {to};")
        if pc in finals:
            lines.append(f"        next = 0x{pc + 8:x}u; goto finish;")
        elif k + 1 >= len(order) or order[k + 1] != pc + 8:
            if pc + 8 in reached:
                lines.append(f"        goto L_{pc + 8:x};")
            else:
                lines.append(f"        io.fault = 0x{pc + 8:x}u; next = 0x{pc + 8:x}u; goto finish;")
        lines.append("    }")
    lines += ["    finish:",
              "        if (qWaiting) q = qPending;",
              "        ctx->vu0_q_bits = q;"]
    if uses_p:
        lines += ["        if (pWaiting) pBits = pPending;", "        ctx->vu0_p_bits = pBits;"]
    lines += ["        io.cycles += cycle;",
              "        return next & 0x3FFFu;",
              "    }", ""]


def main():
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    word, labels = elf(sys.argv[1])
    lines = [
        "// Generated by tools/kuon_vu1_gen.py from SLUS_210.07 (the player's disc): do not edit, never commit.",
        '#include "kuon_vu1_regs.h"',
        '#include "bozo/ops_vu0.h"',
        "",
        "namespace kuon::vu1",
        "{",
        "    namespace any",
        "    {",
        "    using namespace bozo::vu0;",
        "",
    ]
    fast_lines = ["    namespace regs", "    {"]
    table, used, refused = [], {}, []
    for name, mem, entries in images(word, labels):
        if name in used:
            used[name] += 1
            name = f"{name}_{used[name]}"
        else:
            used[name] = 0
        try:
            body = []
            emit_program(name, mem, entries, body)
        except ValueError as e:
            refused.append(f"{name}: {e}")
            continue
        lines += body
        fast_lines += fast_program(name, mem)
        words = ", ".join(f"0x{w:08x}u" for k in range(min(mem), max(mem) + 1) for w in mem.get(k, (0, 0)))
        lines.append(f"    static const uint32_t words_{name}[] = {{{words}}};")
        table.append(f"        {{{min(mem)}u, {max(mem) + 1}u, 0x{program_hash(mem):016x}ull, \"{name}\", regs::kuon_vu1_{name}, any::kuon_vu1_{name}, any::words_{name}}},")
    for r in refused:
        print(f"kuon_vu1_gen: not translated: {r}", file=sys.stderr)
    lines += ["    } // namespace any", ""] + fast_lines + ["    } // namespace regs", ""]
    lines += ["    const Program kPrograms[] = {"] + table + ["    };",
              "    const size_t kProgramCount = sizeof(kPrograms) / sizeof(kPrograms[0]);", "}", ""]
    open(sys.argv[2], "w", newline="\n").write("\n".join(lines))
    print(f"kuon_vu1_gen: {len(table)} programs translated, {len(refused)} refused")
    return 0


if __name__ == "__main__":
    sys.exit(main())
