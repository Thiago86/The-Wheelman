#!/usr/bin/env python3
"""Fase 1 automatizada: IPA -> disassembly -> C (lifter) -> compila -> teste diferencial.

uso: build.py <entrada...> [-o saida] [--opt O0|O1] [--jobs N]
  entrada: .ipa, .zip contendo o .ipa, ou as partes .001 .002 ... de um zip dividido.
"""
import argparse, glob, os, plistlib, re, shutil, struct, subprocess, sys, zipfile, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lift  # noqa: E402


def allobj_play(odir, pobjs):
    return sorted(glob.glob(os.path.join(odir, '*.o'))) + pobjs


def stale(obj, deps):
    """True se o .o nao existe ou e mais antigo que alguma dependencia (compilacao incremental)."""
    try:
        t = os.path.getmtime(obj)
    except OSError:
        return True
    return any(os.path.getmtime(d) > t for d in deps if os.path.exists(d))


def file_key(*paths):
    import hashlib
    h = hashlib.sha1()
    for p in paths:
        with open(p, 'rb') as f:
            h.update(f.read())
    return h.hexdigest()


def say(m):
    print('[build] ' + m, flush=True)


def die(m):
    print('[build] ERRO: ' + m, file=sys.stderr)
    sys.exit(1)


def find_tool(names):
    for n in names:
        p = shutil.which(n)
        if p:
            return p
    return None


EXTRA_DIRS = [r'C:\Program Files\LLVM\bin', r'C:\Program Files (x86)\LLVM\bin',
              '/opt/homebrew/opt/llvm/bin', '/usr/local/opt/llvm/bin']


def find_objdump(explicit=None):
    if explicit:
        return explicit
    for d in EXTRA_DIRS:
        for nm in ('llvm-objdump.exe', 'llvm-objdump'):
            p = os.path.join(d, nm)
            if os.path.isfile(p):
                return p
    cands = ['llvm-objdump'] + ['llvm-objdump-%d' % v for v in range(25, 9, -1)] + ['objdump']
    for n in cands:
        p = shutil.which(n)
        if not p:
            continue
        r = subprocess.run([p, '--version'], capture_output=True, text=True)
        if 'LLVM' in (r.stdout + r.stderr):
            return p
    die('llvm-objdump nao encontrado (instale LLVM; no macOS ele ja vem como "objdump").')


def join_parts(inputs, work):
    inputs = sorted(inputs)
    if len(inputs) == 1 and not re.search(r'\.\d{3}$', inputs[0]):
        return inputs[0]
    out = os.path.join(work, 'joined.zip')
    say('juntando %d partes -> %s' % (len(inputs), out))
    with open(out, 'wb') as o:
        for p in inputs:
            with open(p, 'rb') as i:
                shutil.copyfileobj(i, o, 1 << 24)
    return out


def get_ipa(path, work):
    if path.lower().endswith('.ipa'):
        return path
    with zipfile.ZipFile(path) as z:
        ipas = [n for n in z.namelist() if n.lower().endswith('.ipa')]
        if ipas:
            say('extraindo ' + ipas[0])
            z.extract(ipas[0], work)
            return os.path.join(work, ipas[0])
    return path  # o proprio zip ja e um ipa


def extract_app(ipa, work):
    dst = os.path.join(work, 'ipa')
    if os.path.isdir(dst):
        shutil.rmtree(dst)
    say('extraindo IPA (pode levar um minuto)')
    with zipfile.ZipFile(ipa) as z:
        z.extractall(dst)
    apps = glob.glob(os.path.join(dst, 'Payload', '*.app'))
    if not apps:
        die('Payload/*.app nao encontrado no IPA')
    app = apps[0]
    with open(os.path.join(app, 'Info.plist'), 'rb') as f:
        exe = plistlib.load(f)['CFBundleExecutable']
    return os.path.join(app, exe)


def macho_info(path):
    with open(path, 'rb') as f:
        d = f.read(1 << 16)
    magic, cpu, sub, ft, ncmds, sz, fl = struct.unpack('<7I', d[:28])
    if magic != 0xfeedface:
        die('binario nao e Mach-O 32 bits little-endian (fat/arm64 nao suportado nesta fase)')
    if cpu != 12:
        die('cputype %d nao e ARM' % cpu)
    off = 28
    segs = []
    cryptid = 0
    for _ in range(ncmds):
        cmd, cs = struct.unpack('<2I', d[off:off + 8])
        if cmd == 1:
            name = d[off + 8:off + 24].split(b'\0')[0].decode()
            vmaddr, vmsize, fo, fs = struct.unpack('<4I', d[off + 24:off + 40])
            segs.append((name, vmaddr, vmsize, fo, fs))
        elif cmd == 0x21:
            cryptid = struct.unpack('<I', d[off + 16:off + 20])[0]
        off += cs
    return segs, cryptid


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('inputs', nargs='+')
    ap.add_argument('-o', '--out', default='build_out')
    ap.add_argument('--opt', default='O1', help='O0 (compila rapido), O1 (padrao), O2 (mais rapido em jogo)')
    ap.add_argument('--cc', default=None, help='compilador C (clang/gcc)')
    ap.add_argument('--objdump', default=None, help='caminho do llvm-objdump')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    a = ap.parse_args()
    t0 = time.time()
    work = os.path.abspath(a.out)
    os.makedirs(work, exist_ok=True)

    z = join_parts([os.path.abspath(p) for p in a.inputs], work)
    ipa = get_ipa(z, work)
    exe = extract_app(ipa, work)
    segs, cryptid = macho_info(exe)
    if cryptid:
        die('binario ainda esta criptografado (FairPlay); use um IPA decriptado.')
    say('executavel: %s (%d bytes)' % (exe, os.path.getsize(exe)))

    objdump = find_objdump(a.objdump)
    dis = os.path.join(work, 'dis.txt')
    cdir = os.path.join(work, 'lift')
    keyf = os.path.join(work, '.lift_key')
    key = file_key(exe, os.path.join(HERE, 'lift.py'))
    cached = (os.path.isfile(keyf) and open(keyf).read().strip() == key and os.path.isfile(dis)
              and os.path.isfile(os.path.join(cdir, 'report.json')) and glob.glob(os.path.join(cdir, 'gen_*.c')))
    if cached:
        say('disassembly e lifter em cache (binario e lifter inalterados): pulando')
    else:
        say('disassembly com ' + objdump)
        with open(dis, 'wb') as o:
            subprocess.run([objdump, '--macho', '-d', '--triple=armv6', '--mattr=+vfp2', exe],
                           stdout=o, stderr=subprocess.DEVNULL, check=True)
        if os.path.isdir(cdir):
            shutil.rmtree(cdir)
        say('lifter ARM -> C')
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'lift.py'), dis, cdir],
                       stdout=subprocess.DEVNULL, check=True)
        open(keyf, 'w').write(key)
    import json  # noqa
    rep = json.load(open(os.path.join(cdir, 'report.json'), encoding='utf-8'))
    say('funcoes: %d, 100%% traduzidas: %d (%.1f%%); instrucoes: %d/%d (%.2f%%)' % (
        rep['functions'], rep['fully_lifted'], 100 * rep['fully_lifted'] / rep['functions'],
        rep['insns_lifted'], rep['insns'], 100 * rep['insns_lifted'] / rep['insns']))

    cc = a.cc or find_tool(['clang', 'gcc', 'cc'])
    if not cc:
        die('compilador C nao encontrado')
    odir = os.path.join(work, 'obj')
    os.makedirs(odir, exist_ok=True)
    srcs = sorted(glob.glob(os.path.join(cdir, 'gen_*.c'))) + [os.path.join(cdir, 'functable.c')]
    say('compilando %d arquivos C (-%s, %d jobs; so os que mudaram)' % (len(srcs), a.opt, a.jobs))

    optf = os.path.join(odir, '.opt')
    if not (os.path.isfile(optf) and open(optf).read() == a.opt + '|' + cc):
        for old in glob.glob(os.path.join(odir, '*.o')):
            os.remove(old)    # otimizacao/compilador mudou: recompila tudo
    open(optf, 'w').write(a.opt + '|' + cc)
    hdrs = glob.glob(os.path.join(cdir, '*.h'))

    def comp(s):
        o = os.path.join(odir, os.path.basename(s) + '.o')
        if not stale(o, [s] + hdrs):
            return s, 0, ''
        r = subprocess.run([cc, '-c', '-' + a.opt, '-w', '-I', cdir, s, '-o', o], capture_output=True, text=True)
        return s, r.returncode, r.stderr
    fails = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        for s, rc, err in ex.map(comp, srcs):
            if rc:
                fails += 1
                print('  falhou: %s\n%s' % (os.path.basename(s), err[:400]))
    if fails:
        die('%d arquivos nao compilaram' % fails)
    say('compilacao OK (%d arquivos)' % len(srcs))

    # teste diferencial: adler32 em modo ARM vs implementacao de referencia
    funcs, _ = lift.parse(dis)
    cand = [f for f in funcs if f['name'] == '_adler32' and f['ins'] and f['ins'][0][0] < 0x1d9698]
    if not cand:
        say('AVISO: _adler32 (ARM) nao encontrado; teste diferencial pulado')
    else:
        fa = cand[0]['ins'][0][0]
        fn = 'F_%08x' % fa
        gen = next(s for s in srcs if ('void %s(CPU*c)' % fn) in open(s, encoding='utf-8').read())
        txt = open(gen, encoding='utf-8').read()
        i = txt.index('void %s(CPU*c)' % fn)
        j = txt.find('\nvoid F_', i)
        one = os.path.join(work, 'one.c')
        with open(one, 'w', encoding='utf-8', newline='\n') as o:
            o.write('#include "armrt.h"\n' + (txt[i:j] if j > 0 else txt[i:]) + '\n')
        h = os.path.join(work, 'harness.exe' if os.name == 'nt' else 'harness')
        args = [cc, '-O1', '-w', '-I', cdir, '-D', 'FUNC=' + fn, os.path.join(HERE, '..', 'test', 'harness.c'),
                one, '-o', h]
        r = subprocess.run(args, capture_output=True, text=True)
        if r.returncode:
            die('harness nao compilou:\n' + r.stderr[:600])
        sa = []
        for name, vm, vs, fo, fs in segs:
            if fs:
                sa += [str(fo), str(fs), str(vm if fo else vm)]
        # __TEXT comeca no offset 0 e vai para o endereco virtual vmaddr
        r = subprocess.run([h, exe] + sa, capture_output=True, text=True, errors='replace')
        print(r.stdout.strip(), r.stderr.strip())
        if r.returncode:
            die('teste diferencial FALHOU')
        say('teste diferencial OK (%s)' % fn)
    # ---- loader + runtime: executavel de teste no host, roda os inicializadores do jogo ----
    rdir = os.path.join(HERE, '..', 'runtime')
    for old in ('shims_al.c',):   # arquivos removidos em versoes novas (zip por cima nao apaga)
        try:
            os.remove(os.path.join(rdir, old))
        except OSError:
            pass
    say('gerando dados do loader')
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'gen_loader.py'), exe, cdir, rdir], check=True)
    rsrc = sorted(glob.glob(os.path.join(rdir, '*.c'))) + \
           [os.path.join(cdir, 'loader_data.c'), os.path.join(cdir, 'shims_default.c'), os.path.join(cdir, 'fnnames.c')]
    robj = os.path.join(work, 'rt')
    os.makedirs(robj, exist_ok=True)

    rhdrs = glob.glob(os.path.join(rdir, '*.h')) + glob.glob(os.path.join(cdir, '*.h'))

    def rcomp(sf):
        o = os.path.join(robj, os.path.basename(sf) + '.o')
        if not stale(o, [sf] + rhdrs):
            return sf, 0, '', o
        r = subprocess.run([cc, '-c', '-O1', '-w', '-I', cdir, '-I', rdir, sf, '-o', o], capture_output=True, text=True)
        return sf, r.returncode, r.stderr, o
    objs = []
    with ThreadPoolExecutor(a.jobs) as ex:
        for sf, rc, err, o in ex.map(rcomp, rsrc):
            if rc:
                die('runtime nao compilou (%s):\n%s' % (os.path.basename(sf), err[:800]))
            objs.append(o)
    host = os.path.join(work, 'driver_host.exe' if os.name == 'nt' else 'driver_host')
    allobj = sorted(glob.glob(os.path.join(odir, '*.o'))) + objs
    link = None
    hostsys = ['-lwinmm'] if os.name == 'nt' else ['-ldl']
    for libs in (['-lm', '-lpthread'], ['-lm', '-lwinpthread'], ['-lm']):   # pthread e lib separada no mingw
        link = subprocess.run([cc, '-o', host] + allobj + libs + hostsys, capture_output=True, text=True)
        if not link.returncode:
            break
    if link.returncode:
        die('link falhou:\n' + link.stderr[:1500])
    say('executavel de teste gerado: ' + host)
    r = subprocess.run([host, exe], capture_output=True, text=True, errors='replace')
    tail = r.stderr.strip().splitlines()[-3:]
    print('\n'.join('  ' + x for x in tail))
    if r.returncode != 0:
        die('runtime parou (codigo %d). Isso indica o proximo shim a implementar.' % r.returncode)
    say('runtime OK: inicializadores estaticos do jogo executaram')
    # ---- versao jogavel: janela + OpenGL de desktop (nao fatal se falhar) ----
    try:
        pobj = os.path.join(work, 'rt_play'); os.makedirs(pobj, exist_ok=True)
        flags = ['-DRT_REAL_GL', '-DRT_DESKTOP_GL', '-DRT_DISPLAY']

        def pcomp(sf):
            o = os.path.join(pobj, os.path.basename(sf) + '.o')
            if not stale(o, [sf] + rhdrs):
                return sf, 0, '', o
            r = subprocess.run([cc, '-c', '-O1', '-w'] + flags + ['-I', cdir, '-I', rdir, sf, '-o', o], capture_output=True, text=True)
            return sf, r.returncode, r.stderr, o
        pobjs = []
        with ThreadPoolExecutor(a.jobs) as ex:
            for sf, rc, err, o in ex.map(pcomp, rsrc):
                if rc:
                    raise RuntimeError('%s: %s' % (os.path.basename(sf), err[:600]))
                pobjs.append(o)
        play = os.path.join(work, 'driver_play.exe' if os.name == 'nt' else 'driver_play')
        sysl = ['-lgdi32', '-lopengl32', '-luser32', '-lwinmm'] if os.name == 'nt' else ['-lX11', '-ldl']
        pl = None
        for libs in (['-lm', '-lpthread'], ['-lm', '-lwinpthread'], ['-lm']):
            pl = subprocess.run([cc, '-o', play] + allobj_play(odir, pobjs) + libs + sysl, capture_output=True, text=True)
            if not pl.returncode:
                break
        if pl.returncode:
            raise RuntimeError('link: ' + pl.stderr[:800])
        say('versao jogavel gerada: ' + play)
        rel = os.path.relpath(exe, work)
        if os.name == 'nt':
            ffp = os.environ.get('DRIVER_FFMPEG_PATH') or shutil.which('ffmpeg') or ''
            setff = ('set "DRIVER_FFMPEG=%s"\r\n' % ffp) if ffp else ''
            open(os.path.join(work, 'jogar.bat'), 'w').write('@echo off\r\ncd /d "%%~dp0"\r\n' + setff + 'driver_play.exe "%s" --main\r\npause\r\n' % rel.replace('/', '\\'))
        else:
            open(os.path.join(work, 'jogar.sh'), 'w').write('#!/bin/sh\ncd "$(dirname "$0")"\n./driver_play "%s" --main\n' % rel)
        say('para jogar: execute ' + ('jogar.bat' if os.name == 'nt' else 'jogar.sh') + ' dentro de ' + work)
    except Exception as e:
        say('AVISO: versao jogavel (janela) nao foi gerada: %s' % e)
    say('pronto em %.0fs. C gerado em %s' % (time.time() - t0, cdir))


if __name__ == '__main__':
    main()
