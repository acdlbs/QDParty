"""Static PE audit: imports (incl. delay), exports, section entropy, embedded PEs, API names in strings."""
import sys, struct, math, re, collections
def audit(path):
    d = open(path, 'rb').read()
    p = struct.unpack_from('<I', d, 0x3c)[0]
    nsec = struct.unpack_from('<H', d, p+6)[0]; osz = struct.unpack_from('<H', d, p+20)[0]
    opt = p+24; dd = opt+112
    secs = []
    for i in range(nsec):
        n, vs, va, rs, ra = struct.unpack_from('<8sIIII', d, opt+osz+40*i)
        secs.append((n.rstrip(b'\0').decode(), va, vs, ra, rs))
    def r2o(rva):
        for n, va, vs, ra, rs in secs:
            if va <= rva < va+max(vs, rs): return rva-va+ra
    def cstr(o): return d[o:d.index(b'\0', o)].decode('latin-1')
    print('=====', path, len(d), 'bytes')
    for n, va, vs, ra, rs in secs:
        blk = d[ra:ra+rs]; c = collections.Counter(blk)
        ent = -sum(v/len(blk)*math.log2(v/len(blk)) for v in c.values()) if blk else 0
        print(f'  section {n:8} raw {rs:8} entropy {ent:.2f}')
    mz = [m.start() for m in re.finditer(rb'MZ', d) if m.start() > 0 and d[m.start()+0x3c:m.start()+0x40] and
          (lambda q: 0 < q < 0x1000 and d[m.start()+q:m.start()+q+4] == b'PE\0\0')(struct.unpack_from('<I', d, m.start()+0x3c)[0] if m.start()+0x40 < len(d) else 0)]
    print('  embedded PE files:', mz)
    def walk(rva, delay):
        o = r2o(rva); out = {}
        while o:
            if delay:
                attrs, name, hmod, iat, int_, *_ = struct.unpack_from('<IIIIIIII', d, o)
                if name == 0: break
                dll, t = cstr(r2o(name)), r2o(int_); o += 32
            else:
                oft, _, _, name, ft = struct.unpack_from('<IIIII', d, o)
                if name == 0: break
                dll, t = cstr(r2o(name)), r2o(oft or ft); o += 20
            fns = []
            while True:
                v = struct.unpack_from('<Q', d, t)[0]
                if v == 0: break
                fns.append('#%d' % (v & 0xffff) if v >> 63 else cstr(r2o(v & 0x7fffffff)+2)); t += 8
            out[dll] = fns
        return out
    irva = struct.unpack_from('<I', d, dd+8)[0]; drva = struct.unpack_from('<I', d, dd+13*8)[0]
    for label, rva, dl in (('import', irva, False), ('delay-import', drva, True)):
        if rva:
            for dll, fns in walk(rva, dl).items():
                print(f'  {label} {dll} ({len(fns)}): {", ".join(fns)}')
    a = d.decode('latin-1')
    names = sorted(set(re.findall(r'\b(SteamAPI_[A-Za-z0-9_]+|SteamInternal_[A-Za-z0-9_]+|Steam[A-Z][A-Za-z]+_v\d+)\b', a)))
    print(f'  Steam API names ({len(names)}):', ', '.join(names))
    apis = sorted(set(re.findall(r'\b([A-Z][a-z]+(?:[A-Z][a-z0-9]+)+(?:A|W|Ex|ExW|ExA)?)\x00', a)))
    print(f'  other API-like strings ({len(apis)}):', ', '.join(apis))
for f in sys.argv[1:]: audit(f)
