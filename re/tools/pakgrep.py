"""For each .uasset in a (uncompressed) UE4.27 pak, report which of the given names appear in its name table.
Reads entries via the pak's encoded index. Usage: pakgrep.py <pak> <path-filter-regex> <name> [<name> ...]"""
import sys, struct, re, mmap
pak, flt, names = sys.argv[1], re.compile(sys.argv[2]), [n.encode() + b'\0' for n in sys.argv[3:]]
f = open(pak, 'rb'); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
foot = m[-221:]; ioff, isize = struct.unpack_from('<QQ', foot, 25)
idx = m[ioff:ioff+isize]
def fstr(b, o):
    n = struct.unpack_from('<i', b, o)[0]; o += 4
    if n >= 0: return b[o:o+max(n-1, 0)].decode('latin-1'), o+n
    return b[o:o-2*n-2].decode('utf-16-le'), o-2*n
mount, o = fstr(idx, 0); nent = struct.unpack_from('<i', idx, o)[0]; o += 12
if struct.unpack_from('<I', idx, o)[0]: o += 4+36
else: o += 4
o += 4; fdoff, fdsize = struct.unpack_from('<QQ', idx, o); o += 36
encsize = struct.unpack_from('<i', idx, o)[0]; o += 4; enc = idx[o:o+encsize]
def decode(off):
    v = struct.unpack_from('<I', enc, off)[0]; off += 4
    if v & (1 << 31): eoff = struct.unpack_from('<I', enc, off)[0]; off += 4
    else: eoff = struct.unpack_from('<Q', enc, off)[0]; off += 8
    if v & (1 << 30): usz = struct.unpack_from('<I', enc, off)[0]; off += 4
    else: usz = struct.unpack_from('<Q', enc, off)[0]; off += 8
    comp = (v >> 23) & 0x3f
    return eoff, usz, comp
fd = m[fdoff:fdoff+fdsize]; o = 0; nd = struct.unpack_from('<i', fd, o)[0]; o += 4
hits = []
for _ in range(nd):
    dn, o = fstr(fd, o); nf = struct.unpack_from('<i', fd, o)[0]; o += 4
    for _ in range(nf):
        fn, o = fstr(fd, o); eidx = struct.unpack_from('<i', fd, o)[0]; o += 4
        path = mount + dn + fn
        if not path.endswith('.uasset') or not flt.search(path) or eidx < 0: continue
        eoff, usz, comp = decode(eidx)
        if comp: continue
        hdrlen = 53  # FPakEntry serialized header (v11, uncompressed): 8+8+8+4+20+1+4
        data = m[eoff+hdrlen:eoff+hdrlen+usz]
        found = [n[:-1].decode() for n in names if n in data]
        if found: hits.append((path.replace('../../../QueensDomain/Content/', ''), found))
for p, fnd in hits: print(f'{p}: {", ".join(fnd)}')
print(len(hits), 'assets matched')
