"""kuon_explore.py: an auto-player. It examines, takes and opens what a room offers, walks through the places its scripts
wait at, and goes on to the next room, until nothing new happens. Every step that changed the story is printed.

    python tools/kuon_explore.py <iso> <state> <out folder> [steps]

The character is put in front of things rather than walked to them; the game's own tests (reach, facing, flags, areas
crossed) decide what happens. Life is kept full by the cheat.
"""
import math
import pathlib
import re
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import kuon_scb
from kuon_play import KINDS, Ended, Game

STORY = {*range(1, 300), *range(1000, 2048)}  # the story's flags (the others: what a room looks like, sounds, counters)


ROWS = ((8, 9, 10, 11), (4, 5, 6, 7), (0, 1, 2, 3), (0, 4, 8), (1, 5, 9), (2, 6, 10), (3, 7, 11))


def solve_pieces(start):
    """The buttons that put the zodiac's pieces in order, each turning its row or column by one."""
    goal = tuple(range(12))
    seen, queue = {start: None}, [start]
    while queue:
        now, queue = queue, []
        for state in now:
            if state == goal:
                way = []
                while seen[state]:
                    state, b = seen[state]
                    way.append(b)
                return way[::-1]
            for b, row in enumerate(ROWS):
                after = list(state)
                for i, slot in enumerate(row):
                    after[slot] = state[row[i - 1]]
                after = tuple(after)
                if after not in seen:
                    seen[after] = (state, b)
                    queue.append(after)
        if len(seen) > 2000000:
            return []
    return []


class Explorer:
    def __init__(self, game, iso, out):
        self.g, self.out = game, out
        self.scripts = {(r, p): kuon_scb.text(d) for r, p, d in kuon_scb.scripts(iso)}
        self.tried = {}      # (room, what) -> the story's version when last tried
        self.version = 0
        self.last = None
        self.visits = {}
        self.steps = 0
        self.steady, self.losses, self.banned = 0, {}, {}
        self.log = open(out / 'explore.txt', 'a', encoding='utf-8')

    def say(self, *a):
        print(*a, flush=True)
        print(*a, file=self.log, flush=True)

    # ---- the room's cameras: areas whose outline leads to another camera, or another room
    def cameras(self):
        g = self.g
        file = g.u32(0x322470)
        count = g.u16(file + 0xe)
        raw = g.read(g.u32(file + 0x18), count * 0x70)
        out = {}
        for i in range(count):
            o = i * 0x70
            number, areas = struct.unpack_from('<H', raw, o + 0x10)[0], struct.unpack_from('<H', raw, o + 0x1a)[0]
            at, = struct.unpack_from('<I', raw, o + 0x4c)
            data = g.read(at, areas * 0x40) if areas else b''
            out[number] = [dict(room=r, camera=c, polygons=n, index=ix, points=p) for k in range(areas)
                           for r, c, n in [struct.unpack_from('<3H', data, k * 0x40 + 0x22)]
                           for ix, p in [struct.unpack_from('<2I', data, k * 0x40 + 0x28)]]
        return out

    def cross(self, area):
        """The character moved across an area's outline, one side then the other, until the camera or the room changes."""
        g = self.g
        room, camera = g.room, g.camera
        at = area['index']
        for _ in range(area['polygons']):
            n = g.u32(at + 4)
            idx = struct.unpack(f'<{n}I', g.read(at + 8, 4 * n))
            at += 4 + 4 * n
            if n < 3:
                continue
            pts = [struct.unpack('<3f', g.read(area['points'] + 16 * i, 12)) for i in idx[:12]]
            c = [sum(p[k] for p in pts) / len(pts) for k in range(3)]
            u, v = [pts[1][k] - pts[0][k] for k in range(3)], [pts[2][k] - pts[0][k] for k in range(3)]
            nx, nz = u[1] * v[2] - u[2] * v[1], u[0] * v[1] - u[1] * v[0]
            size = math.hypot(nx, nz)
            if size < 1e-6:
                continue
            nx, nz = nx / size, nz / size
            for side in (1, -1):
                a = (c[0] + nx * side * 0.4, c[1] + 0.5, c[2] + nz * side * 0.4)
                b = (c[0] - nx * side * 0.4, c[1] + 0.5, c[2] - nz * side * 0.4)
                low, high = min(p[1] for p in pts) - 1.5, max(p[1] for p in pts) + 0.5
                floor = [h for h in g.floors(b[0], b[2]) if low < h < high]
                if floor:
                    a, b = (a[0], floor[0], a[2]), (b[0], floor[0], b[2])
                g.place(*a, math.atan2(b[0] - a[0], b[2] - a[2]))
                g.write(0x6b2c50 + 0x20, struct.pack('<3f', *b))
                for _ in range(4):
                    g.run(1)
                    if g.u8(0x257f80) or g.room != room or g.u8(0x3a6414):
                        return 'room'
                    if g.camera != camera:
                        return 'camera'
                if g.mode != 0:
                    return 'event'
        return None

    def go(self, room, camera):
        """Through the room's cameras to the exit that leads to the room's camera; True when the room changed."""
        g = self.g
        cams = self.cameras()
        start = g.camera
        way, queue = {start: None}, [start]
        goal = None
        while queue and goal is None:
            c = queue.pop(0)
            for a in cams.get(c, []):
                if a['room'] not in (0xffff, g.room):
                    if (a['room'], a['camera']) == (room, camera):
                        goal = (c, a)
                        break
                elif a['camera'] not in way and a['camera'] in cams:
                    way[a['camera']] = (c, a)
                    queue.append(a['camera'])
        if goal is None:
            return False
        path = [goal[1]]
        c = goal[0]
        while way[c]:
            c, a = way[c]
            path.append(a)
        before = g.room
        for a in reversed(path):
            result = self.cross(a)
            if result == 'room':
                for _ in range(300):
                    g.run(2)
                    if g.room != before:
                        return True
                return g.room != before
            if result == 'event':
                self.settle()
                return g.room != before
        return False

    def face_enemies(self):
        """To a camera that draws the part of the room an enemy stands on: until then the game lets no blow reach it (0x15f580)."""
        g = self.g
        for e in g.enemies():
            area = (g.u32(e['address'] + 0x138) - KINDS[0]) // 0x1c0
            if e['life'] <= 0 or not g.u8(e['address'] + 3) or not 0 <= area < 0x20:
                continue
            cams = self.cameras()
            good = {c for c in cams if not g.u8(0x322470 + c * 0x30 + area + 0x10)}
            way, queue, goal = {g.camera: None}, [g.camera], None
            while queue and goal is None:
                c = queue.pop(0)
                if c in good:
                    goal = c
                for a in cams.get(c, []):
                    if a['room'] in (0xffff, g.room) and a['camera'] not in way and a['camera'] in cams:
                        way[a['camera']] = (c, a)
                        queue.append(a['camera'])
            path = []
            while goal is not None and way[goal]:
                goal, a = way[goal]
                path.append(a)
            for a in reversed(path):
                if self.cross(a) != 'camera':
                    return

    def exits(self):
        room, there = self.g.room, {r for r, _ in self.scripts}  # room 5 has an exit to a room 7 the disc lacks
        return sorted({(a['room'], a['camera']) for areas in self.cameras().values() for a in areas
                       if a['room'] != room and a['room'] in there})

    # ---- the places the room's scripts wait at
    def triggers(self):
        t = self.scripts.get((self.g.room, self.g.phase), '')
        n = r'(-?[\d.]+(?:e-?\d+)?)f'
        out = [('rect', *map(float, m)) for m in re.findall(rf'op15\(0, {n}, {n}, {n}, {n},', t)]
        out += [('circle', *map(float, m)) for m in re.findall(rf'op14\(0, {n}, {n}, {n},', t)]
        return sorted(set(out))

    def stand(self, t):
        g = self.g
        x, z = ((t[1] + t[3]) / 2, (t[2] + t[4]) / 2) if t[0] == 'rect' else (t[1], t[2])
        for y in g.floors(x, z)[:1]:
            g.place(x, y + 0.02, z)
        g.run(12)

    # ---- the three puzzles ([a38624] which one, [a38620] 5 waits for a button, 6 moves, 7 leaves)
    def puzzle(self):
        g = self.g
        which = g.u32(0xa38624)
        self.say('   puzzle', which)
        order = None
        for _ in range(4000):
            state = g.u32(0xa38620)
            if state in (0, 7):
                break
            if state == 4:        # the help's pages
                g.press('CROSS')
                continue
            if state != 5:
                g.run(2)
                continue
            before = g.read(0xa38640, 0x40)
            if which == 1:    # rings: the outer one to the middle one, both to the inner one, all to the top
                ring, middle, inner = before[0:3]
                wrong = before[6] and ring != middle or before[7] and middle != inner
                aim = 0 if before[7] else inner if before[6] else middle
                button = 'CIRCLE' if wrong else 'CROSS' if ring == aim else 'RIGHT'
            elif which == 2:  # three dolls in the order 0, 2, 1
                want = [w for w, taken in zip((0, 2, 1), before[0xc:0xf]) if taken > 2]
                if not want:
                    g.run(2)
                    continue
                button = 'CROSS' if before[0xf] == want[0] else 'RIGHT'
            else:             # twelve pieces, seven buttons that turn a row or a column
                if order is None:
                    order = solve_pieces(tuple(before[0x1c:0x28]))
                    self.say('   pieces', order)
                if not order:
                    g.run(2)
                    continue
                button = 'CROSS' if before[0x18] == order[0] else 'RIGHT'
                if button == 'CROSS':
                    order.pop(0)
            g.press(button, hold=2, after=4)
        for _ in range(100):
            if not g.u32(0xa38620):
                break
            g.run(5)
        self.say('   result', g.u32(0xa3862c))

    # ---- the story
    def settle(self):
        opened = 0
        for _ in range(40):
            ok = self.g.settle(150)
            if ok:
                return True
            if self.g.u32(0xa38620) == 5:
                self.puzzle()
                opened += 1
                if opened == 1 and self.g.u32(0xa38624) == 2:  # the shrine wants its three disks and three spikes
                    for item in (12018, 12019, 12020, 14028, 14028, 14028):
                        self.g.give(item)
                if opened >= 3:  # asked to open it again: no
                    self.g.press('RIGHT')
                    self.g.press('CROSS')
        if not ok:
            self.say('   stays busy: mode', self.g.mode, 'room', self.g.room, 'frame', self.g.frame)
            self.g.save(self.out / f'busy{self.steps}.state')
        return ok

    def changes(self, what):
        """What the last step changed in the story and the inventory, printed."""
        g = self.g
        now = ({f for f in g.flags() if f in STORY}, g.items(), g.phase)
        if self.last is None:
            self.last = now
            return False
        new, gone = sorted(now[0] - self.last[0]), sorted(self.last[0] - now[0])
        items = {k: v - self.last[1].get(k, 0) for k, v in now[1].items() if v != self.last[1].get(k, 0)}
        items.update({k: -v for k, v in self.last[1].items() if k not in now[1]})
        phase = now[2] != self.last[2]
        self.last = now
        if new or gone or items or phase:
            self.say(f'{self.steps:4} f{g.frame} room {g.room} {what}: flags +{new} -{gone} items {items}' + (f' phase {now[2]}' if phase else ''))
        if new or items or phase:
            self.version += 1
            return True
        return False

    def attempt(self, key, what, action):
        self.tried[key] = self.version
        self.steps += 1
        action()
        self.settle()
        if self.gone():
            self.say(f'{self.steps:4} f{self.g.frame} {what}: lost')
            self.tried[key] = 10**9
            return False
        return self.changes(what)

    def step(self):
        """One step: something not tried since the story last changed, here first, then in another room. False: none left."""
        g = self.g
        room = g.room
        if any(e['life'] > 0 for e in g.enemies()) and self.tried.get((room, 'f'), 0) < 3:
            self.tried[room, 'f'] = self.tried.get((room, 'f'), 0) + 1
            self.face_enemies()
            won = g.mode == 0 and g.fight()
            self.say(f'{self.steps:4} f{g.frame} room {room} fight', 'won' if won else 'not won', [(e['model'], e['life']) for e in g.enemies()])
            self.settle()
            self.changes('fight')
        for a in g.actions():
            key = (room, 'a', a['i'], a['type'], a['a'])
            if a['type'] in (0, 1, 2, 3, 4) and self.tried.get(key, -1) < self.version - (0 if a['type'] != 0 else 10**6) and g.usable(a):
                if a['type'] == 0 and key in self.tried:
                    continue
                self.attempt(key, f'action {a["i"]} type {a["type"]} {a["a"]}', lambda: g.use(a))
                return True
        have = g.items()
        for a in g.actions():
            key = (room, 'u', a['i'], a['b'])
            if a['b'] in have and a['b'] >= 10000 and a['type'] not in (0, 1) and self.tried.get(key, -1) < self.version and g.usable(a):
                self.attempt(key, f'item {a["b"]} on {a["i"]}', lambda: g.approach(a) and g.use_item(a['b']))
                return True
        for t in self.triggers():
            key = (room, 't', t)
            if self.tried.get(key, -1) < self.version:
                self.attempt(key, f'trigger {t}', lambda: self.stand(t))
                return True
        ways = [(self.visits.get(e[0], 0), self.tried.get((room, 'x', e), -1), e) for e in self.exits()]
        for _, _, e in sorted(ways):
            key = (room, 'x', e)
            if self.tried.get(key, -1) == self.version and self.visits.get(e[0], 0) > 12:
                continue
            self.tried[key] = self.version
            self.steps += 1
            if self.version < self.banned.get(e[0], 0):
                continue
            g.save(self.out / 'before.state')
            self.go(*e)
            self.settle()
            if g.room != room:
                self.visits[g.room] = self.visits.get(g.room, 0) + 1
                self.tried.pop((g.room, 'f'), None)
                self.changes(f'from {room}')
                return True
        return self.jump()

    def jump(self):
        """No way on from here: the cheat's warp to the room seen least, the save points' and dead ends' included."""
        g = self.g
        rooms = sorted((self.visits.get(r, 0), r) for r, p in self.scripts if p == g.phase and r != g.room and self.version >= self.banned.get(r, 0))
        for seen, r in rooms:
            if self.tried.get(('w', r), -1) == self.version:
                continue
            self.tried['w', r] = self.version
            self.steps += 1
            g.save(self.out / 'before.state')
            here = g.room
            g.warp(r, 0)
            g.run(240)
            self.settle()
            if g.room != here:
                self.visits[g.room] = self.visits.get(g.room, 0) + 1
                self.tried.pop((g.room, 'f'), None)
                self.say(f'{self.steps:4} f{g.frame} jumped {here} > {g.room}')
                self.changes(f'jump from {here}')
                return True
        return False

    def gone(self):
        g = self.g
        x, y, z, _ = g.where()
        return g.life <= 0 or (x, y, z) == (0, 0, 0) or y < -60

    def lost(self):
        """The character died or fell out of the room: back to the last step that brought something."""
        g = self.g
        if not self.gone():
            return False
        x, y, z, _ = g.where()
        self.say(f'{self.steps:4} f{g.frame} room {g.room} lost: life {g.life} at {x:.1f} {y:.1f} {z:.1f}; back')
        self.steps += 1
        room = self.steady
        self.losses[room] = self.losses.get(room, 0) + 1
        out = self.losses[room] >= 2 and (self.out / 'before.state').exists()
        if out:  # a deadly room: back out of it, and round it for a while
            self.losses[room] = 0
            self.banned[room] = self.version + 12
            self.say(f'     room {room} is left alone for now')
        g.load(self.out / ('before.state' if out else 'now.state'))
        g.cheat(health=1, items=1, kills=1)
        self.settle()
        self.last = None
        self.changes('')
        return True

    def play(self, steps):
        g = self.g
        g.cheat(health=1, items=1, kills=1)
        self.settle()
        self.changes('')
        g.save(self.out / 'now.state')
        while self.steps < steps:
            version = self.version
            if self.lost():
                continue
            self.steady = g.room
            if not self.step():
                self.say('nothing left to try', 'room', g.room)
                return
            if self.version != version and not self.lost():
                g.save(self.out / 'now.state')
            if self.version != version and self.version % 5 == 0:
                g.save(self.out / f'v{self.version:03}.state')
            if self.version != version:
                self.quiet = self.steps
        self.say('steps used up: room', g.room, 'visits', self.visits)


if __name__ == '__main__':
    out = pathlib.Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    game = Game(sys.argv[2], log=out / 'game.txt')
    e = Explorer(game, sys.argv[1], out)
    try:
        e.play(int(sys.argv[4]) if len(sys.argv) > 4 else 300)
        game.save(out / 'last.state')
    except Ended as x:
        e.say('ENDED', str(x)[-1500:])
    finally:
        game.close()
