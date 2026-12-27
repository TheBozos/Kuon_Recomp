"""kuon_play.py: plays Kuon through the headless runner's console (runtime/kuon_console.h).

A library (Game) for route scripts and probes: frames, buttons, the game's own state read from its RAM, the action points
of the room the character is in, moves to them. The places in RAM are described in docs/RECOMP_NOTES.md.
"""
import math
import os
import pathlib
import struct
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUTTONS = {'SELECT': 1, 'L3': 2, 'R3': 4, 'START': 8, 'UP': 0x10, 'RIGHT': 0x20, 'DOWN': 0x40, 'LEFT': 0x80,
           'L2': 0x100, 'R2': 0x200, 'L1': 0x400, 'R1': 0x800, 'TRIANGLE': 0x1000, 'CIRCLE': 0x2000, 'CROSS': 0x4000,
           'SQUARE': 0x8000}
PLAYER = 0x6b2c50
ENEMIES = range(0x6b2e10, 0x6b8590, 0x1c0)
KINDS = {0: 0x6a1450, 1: 0x6a1450 + 0x30 * 0x1c0, 2: 0x6a1450 + 0xa1 * 0x1c0, 7: 0x6a1450 + 0x90 * 0x1c0}


class Ended(Exception):
    """The game's process ended (a fault, or a stop)."""


class Game:
    def __init__(self, state=None, args=(), env=None, exe=None, log=None):
        exe = exe or ROOT / 'build/bozo/kuon-headless.exe'
        command = [str(exe), '--console', '--frames', '0', '--quiet', *args]
        if state:
            command += ['--load-state', str(state)]
        self.log = open(log, 'w', encoding='utf-8') if log else subprocess.DEVNULL
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                  encoding='utf-8', errors='replace', env={**os.environ, **(env or {})}, cwd=ROOT)
        self.lines = []
        self.frame = 0
        self.held = 0
        self.stick = (0x80, 0x80)
        self._frame()

    # ---- the console
    def _answer(self):
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise Ended(f'frame {self.frame}: ' + ' / '.join(self.lines[-12:]))
            line = line.rstrip('\n')
            if line.startswith('> '):
                return line[2:]
            self.lines.append(line)
            del self.lines[:-400]
            if self.log is not subprocess.DEVNULL:
                self.log.write(line + '\n')

    def _frame(self):
        words = self._answer().split()
        self.frame = int(words[1])
        return len(words) > 2

    def send(self, line):
        self.p.stdin.write(line + '\n')
        self.p.stdin.flush()

    def run(self, n=1):
        self.send(f'run {n}')
        self._frame()

    def until(self, n, address, value, mask=0xff):
        self.send(f'runto {n} {address:x} {mask:x} {value:x}')
        return self._frame()

    def pad(self, *names, stick=None):
        self.held = sum(BUTTONS[n] for n in names)
        lx, ly = stick or (0x80, 0x80)
        self.send(f'pad {self.held:x} {lx} {ly}')

    def press(self, *names, hold=4, after=6):
        self.pad(*names)
        self.run(hold)
        self.pad()
        self.run(after)

    def read(self, address, count):
        self.send(f'read {address & 0x1ffffff:x} {count}')
        return bytes.fromhex(self._answer())

    def write(self, address, data):
        self.send(f'write {address & 0x1ffffff:x} {data.hex()}')

    def u8(self, a):
        return self.read(a, 1)[0]

    def u16(self, a):
        return struct.unpack('<H', self.read(a, 2))[0]

    def u32(self, a):
        return struct.unpack('<I', self.read(a, 4))[0]

    def floats(self, a, n):
        return struct.unpack(f'<{n}f', self.read(a, 4 * n))

    def save(self, path):
        self.send(f'save {path}')
        self.run(2)

    def close(self):
        try:
            self.send('quit')
            self.p.wait(20)
        except (OSError, subprocess.TimeoutExpired):
            self.p.kill()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    # ---- the game's state
    @property
    def mode(self):  # 0 play, 1 an event, 2 the Select menu, 3 a cutscene, 4 the board game
        return self.u8(0x3a6415)

    @property
    def room(self):
        return self.u8(0x3a6419)

    @property
    def phase(self):
        return self.u8(0x3a6424)

    @property
    def life(self):
        return struct.unpack('<i', self.read(PLAYER + 0x120, 4))[0]

    @property
    def camera(self):
        return self.u32(0x322474)

    def where(self):
        x, y, z, _, _, turn = self.floats(PLAYER + 0x20, 6)
        return x, y, z, turn

    def flag(self, n):
        return self.u8(0x9b5720 + n // 8) >> (n % 8) & 1

    def flags(self):
        raw = self.read(0x9b5720, 0x200)
        return {i * 8 + b for i, v in enumerate(raw) if v for b in range(8) if v >> b & 1}

    def set_flag(self, n, on=True):
        a = 0x9b5720 + n // 8
        v = self.u8(a)
        self.write(a, bytes([v | 1 << n % 8 if on else v & ~(1 << n % 8)]))

    def items(self):
        raw = self.read(0xa2fcb0, 5 * 0x80)
        out = {}
        table = self.read(0xa30e60, 5 * 0x800)
        for i, v in enumerate(raw):
            if v & 0x7f and i >= 0x80:
                out[struct.unpack_from('<I', table, i * 16)[0]] = v & 0x7f
        return out

    def actions(self):
        """The room's action points: what the character can examine, take or open (0x14dc10)."""
        room = self.u32(0x257f50)
        if not room:
            return []
        count, = struct.unpack('<H', self.read(room + 0x1a, 2))
        at = self.u32(room + 0x54)
        raw = self.read(at, count * 0x50)
        out = []
        for i in range(count):
            o = i * 0x50
            x, y, z = struct.unpack_from('<3f', raw, o)
            turn = struct.unpack_from('<f', raw, o + 0x14)[0]
            par, = struct.unpack_from('<I', raw, o + 0x38)
            p = struct.unpack('<16i', self.read(par, 64)) if par else (0,) * 16
            reach, angle = struct.unpack('<2f', struct.pack('<2i', p[6], p[7]))
            out.append(dict(i=i, at=(x, y, z), turn=turn, id=p[1], kind=p[2], type=p[3], a=p[4], b=p[5], reach=reach,
                            angle=angle, sets=p[8], done=p[9], needs=p[14], raw=p))
        return out

    def object(self, kind, index):
        raw = self.read(KINDS[kind] + index * 0x1c0, 0x40)
        return dict(active=raw[0], hidden=raw[2], at=struct.unpack_from('<3f', raw, 0x20))

    def enemies(self):
        out = []
        for i, a in enumerate(ENEMIES):
            raw = self.read(a, 0x124)
            if raw[0]:
                out.append(dict(i=i, address=a, at=struct.unpack_from('<3f', raw, 0x20), life=struct.unpack_from('<i', raw, 0x120)[0],
                                model=raw[1]))
        return out

    # ---- moves
    def place(self, x, y, z, turn=None):
        self.write(PLAYER + 0x20, struct.pack('<3f', x, y, z))
        self.write(PLAYER + 0x70, struct.pack('<3f', x, y, z))
        if turn is not None:
            self.write(PLAYER + 0x34, struct.pack('<f', math.remainder(turn, 2 * math.pi)))

    def warp(self, room, entry):
        self.send(f'warp {room} {entry}')

    def give(self, item):
        self.send(f'give {item}')

    def cheat(self, health=None, items=None, kills=None):
        for i, on in enumerate((health, items, kills)):
            if on is not None:
                self.send(f'cheat {i} {int(on)}')

    def settle(self, limit=3000, skip=True):
        """Runs until the character is under control in a room; START and CROSS pressed through events when skip."""
        start = self.frame
        quiet = 0
        while self.frame - start < limit:
            busy = self.mode != 0 or self.u8(0x257f80) or self.u8(0x3a6414) or not self.u8(PLAYER)
            quiet = 0 if busy else quiet + 1
            if quiet >= 6:
                return True
            if skip and self.mode in (1, 3):
                self.press('START' if (self.frame // 30) % 2 else 'CROSS', hold=3, after=7)
            else:
                self.run(5)
        return False
