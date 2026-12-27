"""kuon_bnd.py: read Kuon's .BND archives straight from the disc image (nothing is written unless --out is given).

  python -I tools/kuon_bnd.py <iso> list [--nested] [--match TEXT]     entries of ALL.BND (and of the BNDs inside it)
  python -I tools/kuon_bnd.py <iso> survey                             entries by extension, size and first bytes
  python -I tools/kuon_bnd.py <iso> extract NAME --out FILE            one entry (into an ignored folder: game data)

The format (little endian):
  0x00  "BND\\0"    0x04  u32 version (0xCA)    0x08  u32 archive size    0x0c  u32 entry count
  0x10  entries, 16 bytes each: i32 id, u32 offset, u32 size, u32 name offset (NUL-ended, from the archive's start)
Offsets are from the archive's start, names are bare file names (no folder), nothing is compressed.
The BNDs inside ALL.BND have the same header (version 0xCA or 0xC8) but 12-byte entries without a size:
  i32 id, u32 offset, u32 name offset. An entry ends where the next one (by offset) or the archive ends.
The sound bundles (sq%04d.bnd) share the magic only: u32 size,
count 3, then offset/size pairs of a Sony sound bank (IECS Head/Vagi) and its sequence (IECS Sequ).
"""
import argparse
import collections
import struct


class Window:
    """A byte range of the image, read on demand."""

    def __init__(self, f, base, size):
        self.f, self.base, self.size = f, base, size

    def read(self, offset, count):
        if offset < 0 or offset + count > self.size:
            raise ValueError(f'read outside the entry: {offset:#x}+{count:#x} of {self.size:#x}')
        self.f.seek(self.base + offset)
        return self.f.read(count)

    def sub(self, offset, size):
        if offset + size > self.size:
            raise ValueError(f'entry outside its archive: {offset:#x}+{size:#x} of {self.size:#x}')
        return Window(self.f, self.base + offset, size)


def disc_file(f, name):
    f.seek(16 * 2048)
    root = f.read(2048)[156:190]
    lba, size = struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0]
    f.seek(lba * 2048)
    data, at = f.read(size), 0
    while at < size:
        length = data[at]
        if not length:
            at = (at // 2048 + 1) * 2048
            continue
        record = data[at:at + length]
        if record[33:33 + record[32]].split(b';')[0].decode('latin1').upper() == name.upper():
            return Window(f, struct.unpack_from('<I', record, 2)[0] * 2048, struct.unpack_from('<I', record, 10)[0])
        at += length
    raise SystemExit(f'{name} is not in the disc root')


def text(window, at):
    name = b''
    while at and b'\0' not in name:
        step = min(64, window.size - at - len(name))
        if step <= 0:
            break
        name += window.read(at + len(name), step)
    return name.split(b'\0')[0].decode('shift_jis', 'replace')


def entries(window, inner=False):
    """(id, offset, size, name) of each entry. ALL.BND has 16-byte entries, the BNDs inside it 12-byte ones."""
    magic, version, size, count = struct.unpack('<4sIII', window.read(0, 16))
    if magic != b'BND\0' or version not in (0xCA, 0xC8) or not 0 <= window.size - size < 64:
        raise ValueError(f'not a BND: {magic} {version:#x}, {size:#x} bytes in {window.size:#x}')
    if not inner:
        for ident, offset, length, name_at in struct.iter_unpack('<iIII', window.read(16, 16 * count)):
            yield ident, offset, length, text(window, name_at)
        return
    table = list(struct.iter_unpack('<iII', window.read(16, 12 * count)))
    ends = sorted({offset for _, offset, _ in table} | {size})
    for ident, offset, name_at in table:
        yield ident, offset, ends[ends.index(offset) + 1] - offset, text(window, name_at)


def walk(window, prefix='', nested=True, inner=False):
    for ident, offset, length, name in entries(window, inner):
        entry = window.sub(offset, length)
        yield prefix + name, ident, entry
        if nested and length >= 16:
            magic, version = struct.unpack('<4sI', entry.read(0, 8))
            if magic == b'BND\0' and version in (0xCA, 0xC8):
                yield from walk(entry, prefix + name + ' > ', inner=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('iso')
    parser.add_argument('command', choices=('list', 'survey', 'extract'))
    parser.add_argument('name', nargs='?')
    parser.add_argument('--nested', action='store_true')
    parser.add_argument('--match', default='')
    parser.add_argument('--out')
    args = parser.parse_args()
    with open(args.iso, 'rb') as f:
        archive = disc_file(f, 'ALL.BND')
        if args.command == 'extract':
            if not args.name or not args.out:
                parser.error('extract needs NAME and --out')
            for name, _, entry in walk(archive):
                if name.lower() == args.name.lower():
                    with open(args.out, 'wb') as out:
                        out.write(entry.read(0, entry.size))
                    return
            raise SystemExit(f'{args.name}: no such entry')
        if args.command == 'list':
            for name, ident, entry in walk(archive, nested=args.nested):
                if args.match.lower() in name.lower():
                    print(f'{ident:6d} {entry.base - archive.base:#011x} {entry.size:10d} {name}')
            return
        groups = collections.defaultdict(lambda: [0, 0, collections.Counter(), ''])
        for name, _, entry in walk(archive):
            top = 'inner' if ' > ' in name else 'ALL'
            leaf = name.replace('\\', '/').split('/')[-1]
            group = groups[top, leaf.rsplit('.', 1)[-1].lower() if '.' in leaf else '(none)']
            group[0] += 1
            group[1] += entry.size
            group[2][entry.read(0, min(4, entry.size)).hex()] += 1
            group[3] = group[3] or name
        for (top, ext), (count, size, magics, example) in sorted(groups.items(), key=lambda g: (g[0][0], -g[1][1])):
            print(f'{top:5s} {ext:8s} {count:6d} {size:12d} {dict(magics.most_common(3))} e.g. {example}')


if __name__ == '__main__':
    main()
