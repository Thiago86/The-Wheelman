#!/usr/bin/env python3
"""Gera loader_data.c + shims_default.c a partir do Mach-O e dos shims implementados.

uso: gen_loader.py <Driver binario> <lift_dir> <runtime_dir>
"""
import re, struct, sys, os, glob

DATA_RE = re.compile(r'^(_OBJC_|__objc_|_kCF|_kEAGL|_NS.*Key$|_MPMovie|___CFConstant|___std|___sF|__ZTV|__ZTI|'
                     r'__ZSt4cerr|__ZSt7nothrow|__ZNSs4_Rep20_S_empty_rep_storageE|_environ|_NSErrorFailing)')


def main():
    exe, ldir, rdir = sys.argv[1:4]
    d = open(exe, 'rb').read()
    ncmds = struct.unpack('<I', d[16:20])[0]
    off = 28
    st = dy = None
    segs = []
    sects = []
    entry = 0
    for _ in range(ncmds):
        cmd, cs = struct.unpack('<2I', d[off:off + 8])
        if cmd == 2:
            st = struct.unpack('<6I', d[off:off + 24])
        elif cmd == 0xb:
            dy = struct.unpack('<20I', d[off:off + 80])
        elif cmd == 1:
            name = d[off + 8:off + 24].split(b'\0')[0].decode()
            vm, vs, fo, fs = struct.unpack('<4I', d[off + 24:off + 40])
            nsect = struct.unpack('<I', d[off + 48:off + 52])[0]
            segs.append((name, vm, vs, fo, fs))
            so = off + 56
            for _s in range(nsect):
                sn = d[so:so + 16].split(b'\0')[0].decode()
                saddr, ssize, sofs, salign, sreloff, snreloc, sflags, r1, r2 = struct.unpack('<9I', d[so + 32:so + 68])
                sects.append((sn, saddr, ssize, sflags & 0xff, r1))
                so += 68
        elif cmd == 5:   # LC_UNIXTHREAD: ARM_THREAD_STATE, pc is the 16th register
            entry = struct.unpack('<I', d[off + 16 + 15 * 4:off + 16 + 16 * 4])[0]
        off += cs
    symoff, nsyms, stroff = st[2], st[3], st[4]

    def sym(i):
        sx, t, sect, desc, val = struct.unpack('<IBBHI', d[symoff + 12 * i:symoff + 12 * i + 12])
        return d[stroff + sx:d.index(b'\0', stroff + sx)].decode(), t, sect, desc, val
    iundef, nundef = dy[6], dy[7]
    indoff, nind = dy[14], dy[15]
    extoff, next_ = dy[16], dy[17]
    ind = struct.unpack('<%dI' % nind, d[indoff:indoff + 4 * nind])

    imports = {}       # nome -> indice
    names = []

    def imp(n):
        if n not in imports:
            imports[n] = len(names)
            names.append(n)
        return imports[n]
    for i in range(nundef):
        imp(sym(iundef + i)[0])

    binds = []   # (slot_addr, kind, import_idx or symvalue)
    for sn, addr, size, typ, r1 in sects:
        if typ in (6, 7):   # non-lazy / lazy symbol pointers
            for k in range(size // 4):
                si = ind[r1 + k]
                if si & 0x80000000 or si & 0x40000000:
                    continue
                nm, t, sect, desc, val = sym(si)
                if si >= iundef:
                    binds.append((addr + 4 * k, 1, imp(nm)))
                else:
                    binds.append((addr + 4 * k, 0, val))
    rels = []
    for i in range(next_):
        a, w = struct.unpack('<iI', d[extoff + 8 * i:extoff + 8 * i + 8])
        si = w & 0xffffff
        nm, t, sect, desc, val = sym(si)
        if si >= iundef:
            rels.append((a, 1, imp(nm)))
        else:
            rels.append((a, 0, val))
    inits = []
    for sn, addr, size, typ, r1 in sects:
        if typ == 9:
            for k in range(size // 4):
                fo = None
                for n, vm, vs, f0, fs in segs:
                    if vm <= addr + 4 * k < vm + fs and n != '__PAGEZERO':
                        fo = f0 + addr + 4 * k - vm
                inits.append(struct.unpack('<I', d[fo:fo + 4])[0])

    main_addr = 0
    for i in range(nsyms):
        nm, t, sect, desc, val = sym(i)
        if nm == '_main' and (t & 0xe) == 0xe:
            main_addr = val
    shim_names = set()
    for l in open(os.path.join(ldir, 'shims.h')):
        m = re.match(r'void S_(\S+)\(CPU\*\);', l)
        if m:
            shim_names.add(m.group(1))
    func_imports = [n for n in names if not DATA_RE.match(n)]
    for n in func_imports:
        shim_names.add(n)
    impl = set()
    for f in glob.glob(os.path.join(rdir, '*.c')):
        impl |= set(re.findall(r'(?:SHIM|M1D|M1F|SIMPLE1)\((\w+)[,)]', open(f, encoding='utf-8').read()))

    with open(os.path.join(ldir, 'shims_default.c'), 'w', encoding='utf-8', newline='\n') as o:
        o.write('#include "runtime.h"\n')
        for n in sorted(shim_names - impl):
            o.write('void S_%s(CPU*c){rt_unimplemented(c,"%s");}\n' % (n, n.replace('"', '')))
    with open(os.path.join(ldir, 'loader_data.c'), 'w', encoding='utf-8', newline='\n') as o:
        o.write('#include "runtime.h"\n#include "shims.h"\n')
        for n in func_imports:
            o.write('void S_%s(CPU*);\n' % n)
        o.write('const unsigned ld_entry=0x%x, ld_main_addr=0x%x;\n' % (entry, main_addr))
        o.write('const LdSeg ld_segs[]={%s};\nconst unsigned ld_nsegs=%d;\n' % (
            ','.join('{0x%x,0x%x,0x%x,0x%x}' % (vm, vs, fo, fs) for n, vm, vs, fo, fs in segs if n != '__PAGEZERO'),
            len([1 for s in segs if s[0] != '__PAGEZERO'])))
        o.write('const char*const ld_names[]={%s};\nconst unsigned ld_nnames=%d;\n' % (','.join('"%s"' % n for n in names), len(names)))
        o.write('const unsigned char ld_is_func[]={%s};\n' % ','.join('0' if DATA_RE.match(n) else '1' for n in names))
        o.write('void(*const ld_shim[])(CPU*)={%s};\n' % ','.join(('S_' + n) if not DATA_RE.match(n) else '0' for n in names))
        o.write('const LdBind ld_binds[]={%s};\nconst unsigned ld_nbinds=%d;\n' % (
            ','.join('{0x%x,%d,0x%x}' % b for b in binds) or '{0,0,0}', len(binds)))
        o.write('const LdBind ld_rels[]={%s};\nconst unsigned ld_nrels=%d;\n' % (
            ','.join('{0x%x,%d,0x%x}' % (a & 0xffffffff, k, v) for a, k, v in rels), len(rels)))
        cl = [s for s in sects if s[0] == '__objc_classlist']
        o.write('const unsigned ld_classlist=0x%x, ld_nclasslist=%d;\n' % ((cl[0][1], cl[0][2] // 4) if cl else (0, 0)))
        o.write('const unsigned ld_inits[]={%s};\nconst unsigned ld_ninits=%d;\n' % (','.join('0x%x' % i for i in inits) or '0', len(inits)))
    print('loader: %d imports (%d funcs), %d binds, %d relocs, %d inits, entry 0x%x, shims %d (%d impl, %d default)' % (
        len(names), len(func_imports), len(binds), len(rels), len(inits), entry, len(shim_names), len(shim_names & impl), len(shim_names - impl)))


if __name__ == '__main__':
    main()
