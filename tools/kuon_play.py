"""kuon_play.py: plays Kuon through the headless runner's console (runtime/kuon_console.h).

A library (Game) for route scripts and probes: frames, buttons, the game's own state read from its RAM, the action points
of the room the character is in, moves to them. The places in RAM are described in docs/RECOMP_NOTES.md.
"""
import math
import os
import pathlib
import struct
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUTTONS = {'SELECT': 1, 'L3': 2, 'R3': 4, 'START': 8, 'UP': 0x10, 'RIGHT': 0x20, 'DOWN': 0x40, 'LEFT': 0x80,
           'L2': 0x100, 'R2': 0x200, 'L1': 0x400, 'R1': 0x800, 'TRIANGLE': 0x1000, 'CIRCLE': 0x2000, 'CROSS': 0x4000,
           'SQUARE': 0x8000}
PLAYER = 0x6b2c50
HANDS = 0x8fa560  # the two hands' cards or weapon, 12 bytes each
ENEMIES = range(0x6b2e10, 0x6b8590, 0x1c0)
KINDS = {0: 0x6a1450, 1: 0x6a1450 + 0x30 * 0x1c0, 2: 0x6a1450 + 0xa1 * 0x1c0, 7: 0x6a1450 + 0x90 * 0x1c0}


class Ended(Exception):
    """The game's process ended (a fault, or a stop)."""


class Game:
    def __init__(self, state=None, args=(), env=None, exe=None, log=None, captures=None):
        if captures:
            exe = exe or ROOT / 'build/bozo/kuon.exe'
            pathlib.Path(captures).mkdir(parents=True, exist_ok=True)
            args = ['--hidden', '--no-vsync', '--capture-dir', str(captures), *args]
        exe = exe or os.environ.get('KUON_EXE') or ROOT / 'build/bozo/kuon-headless.exe'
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
                raise Ended(f'frame {self.frame}, code {self.p.wait():#x}: ' + ' / '.join(self.lines[-12:]))
            line = line.rstrip('\n')
            if line.startswith('> '):
                return line[2:]
            if not line:
                continue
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

    def shot(self, name):
        """The frame shown, as name.png in the folder given as captures (the window build, hidden)."""
        self.run(3)
        self.send('shot')
        path = pathlib.Path(self._answer().split(' ', 1)[1])
        for _ in range(200):
            time.sleep(0.02)
            if path.exists() and path.read_bytes()[-8:-4] == b'IEND':
                break
        out = path.parent / f'{name}.png'
        path.replace(out)
        return out

    def save(self, path):
        self.send(f'save {path}')
        self.run(2)

    def load(self, path):
        self.send(f'load {path}')
        self.run(3)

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

    def index(self, kind, ident):
        """An object's place in its kind's list, from the number scripts and action points know it by (0x14eae0)."""
        room = self.u32(0x257f50)
        count, = struct.unpack('<H', self.read(room + 0x10 + 2 * kind, 2))
        raw = self.read(self.u32(room + 0x40 + 4 * kind), count * 0x50)
        for i in range(count):
            par, = struct.unpack_from('<I', raw, i * 0x50 + 0x38)
            if self.u32(par) == ident:
                return i
        return None

    def target(self, a):
        """Where an action point is now and the way it faces (its object's place); None when the object is gone."""
        if a['kind'] not in (1, 2, 7):
            return a['at'], a['turn']
        i = self.index(a['kind'], a['id'])
        if i is None:
            return None
        base = KINDS[a['kind']] + i * 0x1c0
        if not self.u8(base):
            return None
        x, y, z, _, _, turn = self.floats(base + 0x20, 6)
        return (x, y, z), turn

    def usable(self, a):
        return not (a['done'] and self.flag(a['done'])) and not (a['needs'] and not self.flag(a['needs']))

    def in_reach(self, a, at, turn):
        """The game's own test (0x14dc10) at the character's place."""
        x, y, z, facing = self.where()
        dx, dy, dz = at[0] - x, at[1] - y, at[2] - z
        far = math.sqrt(dx * dx + dy * dy + dz * dz)
        if far > a['reach']:
            return False
        heading = math.atan2(-dx, -dz)
        side = abs(math.remainder(turn - heading - math.pi, 2 * math.pi))
        look = abs(math.remainder(facing - heading, 2 * math.pi))
        return side <= math.radians(a['angle']) and (look <= math.pi / 4 or (a['type'] in (1, 2) and far <= 0.2))

    def approach(self, a):
        """The character put in front of an action point, facing it, where the game would let them use it."""
        found = self.target(a)
        if not found:
            return False
        (x, y, z), turn = found
        back = self.where()
        sides = [0.0] + [s * k * math.pi / 8 for k in range(1, 9) for s in (1, -1)]
        for share in (0.6, 0.85, 0.35, 0.1):
            for off in sides:
                if abs(off) > math.radians(a['angle']):
                    continue
                heading = turn + math.pi + off
                d = a['reach'] * share
                px, pz = x + math.sin(heading) * d, z + math.cos(heading) * d
                for py in self.floors(px, pz)[:3]:
                    if math.dist((px, py, pz), (x, y, z)) > a['reach'] and a['reach'] > 0:
                        continue
                    self.place(px, py + 0.02, pz, heading)
                    self.run(3)
                    if self.in_reach(a, (x, y, z), turn):
                        return True
        self.place(*back)
        return False

    def use(self, a):
        """Uses an action point: True when the button was pressed within reach."""
        if not self.usable(a) or not self.approach(a):
            return False
        self.press('CROSS', hold=3, after=3)
        return True

    def use_item(self, item):
        """Opens the menu's Item page and uses an item there. The item is first moved to the head of the game's list."""
        phase = self.phase
        count = self.u16(0xa2ff30 + phase * 10 + 2 * 3)
        at = 0xa2ff50 + phase * 0x500 + 3 * 0x100
        ids = list(struct.unpack(f'<{count}H', self.read(at, 2 * count))) if count else []
        if item not in ids:
            return False
        ids.remove(item)
        self.write(at, struct.pack(f'<{count}H', item, *ids))
        for _ in range(6):  # not while she draws or puts away the weapon
            self.press('SELECT', hold=3, after=60)
            if self.mode == 2:
                break
        else:
            return False
        self.press('RIGHT', hold=3, after=30)
        for _ in range(7):  # the page, its help the first time, the item
            self.press('CROSS', hold=3, after=40)
            if self.mode != 2:
                return True
        self.leave_menu()
        return False

    def leave_menu(self):
        for _ in range(8):
            if self.mode != 2:
                break
            self.press('CIRCLE', hold=3, after=40)

    def beside(self, foe, tries=1):
        """The character next to an enemy, facing it: behind it first, else where there is a floor."""
        x, y, z = self.floats(foe + 0x20, 3)
        turn, = self.floats(foe + 0x34, 1)
        for off in ([0, 1.6, -1.6, 3.1] if tries % 2 else [3.1, 0.8, -0.8, 0]):
            px, pz = x + math.sin(turn + off) * 0.8, z + math.cos(turn + off) * 0.8
            floor = [h for h in self.floors(px, pz) if abs(h - y) < 1.5]
            if floor:
                self.place(px, min(floor, key=lambda h: abs(h - y)) + 0.02, pz, turn + off)
                return True
        return False

    def fight(self, limit=1500):
        """Strikes the enemies one after the other (with the one-hit cheat on) until none is left."""
        start, tries, tried = self.frame, 0, {}
        self.write(HANDS, bytes(24))  # no cards in the hands: the button strikes
        while self.frame - start < limit and self.mode == 0 and self.life > 0:
            foes = [e for e in self.enemies() if e['life'] > 0]
            if not foes:
                return True
            foes.sort(key=lambda e: tried.get(e['i'], 0) // 3)
            if tried.get(foes[0]['i'], 0) >= 9:  # one that lies out of reach
                return False
            tried[foes[0]['i']] = tried.get(foes[0]['i'], 0) + 1
            foe = foes[0]['address']
            tries += 1
            self.press('CROSS', hold=2, after=2)  # an explanation box stops the game until then
            for k in range(9):  # the blow lands some 25 frames after the button; the enemy walks meanwhile
                if self.mode or self.life <= 0 or self.u32(foe + 0x120) != foes[0]['life']:
                    break
                if self.u16(PLAYER + 0x104) < 0x60:  # not held by an enemy
                    self.beside(foe, tries)
                if k == 0:
                    self.press('SQUARE', hold=3, after=1)
                else:
                    self.run(4)
        return False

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

    # ---- the floor
    def mesh(self):
        """The room's solid triangles, from the collision trees of its fixed objects (0x15c190, 0x15bf00)."""
        key = (self.phase, self.room, self.u32(0x322470))
        if getattr(self, '_mesh', (None,))[0] == key:
            return self._mesh[1]
        out = []
        for i in range(0x30):
            raw = self.read(KINDS[0] + i * 0x1c0, 0x40)
            model, = struct.unpack_from('<I', raw, 0xc)
            mesh = self.u32(model + 0x18) if raw[0] and model else 0
            if not mesh:
                continue
            ox, oy, oz = struct.unpack_from('<3f', raw, 0x20)
            turn, = struct.unpack_from('<f', raw, 0x34)
            c, s = math.cos(turn), math.sin(turn)
            parts, at = self.u32(mesh + 0x10), self.u32(mesh + 0x24)
            for part in range(min(parts, 200)):
                head = self.read(at + part * 0x60, 0x60)
                px, py, pz = struct.unpack_from('<3f', head, 0)
                stack, faces = [struct.unpack_from('<I', head, 0x44)[0]], []
                points, = struct.unpack_from('<I', head, 0x4c)
                kinds, = struct.unpack_from('<I', head, 0x5c)
                if not (stack[0] and points and kinds):
                    continue
                kinds = self.read(kinds, 0x400)
                while stack:
                    node = stack.pop()
                    if not node:
                        continue
                    head = self.read(node, 0x10)
                    count, a, b = struct.unpack_from('<H2xII', head)
                    stack += [a, b]
                    data = self.read(node + 0x50, count * 0x14) if count else b''
                    for k in range(count):
                        p, q, r = (struct.unpack_from('<h', data, k * 0x14 + o)[0] for o in (0, 4, 8))
                        if not 0xc8 <= kinds[data[k * 0x14 + 0x12] * 4 + 1] < 0xcc:
                            faces.append((p, q, r))
                if not faces:
                    continue
                most = max(map(max, faces)) + 1
                raw = b''.join(self.read(points + o, min(0x8000, most * 16 - o)) for o in range(0, most * 16, 0x8000))
                v = [struct.unpack_from('<3f', raw, 16 * k) for k in range(most)]
                v = [((x + px) * c + (z + pz) * s + ox, y + py + oy, (z + pz) * c - (x + px) * s + oz) for x, y, z in v]
                out += [(v[p], v[q], v[r]) for p, q, r in faces]
        self._mesh = key, out
        return out

    def floors(self, x, z):
        """The heights of the floors at a place, the nearest to the character's own first."""
        out = set()
        for a, b, c in self.mesh():
            d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
            size = math.hypot(b[0] - a[0], b[2] - a[2]) + math.hypot(c[0] - a[0], c[2] - a[2])
            if abs(d) <= 0.0025 * size * size:
                continue
            u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d
            v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d
            if u >= 0 and v >= 0 and u + v <= 1:
                out.add(round(u * a[1] + v * b[1] + (1 - u - v) * c[1], 2))
        y = self.where()[1]
        return sorted(out, key=lambda h: abs(h - y))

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
            busy = self.mode != 0 or self.u8(0x257f80) or self.u8(0x3a6414) or not self.u8(PLAYER) \
                or self.u32(0x257b60) != self.u32(0x257b68)  # files still read in the background: a cutscene about to start
            quiet = 0 if busy else quiet + 1
            if quiet >= 6:
                return True
            if self.u32(0xa38620):  # a puzzle is open
                self.run(5)
                return False
            if skip and self.mode in (1, 3):
                self.press('START' if (self.frame // 30) % 2 else 'CROSS', hold=3, after=7)
            elif skip and self.mode == 2:  # a writing just taken, shown
                self.press('CIRCLE' if (self.frame // 40) % 2 else 'CROSS', hold=3, after=27)
            else:
                self.run(5)
        return False
