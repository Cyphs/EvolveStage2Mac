#!/usr/bin/env python3
"""compare-build.py <repo> <fresh build>: says whether the programs in the repo are what the source builds.

Windows files carry the time they were built and a checksum, so those bytes are left out. Of Mac files only the contents
are compared, not the headers, which name the version of Apple's tools. Another version of the compiler can give different
code from the same source, so a difference is a warning to look at, not an error. For Mac files, where GitHub's compiler
is usually not the one used here, it's only a note."""
import glob, os, struct, sys

def plain(path):
    d = bytearray(open(path, 'rb').read())
    if d[:4] == b'\xcf\xfa\xed\xfe':    # Mac, 64-bit
        found, at = [], 32
        for _ in range(struct.unpack_from('<I', d, 16)[0]):
            command, length = struct.unpack_from('<2I', d, at)
            if command == 0x19:           # a segment with its sections
                for i in range(struct.unpack_from('<I', d, at + 64)[0]):
                    s = at + 72 + 80 * i
                    size, start = struct.unpack_from('<QI', d, s + 40)
                    found.append((bytes(d[s:s + 32]), bytes(d[start:start + size]) if start else size))
            at += length
        return found
    if d[:2] != b'MZ':
        return bytes(d)
    pe = struct.unpack_from('<I', d, 60)[0]
    sections, optional = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
    d[pe + 8:pe + 12] = bytes(4)        # build time
    d[pe + 88:pe + 92] = bytes(4)       # checksum
    exports = struct.unpack_from('<I', d, pe + 24 + 112)[0]
    for i in range(sections):
        size, at, raw_size, raw = struct.unpack_from('<4I', d, pe + 24 + optional + 40 * i + 8)
        if exports and at <= exports < at + size:
            d[raw + exports - at + 4:raw + exports - at + 8] = bytes(4)   # build time again, in the list of exports
    return bytes(d)

repo, fresh = sys.argv[1:3]
names = sorted(os.path.relpath(f, repo) for p in ('bin/*.exe', 'bin/*.dll', 'tests/*.exe', 'metalsharp/*.dylib') for f in glob.glob(os.path.join(repo, p)))
missing = [n for n in names if not os.path.exists(os.path.join(fresh, n))]
for n in names:
    if n in missing:
        print(f'not built  {n}')
    elif plain(os.path.join(repo, n)) == plain(os.path.join(fresh, n)):
        print(f'same       {n}')
    else:
        print(f'DIFFERENT  {n}')
        kind = 'notice' if n.endswith('.dylib') else 'warning'
        print(f'::{kind} file={n}::{n} is not what the source builds here. Was it rebuilt after the last change?')
sys.exit(bool(missing) or not names)
