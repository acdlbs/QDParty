"""List file paths in a UE4.27 (pak v11) archive using its full directory index. Read-only."""
import struct, sys

def fstring(b, o):
    n = struct.unpack_from('<i', b, o)[0]; o += 4
    if n == 0:
        return '', o
    if n > 0:
        return b[o:o+n-1].decode('latin-1'), o + n
    n = -n
    return b[o:o+2*n-2].decode('utf-16-le'), o + 2*n

path, out = sys.argv[1], sys.argv[2]
with open(path, 'rb') as f:
    f.seek(-221, 2); foot = f.read(221)
    enc = foot[16]
    magic, ver, ioff, isize = struct.unpack_from('<IiQQ', foot, 17)
    assert magic == 0x5A6F12E1, hex(magic)
    print('version', ver, 'encrypted index', enc)
    if enc:
        sys.exit('index is encrypted')
    f.seek(ioff); idx = f.read(isize)
    mount, o = fstring(idx, 0)
    nentries, seed = struct.unpack_from('<iQ', idx, o); o += 12
    has_ph = struct.unpack_from('<I', idx, o)[0]; o += 4
    if has_ph: o += 36
    has_fd = struct.unpack_from('<I', idx, o)[0]; o += 4
    fdoff, fdsize = struct.unpack_from('<QQ', idx, o)
    print('mount', mount, 'entries', nentries)
    f.seek(fdoff); d = f.read(fdsize)

o = 0
ndirs = struct.unpack_from('<i', d, o)[0]; o += 4
paths = []
for _ in range(ndirs):
    dname, o = fstring(d, o)
    nf = struct.unpack_from('<i', d, o)[0]; o += 4
    for _ in range(nf):
        fname, o = fstring(d, o); o += 4
        paths.append(mount + dname + fname)
paths.sort()
open(out, 'w', encoding='utf-8').write('\n'.join(paths))
print('wrote', len(paths), 'paths')
