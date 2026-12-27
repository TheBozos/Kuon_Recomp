"""kuon_scb.py: the game's event scripts (script/s<room>_<phase>.scb) as text, for finding what makes the story go on.

    python tools/kuon_scb.py <iso> <folder>    writes s<room>_<phase>.txt for each (into a folder outside the repository)

A script is events (0x190 number ... 0x191). A command is u16 argument count, u16 number, then 8 bytes an argument: a kind
byte (0 a constant, 1 a script variable, 2 a local, 3 a flag array, 0x11-0x13 the same by reference), a scope, a u16 type
(4 int, 6 float), the value. 0x192 is a test (count, and / or, the words to skip when false), 0x196 an assignment, 0x197 a
jump, 0x194 / 0x195 the ends of a step.
"""
import pathlib
import re
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
OPS = {0x02: 'call_event', 0x32: 'spawn', 0x34: 'spawn2', 0x64: 'message', 0xb4: 'give', 0xb5: 'count_of', 0xb6: 'take',
       0xb7: 'give2', 0x15e: 'riddle', 0x15f: 'riddle_result', 0x186: 'go_room', 0x28: 'show', 0x2a: 'solid'}
TESTS = ['==', '!=', '>', '<', '>=', '<=']
MATH = ['+', '-', '*', '/', '%', '<<', '>>', '&', '|']


def value(w0, w1):
    kind, scope, typ = w0 & 0xff, w0 >> 8 & 0xff, w0 >> 16
    if kind == 0:
        return f'{struct.unpack("<f", struct.pack("<I", w1))[0]:g}f' if typ == 6 else str(struct.unpack('<i', struct.pack('<I', w1))[0])
    v = w1 if w1 < 0x10000 else hex(w1)
    return {1: 'var', 2: 'loc', 3: 'flag', 0x11: '&var', 0x12: '&loc', 0x13: '&flag'}.get(kind, f'k{kind:x}_') + f'{scope}[{v}]'


def text(data):
    w = struct.unpack(f'<{len(data) // 4}I', data[:len(data) // 4 * 4])
    out, i = [], 1
    while i < len(w):
        at, op, n = i, w[i] >> 16, w[i] & 0xffff
        i += 1
        if op == 0x190:
            line = f'\nevent {n}:'
        elif op == 0x191:
            line = 'end'
        elif op in (0x194, 0x195):
            line = 'together' if op == 0x194 else 'wait'
        elif op == 0x197:
            line = f'goto {i + (n - 0x10000 if n & 0x8000 else n)}'
        elif op == 0x192:
            count, both, skip = n >> 8, n & 0xff, w[i]
            i += 1
            tests = []
            for _ in range(count):
                tests.append(f'{value(w[i], w[i + 1])} {TESTS[w[i + 2]] if w[i + 2] < 6 else "?"} {value(w[i + 3], w[i + 4])}')
                i += 5
            line = f'if {(" and " if both else " or ").join(tests)} else goto {i + skip}'
        elif op == 0x196:
            end, dest, k = i + n, value(w[i], w[i + 1]), i + 2
            line = f'{dest} ='
            while k < end and w[k] & 0xff != 0xff:
                if w[k] & 0xff == 4:
                    line += f' {MATH[w[k] >> 8] if w[k] >> 8 < 9 else "?"}'
                    k += 1
                else:
                    line += ' ' + value(w[k], w[k + 1])
                    k += 2
            i = end
        elif op == 0x19d:
            line, i = f'data {n}', i + n
        else:
            line = f'{OPS.get(op, f"op{op:x}")}(' + ', '.join(value(w[i + 2 * k], w[i + 2 * k + 1]) for k in range(n) if i + 2 * k + 1 < len(w)) + ')'
            i += 2 * n
        out.append((at, line))
    return '\n'.join(f'{at:5} {line}' if not line.startswith('\n') else f'\n{at:5} {line[1:]}' for at, line in out)


def scripts(iso):
    import kuon_bnd
    with open(iso, 'rb') as f:
        for name, _, e in kuon_bnd.walk(kuon_bnd.disc_file(f, 'ALL.BND'), nested=True):
            leaf = name.split(' > ')[-1].replace('\\', '/').split('/')[-1]
            if m := re.fullmatch(r's(\d{4})_(\d)\.scb', leaf):
                yield int(m[1]), int(m[2]), e.read(0, e.size)


if __name__ == '__main__':
    folder = pathlib.Path(sys.argv[2])
    folder.mkdir(parents=True, exist_ok=True)
    for room, phase, data in scripts(sys.argv[1]):
        (folder / f's{room:04d}_{phase}.txt').write_text(text(data) + '\n')
