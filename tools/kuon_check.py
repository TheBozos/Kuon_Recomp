"""kuon_check.py: the headless route check. Plays a route from the start of the program and compares the game's state,
sampled every 30 frames, with the record beside the route, so a regression shows where it begins.

    python tools/kuon_check.py [route ...] [--record] [--wide 21:9]

A route is scripts/routes/<name>.txt (frame:BUTTON/held frames, separated by commas); its record is <name>.state, one line a
sample: frame, mode, title state, room, phase, life, the character's place, the story flags' checksum. --record writes it
(after a change that is meant to change the play). --wide plays the route with that picture shape: the play must not change.
"""
import argparse
import os
import pathlib
import sys
import zlib

from kuon_play import PLAYER, Ended, Game

ROUTES = pathlib.Path(__file__).resolve().parent.parent / 'scripts/routes'
EVERY, AFTER = 30, 300


def presses(text):
    out = []
    for item in text.replace('\n', ',').split(','):
        if item.strip():
            at, what = item.strip().split(':')
            name, held = what.split('/')
            out.append((int(at), int(at) + int(held), name))
    return out


def sample(g):
    x, y, z = g.floats(PLAYER + 0x20, 3)
    return (f'{g.frame} mode {g.u8(0x3a6415)} title {g.u8(0xa33660):x} room {g.u8(0x3a6419)} phase {g.u8(0x3a6424)} '
            f'life {g.u32(PLAYER + 0x120) & 0xffff} at {x:.2f} {y:.2f} {z:.2f} flags {zlib.crc32(g.read(0x9b5720, 0x200)):08x}')


def play(route, wide):
    keys = presses((ROUTES / f'{route}.txt').read_text())
    end = max(b for _, b, _ in keys) + AFTER
    stops = sorted({f for a, b, _ in keys for f in (a, b)} | set(range(EVERY, end + 1, EVERY)))
    out, held = [], None
    with Game(env={**os.environ, 'KUON_WIDESCREEN': wide or '4:3'}) as g:
        for stop in stops:
            if stop > g.frame:
                g.run(stop - g.frame)
            now = [n for a, b, n in keys if a <= stop < b]
            if now != held:
                g.pad(*now)
                held = now
            if stop % EVERY == 0:
                out.append(sample(g))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument('routes', nargs='*')
    p.add_argument('--record', action='store_true')
    p.add_argument('--wide')
    a = p.parse_args()
    good = True
    for route in a.routes or sorted(f.stem for f in ROUTES.glob('*.txt')):
        kept = ROUTES / f'{route}.state'
        try:
            got = play(route, a.wide)
        except Ended as e:
            print(f'{route}: ENDED: {str(e)[-600:]}')
            good = False
            continue
        if a.record:
            kept.write_text('\n'.join(got) + '\n', newline='\n')
            print(f'{route}: {len(got)} samples recorded; last: {got[-1]}')
            continue
        want = kept.read_text().splitlines()
        for w, h in zip(want, got):
            if w != h:
                print(f'{route}: DIFFERS\n  recorded {w}\n  now      {h}')
                good = False
                break
        else:
            print(f'{route}: same, {len(got)} samples; last: {got[-1]}')
    sys.exit(0 if good else 1)


if __name__ == '__main__':
    main()
