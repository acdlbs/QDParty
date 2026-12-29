"""Write a .def file for an existing DLL so MSVC's lib.exe can make an import library. Usage: gen_def.py <dll> <out.def>"""
import struct, sys
d = open(sys.argv[1], 'rb').read()
p = struct.unpack_from('<I', d, 0x3C)[0]
n = struct.unpack_from('<H', d, p + 6)[0]
opt = p + 24
so = opt + struct.unpack_from('<H', d, p + 20)[0]
secs = [struct.unpack_from('<8sIIIIIIHHI', d, so + 40 * i) for i in range(n)]
def sec(r):
    for s in secs:
        if s[2] <= r < s[2] + max(s[1], s[3]): return s
def r2o(r):
    s = sec(r); return r - s[2] + s[4]
e = r2o(struct.unpack_from('<I', d, opt + 112)[0])
cnt, funcs, names, ords = (struct.unpack_from('<I', d, e + o)[0] for o in (24, 28, 32, 36))
with open(sys.argv[2], 'w') as f:
    f.write('LIBRARY UE4SS\nEXPORTS\n')
    for i in range(cnt):
        o = r2o(struct.unpack_from('<I', d, r2o(names) + 4 * i)[0])
        nm = d[o:d.index(b'\0', o)].decode('latin-1')
        rva = struct.unpack_from('<I', d, r2o(funcs) + 4 * struct.unpack_from('<H', d, r2o(ords) + 2 * i)[0])[0]
        code = sec(rva)[9] & 0x20000000
        f.write(f'  {nm}{"" if code else " DATA"}\n')
