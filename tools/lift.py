#!/usr/bin/env python3
"""Prototype static recompiler: ARMv6 (ARM mode + VFP) -> C, from llvm-objdump text.

Usage: lift.py dis.txt outdir
Emits outdir/armrt.h (runtime), outdir/funcs.h, outdir/gen_NNN.c, outdir/functable.c,
outdir/shims.h (imports the compat layer must implement) and outdir/report.json.
"""
import re, sys, os, json, collections

COND = {'eq': 'c->Z', 'ne': '!c->Z', 'cs': 'c->C', 'hs': 'c->C', 'cc': '!c->C', 'lo': '!c->C',
        'mi': 'c->N', 'pl': '!c->N', 'vs': 'c->V', 'vc': '!c->V', 'hi': '(c->C&&!c->Z)',
        'ls': '(!c->C||c->Z)', 'ge': '(c->N==c->V)', 'lt': '(c->N!=c->V)',
        'gt': '(!c->Z&&c->N==c->V)', 'le': '(c->Z||c->N!=c->V)'}
CONDS = list(COND)
REGN = {'sp': 13, 'lr': 14, 'pc': 15, 'ip': 12, 'fp': 11, 'sb': 9, 'sl': 10}
for i in range(16):
    REGN['r%d' % i] = i

DP = ['and', 'eor', 'sub', 'rsb', 'add', 'adc', 'sbc', 'rsc', 'tst', 'teq', 'cmp', 'cmn',
      'orr', 'mov', 'bic', 'mvn']
SHIFTS = ['lsl', 'lsr', 'asr', 'ror', 'rrx']
MULS = ['mul', 'mla', 'smull', 'umull', 'smlal', 'umlal', 'smulbb', 'smlabb']
LSOPS = ['ldrsb', 'ldrsh', 'ldrb', 'ldrh', 'ldrd', 'ldr', 'strb', 'strh', 'strd', 'str']
EXT = ['uxtab', 'uxtah', 'sxtab', 'sxtah', 'uxtb', 'uxth', 'sxtb', 'sxth']
MISC = ['clz', 'rev', 'rev16', 'revsh', 'nop', 'svc', 'push', 'pop', 'blx', 'bl', 'bx', 'b']
# (base, allows_s)
BASES = ([(b, True) for b in DP + SHIFTS + MULS] + [(b, False) for b in LSOPS + EXT + MISC])
BASES.sort(key=lambda x: -len(x[0]))


class Unsupported(Exception):
    pass


def decode_mn(m):
    mm = re.fullmatch(r'(ldm|stm)(ia|ib|da|db|fd|ea|fa|ed)?(' + '|'.join(CONDS) + r')?', m)
    if mm:
        return mm.group(1), mm.group(2) or 'ia', False, mm.group(3)
    for base, alls in BASES:
        if m.startswith(base):
            rest = m[len(base):]
            if rest == '':
                return base, None, False, None
            if rest in CONDS:
                return base, None, False, rest
            if alls:
                if rest == 's':
                    return base, None, True, None
                if rest[0] == 's' and rest[1:] in CONDS:
                    return base, None, True, rest[1:]
                if rest[-1] == 's' and rest[:-1] in CONDS:
                    return base, None, True, rest[:-1]
    raise Unsupported('mn:' + m)


def split_ops(s):
    out = []
    d = 0
    cur = ''
    for ch in s:
        if ch in '[{':
            d += 1
        if ch in ']}':
            d -= 1
        if ch == ',' and d == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def rn(tok):
    tok = tok.strip().lstrip('-+')
    if tok not in REGN:
        raise Unsupported('reg:' + tok)
    return REGN[tok]


def R(tok, addr):
    n = rn(tok)
    return '%du' % ((addr + 8) & 0xffffffff) if n == 15 else 'c->r[%d]' % n


def imm(tok):
    v = int(tok.strip()[1:], 0)
    return v & 0xffffffff


def op2(ops, addr, carry=False):
    """returns (value expr, carry expr or None)."""
    first = ops[0]
    if first.startswith('#'):
        return '0x%xu' % imm(first), None
    v = R(first, addr)
    if len(ops) == 1:
        return v, None
    sh = ops[1].split()
    kind = sh[0]
    if kind == 'rrx':
        return '((%s>>1)|(c->C<<31))' % v, '(%s&1)' % v
    amt = sh[1]
    if amt.startswith('#'):
        n = int(amt[1:], 0)
        if kind == 'lsl':
            return ('(%s<<%d)' % (v, n), '((%s>>%d)&1)' % (v, 32 - n)) if n else (v, None)
        if kind == 'lsr':
            if n >= 32:
                return '0u', '(%s>>31)' % v
            return '(%s>>%d)' % (v, n), '((%s>>%d)&1)' % (v, n - 1)
        if kind == 'asr':
            n = min(n, 32)
            if n == 32:
                return '((uint32_t)((int32_t)%s>>31))' % v, '(%s>>31)' % v
            return '((uint32_t)((int32_t)%s>>%d))' % (v, n), '((%s>>%d)&1)' % (v, n - 1)
        if kind == 'ror':
            return 'ror32(%s,%d)' % (v, n), '((%s>>%d)&1)' % (v, n - 1)
    else:
        s = R(amt, addr)
        fn = {'lsl': 'shl_r', 'lsr': 'shr_r', 'asr': 'sar_r', 'ror': 'ror_r'}[kind]
        return '%s(%s,%s)' % (fn, v, s), None
    raise Unsupported('shift:' + ops[1])


def setnz(res):
    return 'c->N=(%s)>>31;c->Z=((%s)==0);' % (res, res)


def tr_dp(base, S, ops, addr):
    if base in SHIFTS:
        # alias of mov rd, rm, <shift>
        if base == 'rrx':
            ops = [ops[0], ops[1], 'rrx']
            ops2 = [ops[1], 'rrx']
        else:
            ops2 = [ops[1], '%s %s' % (base, ops[2])]
        rd = ops[0]
        v, cy = op2(ops2, addr)
        st = ['uint32_t t=%s;' % v]
        if S:
            if cy:
                st.append('c->C=%s;' % cy)
            st.append(setnz('t'))
        return write_rd(rd, 't', st, addr)
    if base in ('tst', 'teq', 'cmp', 'cmn'):
        a = R(ops[0], addr)
        b, cy = op2(ops[1:], addr)
        if base == 'cmp':
            return ['(void)add_f(c,%s,~(%s),1,1);' % (a, b)]
        if base == 'cmn':
            return ['(void)add_f(c,%s,%s,0,1);' % (a, b)]
        e = '%s&%s' % (a, b) if base == 'tst' else '%s^%s' % (a, b)
        st = ['uint32_t t=%s;' % e]
        if cy:
            st.append('c->C=%s;' % cy)
        st.append(setnz('t'))
        return ['{'] + st + ['}']
    if base in ('mov', 'mvn'):
        rd = ops[0]
        v, cy = op2(ops[1:], addr)
        e = v if base == 'mov' else '~(%s)' % v
        st = ['uint32_t t=%s;' % e]
        if S:
            if cy:
                st.append('c->C=%s;' % cy)
            st.append(setnz('t'))
        return write_rd(rd, 't', st, addr)
    # 3-operand forms; LLVM may print 2-operand form (rd == rn)
    if len(ops) >= 3 and (not ops[1].startswith('#')) and ops[1] in REGN:
        rd, rnn, rest = ops[0], ops[1], ops[2:]
    else:
        rd, rnn, rest = ops[0], ops[0], ops[1:]
    a = R(rnn, addr)
    b, cy = op2(rest, addr)
    s = '1' if S else '0'
    if base == 'add':
        e = 'add_f(c,%s,%s,0,%s)' % (a, b, s)
    elif base == 'adc':
        e = 'add_f(c,%s,%s,c->C,%s)' % (a, b, s)
    elif base == 'sub':
        e = 'add_f(c,%s,~(%s),1,%s)' % (a, b, s)
    elif base == 'sbc':
        e = 'add_f(c,%s,~(%s),c->C,%s)' % (a, b, s)
    elif base == 'rsb':
        e = 'add_f(c,%s,~(%s),1,%s)' % (b, a, s)
    elif base == 'rsc':
        e = 'add_f(c,%s,~(%s),c->C,%s)' % (b, a, s)
    else:
        op = {'and': '&', 'orr': '|', 'eor': '^'}.get(base)
        if base == 'bic':
            e = '%s&~(%s)' % (a, b)
        else:
            e = '%s%s%s' % (a, op, b)
        st = ['uint32_t t=%s;' % e]
        if S:
            if cy:
                st.append('c->C=%s;' % cy)
            st.append(setnz('t'))
        return write_rd(rd, 't', st, addr)
    return write_rd(rd, 't', ['uint32_t t=%s;' % e], addr)


SRC_PC = False


def write_rd(rd, val, pre, addr):
    n = rn(rd)
    if n == 15:
        # mov pc, lr  -> return ; others unsupported
        loc = 'uint32_t v=t; LOCAL_DISPATCH(v);' if SRC_PC else ''
        return ['{'] + pre + ['if(t==c->r[14]){return;}', loc, 'int _cl=(c->r[14]==0x%xu);ind_call(c,t);if(!_cl)return;' % (addr + 4), '}']
    return ['{'] + pre + ['c->r[%d]=%s;' % (n, val), '}']


def ea_parse(ops, idx, addr):
    """Returns (setup_lines, ea_expr, writeback_lines)."""
    t = ops[idx]
    wb = t.endswith('!')
    inner = t.rstrip('!')[1:-1]
    parts = split_ops(inner)
    n = rn(parts[0])
    base = R(parts[0], addr)
    post = len(ops) > idx + 1
    offp = ops[idx + 1:] if post else parts[1:]
    if not offp:
        return [], base, []
    sign = '+'
    if offp[0].startswith('#'):
        v = int(offp[0][1:], 0)
        off = '0x%xu' % (v & 0xffffffff)
        if v < 0:
            sign = '+'
    else:
        if offp[0].startswith('-'):
            sign = '-'
        r = R(offp[0].lstrip('-+'), addr)
        if len(offp) > 1:
            off, _ = op2([offp[0].lstrip('-+'), offp[1]], addr)
        else:
            off = r
    full = '(%s%s%s)' % (base, sign, off)
    if post:
        return ['uint32_t ea=%s;' % base], 'ea', ['c->r[%d]=%s;' % (n, full)]
    if wb:
        return ['uint32_t ea=%s;' % full], 'ea', ['c->r[%d]=ea;' % n]
    return ['uint32_t ea=%s;' % full], 'ea', []


def tr_ls(base, ops, addr):
    load = base.startswith('ldr')
    if base in ('ldrd', 'strd'):
        rd = ops[0]
        idx = 2
        n0 = rn(rd)
        setup, ea, wbl = ea_parse(ops, idx, addr)
        if load:
            return ['{'] + setup + ['uint32_t a=L32(%s),b=L32(%s+4);' % (ea, ea)] + wbl + \
                   ['c->r[%d]=a;c->r[%d]=b;' % (n0, n0 + 1), '}']
        return ['{'] + setup + ['S32(%s,c->r[%d]);S32(%s+4,c->r[%d]);' % (ea, n0, ea, n0 + 1)] + wbl + ['}']
    rd = ops[0]
    n0 = rn(rd)
    setup, ea, wbl = ea_parse(ops, 1, addr)
    ld = {'ldr': 'L32', 'ldrb': 'L8', 'ldrh': 'L16', 'ldrsb': 'LS8', 'ldrsh': 'LS16'}
    st = {'str': 'S32', 'strb': 'S8', 'strh': 'S16'}
    if load:
        body = ['uint32_t v=%s(%s);' % (ld[base], ea)] + wbl
        if n0 == 15:
            lbl_local = ops[1].startswith('[pc,') and not ops[1].split(',')[1].strip().startswith('#')
            if lbl_local:
                return ['{'] + setup + body + ['LOCAL_DISPATCH(v);', '}']
            return ['{'] + setup + body + ['int _cl=(c->r[14]==0x%xu);ind_call(c,v);if(!_cl)return;' % (addr + 4), '}']
        return ['{'] + setup + body + ['c->r[%d]=v;' % n0, '}']
    val = R(rd, addr)
    return ['{'] + ['uint32_t v=%s;' % val] + setup + ['%s(%s,v);' % (st[base], ea)] + wbl + ['}']


def reglist(tok):
    inner = tok.strip()[1:-1]
    regs = []
    for p in split_ops(inner):
        if '-' in p:
            a, b = p.split('-')
            regs += list(range(rn(a), rn(b) + 1))
        else:
            regs.append(rn(p))
    return regs


def tr_ldmstm(base, mode, ops, addr):
    t = ops[0]
    wb = t.endswith('!')
    n = rn(t.rstrip('!'))
    regs = reglist(ops[1])
    k = len(regs)
    return ldmstm_gen(base == 'ldm', mode, n, wb, regs, addr)


def ldmstm_gen(load, mode, n, wb, regs, addr):
    mode = {'fd': 'ia' if load else 'db', 'ed': 'ib' if load else 'da',
            'fa': 'da' if load else 'ib', 'ea': 'db' if load else 'ia'}.get(mode, mode)
    k = len(regs)
    bs = 'c->r[%d]' % n
    start = {'ia': bs, 'ib': '(%s+4)' % bs, 'da': '(%s-%d)' % (bs, 4 * (k - 1)),
             'db': '(%s-%d)' % (bs, 4 * k)}[mode]
    final = '(%s+%d)' % (bs, 4 * k) if mode in ('ia', 'ib') else '(%s-%d)' % (bs, 4 * k)
    out = ['{', 'uint32_t ea=%s;uint32_t nb=%s;' % (start, final)]
    pcl = False
    for i, r in enumerate(regs):
        if load:
            if r == 15:
                out.append('uint32_t pcv=L32(ea+%d);' % (4 * i))
                pcl = True
            else:
                out.append('c->r[%d]=L32(ea+%d);' % (r, 4 * i))
        else:
            out.append('S32(ea+%d,%s);' % (4 * i, ('%du' % (addr + 8)) if r == 15 else 'c->r[%d]' % r))
    if wb and not (load and n in regs):
        out.append('c->r[%d]=nb;' % n)
    if pcl:
        out.append('(void)pcv;return;')
    out.append('}')
    return out


def tr_mul(base, S, ops, addr):
    g = lambda i: R(ops[i], addr)
    st = []
    if base == 'mul':
        st = ['uint32_t t=%s*%s;' % (g(1), g(2))]
        if S:
            st.append(setnz('t'))
        return write_rd(ops[0], 't', st, addr)
    if base == 'mla':
        st = ['uint32_t t=%s*%s+%s;' % (g(1), g(2), g(3))]
        if S:
            st.append(setnz('t'))
        return write_rd(ops[0], 't', st, addr)
    if base in ('smulbb', 'smlabb'):
        lo = hi = 0
        a = b = None
    else:
        lo, hi = rn(ops[0]), rn(ops[1])
        a, b = g(2), g(3)
    if base == 'smull':
        e = '(uint64_t)((int64_t)(int32_t)%s*(int64_t)(int32_t)%s)' % (a, b)
    elif base == 'umull':
        e = '(uint64_t)%s*(uint64_t)%s' % (a, b)
    elif base == 'smlal':
        e = '(uint64_t)((int64_t)(int32_t)%s*(int64_t)(int32_t)%s)+(((uint64_t)c->r[%d]<<32)|c->r[%d])' % (a, b, hi, lo)
    elif base == 'umlal':
        e = '(uint64_t)%s*(uint64_t)%s+(((uint64_t)c->r[%d]<<32)|c->r[%d])' % (a, b, hi, lo)
    elif base == 'smulbb':
        return write_rd(ops[0], 't', ['uint32_t t=(uint32_t)((int32_t)(int16_t)%s*(int32_t)(int16_t)%s);' % (g(1), g(2))], addr)
    elif base == 'smlabb':
        return write_rd(ops[0], 't', ['uint32_t t=(uint32_t)((int32_t)(int16_t)%s*(int32_t)(int16_t)%s)+%s;' % (g(1), g(2), g(3))], addr)
    else:
        raise Unsupported(base)
    out = ['{', 'uint64_t t=%s;' % e, 'c->r[%d]=(uint32_t)t;c->r[%d]=(uint32_t)(t>>32);' % (lo, hi)]
    if S:
        out.append('c->N=(uint32_t)(t>>63);c->Z=(t==0);')
    out.append('}')
    return out


def tr_ext(base, ops, addr):
    rd = ops[0]
    if base.endswith('ab') or base.endswith('ah'):
        rnn, rm, rest = ops[1], ops[2], ops[3:]
    else:
        rnn, rm, rest = None, ops[1], ops[2:]
    v = R(rm, addr)
    if rest:
        n = int(rest[0].split('#')[1], 0)
        v = 'ror32(%s,%d)' % (v, n)
    kind = base[:4] if rnn is None else base[:4]
    if base.startswith('uxtb') or base.startswith('uxtab'):
        e = '((%s)&0xffu)' % v
    elif base.startswith('uxth') or base.startswith('uxtah'):
        e = '((%s)&0xffffu)' % v
    elif base.startswith('sxtb') or base.startswith('sxtab'):
        e = '((uint32_t)(int32_t)(int8_t)(%s))' % v
    else:
        e = '((uint32_t)(int32_t)(int16_t)(%s))' % v
    if rnn:
        e = '(%s+%s)' % (R(rnn, addr), e)
    return write_rd(rd, 't', ['uint32_t t=%s;' % e], addr)


# ---------------------------------------------------------------- VFP
VFP_RE = re.compile(r'^(vldr|vstr|vmov|vadd|vsub|vmul|vdiv|vmla|vmls|vnmla|vnmls|vnmul|vabs|vneg|vsqrt|'
                    r'vcmpe|vcmp|vcvtr|vcvt|vmrs|vmsr|vpush|vpop|vldmia|vstmia|vldmdb|vstmdb)'
                    r'(' + '|'.join(CONDS) + r')?(\..*)?$')


def vreg(tok):
    m = re.fullmatch(r'([sd])(\d+)', tok.strip())
    if not m:
        raise Unsupported('vreg:' + tok)
    return m.group(1), int(m.group(2))


def VX(tok):
    k, n = vreg(tok)
    return ('DF(%d)' if k == 'd' else 'SF(%d)') % n


def tr_vfp(m, ops, addr):
    mm = VFP_RE.match(m)
    if not mm:
        raise Unsupported('vmn:' + m)
    base, cond, suf = mm.group(1), mm.group(2), mm.group(3) or ''
    out = []
    if base in ('vldr', 'vstr'):
        k, n = vreg(ops[0])
        setup, ea, wbl = ea_parse(ops, 1, addr)
        if base == 'vldr':
            body = 'SU(%d)=L32(%s);' % (n, ea) if k == 's' else 'SU(%d)=L32(%s);SU(%d)=L32(%s+4);' % (2 * n, ea, 2 * n + 1, ea)
        else:
            body = 'S32(%s,SU(%d));' % (ea, n) if k == 's' else 'S32(%s,SU(%d));S32(%s+4,SU(%d));' % (ea, 2 * n, ea, 2 * n + 1)
        out = ['{'] + setup + [body] + wbl + ['}']
    elif base in ('vadd', 'vsub', 'vmul', 'vdiv'):
        o = {'vadd': '+', 'vsub': '-', 'vmul': '*', 'vdiv': '/'}[base]
        out = ['%s=%s%s%s;' % (VX(ops[0]), VX(ops[1]), o, VX(ops[2]))]
    elif base == 'vmla':
        out = ['%s+=%s*%s;' % (VX(ops[0]), VX(ops[1]), VX(ops[2]))]
    elif base == 'vmls':
        out = ['%s-=%s*%s;' % (VX(ops[0]), VX(ops[1]), VX(ops[2]))]
    elif base == 'vnmla':
        out = ['%s=-%s-%s*%s;' % (VX(ops[0]), VX(ops[0]), VX(ops[1]), VX(ops[2]))]
    elif base == 'vnmls':
        out = ['%s=-%s+%s*%s;' % (VX(ops[0]), VX(ops[0]), VX(ops[1]), VX(ops[2]))]
    elif base == 'vnmul':
        out = ['%s=-(%s*%s);' % (VX(ops[0]), VX(ops[1]), VX(ops[2]))]
    elif base == 'vabs':
        out = ['%s=fabs(%s);' % (VX(ops[0]), VX(ops[1]))]
    elif base == 'vneg':
        out = ['%s=-%s;' % (VX(ops[0]), VX(ops[1]))]
    elif base == 'vsqrt':
        out = ['%s=%s(%s);' % (VX(ops[0]), 'sqrt' if ops[0][0] == 'd' else 'sqrtf', VX(ops[1]))]
    elif base in ('vcmp', 'vcmpe'):
        b = '0.0' if ops[1].startswith('#') else VX(ops[1])
        out = ['fcmp(c,%s,%s);' % (VX(ops[0]), b)]
    elif base == 'vmrs':
        if ops[0].upper().startswith('APSR'):
            out = ['c->N=c->fN;c->Z=c->fZ;c->C=c->fC;c->V=c->fV;']
        else:
            raise Unsupported('vmrs-fpscr')
    elif base == 'vmov':
        a, b = ops[0], ops[1]
        if len(ops) == 2:
            if a[0] in 'sd' and a[1:].isdigit() and b[0] in 'sd' and b[1:].isdigit():
                out = ['%s=%s;' % (VX(a), VX(b))]
            elif a[0] in 'sd' and a[1:].isdigit() and b.startswith('#'):
                out = ['%s=%s;' % (VX(a), repr(float(b[1:])))]
            elif a[0] == 's' and a[1:].isdigit() and b in REGN:
                out = ['SU(%d)=%s;' % (int(a[1:]), R(b, addr))]
            elif b[0] == 's' and b[1:].isdigit() and a in REGN:
                out = ['c->r[%d]=SU(%d);' % (rn(a), int(b[1:]))]
            else:
                raise Unsupported('vmov2')
        else:  # core pair <-> d
            if ops[0][0] == 'd' and ops[0][1:].isdigit():
                n = int(ops[0][1:])
                out = ['SU(%d)=%s;SU(%d)=%s;' % (2 * n, R(ops[1], addr), 2 * n + 1, R(ops[2], addr))]
            elif ops[2][0] == 'd' and ops[2][1:].isdigit():
                n = int(ops[2][1:])
                out = ['c->r[%d]=SU(%d);c->r[%d]=SU(%d);' % (rn(ops[0]), 2 * n, rn(ops[1]), 2 * n + 1)]
            else:
                raise Unsupported('vmov3')
    elif base in ('vcvt', 'vcvtr'):
        parts = suf.strip('.').split('.')
        if len(parts) != 2 or len(ops) != 2:
            raise Unsupported('vcvt-fixed')
        dt, st = parts
        dk, dn = vreg(ops[0])
        sk, sn = vreg(ops[1])
        if dt == 'f32' and st == 'f64':
            out = ['SF(%d)=(float)DF(%d);' % (dn, sn)]
        elif dt == 'f64' and st == 'f32':
            out = ['DF(%d)=(double)SF(%d);' % (dn, sn)]
        elif dt in ('f32', 'f64') and st in ('s32', 'u32'):
            cast = 'int32_t' if st == 's32' else 'uint32_t'
            out = ['%s=(%s)(%s)SU(%d);' % (VX(ops[0]), 'float' if dt == 'f32' else 'double', cast, sn)]
        elif dt in ('s32', 'u32') and st in ('f32', 'f64'):
            fn = 'f2s' if dt == 's32' else 'f2u'
            out = ['SU(%d)=%s(%s);' % (dn, fn, VX(ops[1]))]
        else:
            raise Unsupported('vcvt:' + suf)
    elif base in ('vpush', 'vpop', 'vldmia', 'vstmia', 'vldmdb', 'vstmdb'):
        if base in ('vpush', 'vpop'):
            lst = ops[0]
            nreg = 13
            wb = True
            mode = 'db' if base == 'vpush' else 'ia'
            load = base == 'vpop'
        else:
            t = ops[0]
            wb = t.endswith('!')
            nreg = rn(t.rstrip('!'))
            lst = ops[1]
            mode = base[-2:]
            load = base.startswith('vld')
        regs = [vreg(p) for p in split_ops(lst.strip()[1:-1])]
        words = sum(2 if k == 'd' else 1 for k, _ in regs)
        bs = 'c->r[%d]' % nreg
        out = ['{', 'uint32_t ea=%s;' % (bs if mode == 'ia' else '(%s-%d)' % (bs, 4 * words)),
               'uint32_t nb=%s;' % ('(%s+%d)' % (bs, 4 * words) if mode == 'ia' else '(%s-%d)' % (bs, 4 * words))]
        off = 0
        for k, n in regs:
            w = [2 * n, 2 * n + 1] if k == 'd' else [n]
            for wi in w:
                out.append(('SU(%d)=L32(ea+%d);' if load else 'S32(ea+%d,SU(%d));') % ((wi, off) if load else (off, wi)))
                off += 4
        if wb:
            out.append('c->r[%d]=nb;' % nreg)
        out.append('}')
    else:
        raise Unsupported('vfp:' + base)
    return out, cond


# ---------------------------------------------------------------- driver
INS_WORD = {}
INS_RE = re.compile(r'^\s+([0-9a-f]+):\t([0-9a-f]{2}(?: [0-9a-f]{2}){3})\t(\S+)(?:\t(.*))?$')


def parse(path):
    funcs = collections.OrderedDict()
    cur = None
    insec = False
    stubs = {}
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.rstrip('\n')
        if line.startswith('('):
            insec = '__TEXT,__text' in line
            cur = None
            continue
        if not insec:
            continue
        if line and not line[0].isspace() and line.endswith(':'):
            cur = {'name': line[:-1], 'ins': [], 'data': set()}
            funcs[len(funcs)] = cur
            continue
        m = INS_RE.match(line)
        if m and cur is not None:
            addr = int(m.group(1), 16)
            INS_WORD[addr] = int.from_bytes(bytes.fromhex(m.group(2).replace(' ', '')), 'little')
            mn = m.group(3)
            ops = m.group(4) or ''
            if mn.startswith('.'):
                cur['data'].add(addr)
                continue
            sm = re.search(r'symbol stub for: (\S+)', ops)
            ops = ops.split(' @ ')[0]
            mt = re.match(r'(?:b|bl)\w*\t?', mn)
            if sm:
                t = re.match(r'0x([0-9a-f]+)', ops)
                if t:
                    stubs[int(t.group(1), 16)] = sm.group(1)
            cur['ins'].append((addr, mn, ops))
    return list(funcs.values()), stubs


RT = r'''#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
typedef struct CPU {
  uint32_t r[16];
  uint32_t N, Z, C, V, fN, fZ, fC, fV;
  union { uint32_t u[64]; float f[64]; double d[32]; } s;
} CPU;
extern uint8_t *G; /* guest memory base (guest addr == offset) */
#define L32(a) (*(uint32_t*)(G+(uint32_t)(a)))
#define L16(a) ((uint32_t)*(uint16_t*)(G+(uint32_t)(a)))
#define L8(a)  ((uint32_t)*(uint8_t*)(G+(uint32_t)(a)))
#define LS16(a) ((uint32_t)(int32_t)*(int16_t*)(G+(uint32_t)(a)))
#define LS8(a)  ((uint32_t)(int32_t)*(int8_t*)(G+(uint32_t)(a)))
#define S32(a,v) (*(uint32_t*)(G+(uint32_t)(a))=(uint32_t)(v))
#define S16(a,v) (*(uint16_t*)(G+(uint32_t)(a))=(uint16_t)(v))
#define S8(a,v)  (*(uint8_t*)(G+(uint32_t)(a))=(uint8_t)(v))
#define SU(n) (c->s.u[n])
#define SF(n) (c->s.f[n])
#define DF(n) (c->s.d[n])
static inline uint32_t ror32(uint32_t v,unsigned n){n&=31;return n?(v>>n)|(v<<(32-n)):v;}
static inline uint32_t shl_r(uint32_t v,uint32_t s){s&=255;return s>=32?0:v<<s;}
static inline uint32_t shr_r(uint32_t v,uint32_t s){s&=255;return s>=32?0:v>>s;}
static inline uint32_t sar_r(uint32_t v,uint32_t s){s&=255;return (uint32_t)((int32_t)v>>(s>=32?31:s));}
static inline uint32_t ror_r(uint32_t v,uint32_t s){return ror32(v,s&255);}
static inline uint32_t add_f(CPU*c,uint32_t a,uint32_t b,uint32_t cin,int s){
  uint64_t r=(uint64_t)a+b+cin;uint32_t res=(uint32_t)r;
  if(s){c->N=res>>31;c->Z=(res==0);c->C=(uint32_t)(r>>32);c->V=((~(a^b)&(a^res))>>31)&1;}
  return res;}
static inline void fcmp(CPU*c,double a,double b){
  if(isnan(a)||isnan(b)){c->fN=0;c->fZ=0;c->fC=1;c->fV=1;}
  else if(a==b){c->fN=0;c->fZ=1;c->fC=1;c->fV=0;}
  else if(a<b){c->fN=1;c->fZ=0;c->fC=0;c->fV=0;}
  else{c->fN=0;c->fZ=0;c->fC=1;c->fV=0;}}
static inline uint32_t f2s(double v){if(isnan(v))return 0;if(v>=2147483647.0)return 0x7fffffffu;if(v<=-2147483648.0)return 0x80000000u;return (uint32_t)(int32_t)v;}
static inline uint32_t f2u(double v){if(isnan(v)||v<=0)return 0;if(v>=4294967295.0)return 0xffffffffu;return (uint32_t)v;}
extern volatile uint32_t rt_cur, rt_ri;  /* ultima funcao guest iniciada + historico circular (depuracao) */
extern uint32_t rt_ring[1024];
#define RT_ENTER(a) do { rt_ring[rt_ri++ & 1023] = (a); rt_cur = (a); } while (0)
void ind_call(CPU*c,uint32_t target);   /* lookup in functable */
#include <setjmp.h>
typedef struct { uint32_t g; jmp_buf jb; uint32_t regs[16]; } RtJB;
RtJB* rt_jb_get(uint32_t g);
void rt_unsupported(CPU*c,uint32_t addr,const char*why);
'''


def main():
    dis, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    funcs, stubs = parse(dis)
    THUMB_START = 0x1d9698   # zlib inflate/crc32/adler32 compiled as Thumb -> shim to system zlib
    for f in funcs:
        if f['ins'] and f['ins'][0][0] >= THUMB_START:
            stubs[f['ins'][0][0]] = f['name']
            f['ins'] = []
    for f in funcs:
        if f['ins']:
            NAME2ADDR[f['name']] = f['ins'][0][0]
    for a, n in stubs.items():
        NAME2ADDR.setdefault(n, a)
    starts = {}
    for f in funcs:
        if f['ins']:
            starts[f['ins'][0][0]] = f
    stats = collections.Counter()
    unsup = collections.Counter()
    shims = set(stubs.values())
    report = {'functions': 0, 'fully_lifted': 0, 'insns': 0, 'insns_lifted': 0}
    files = []
    buf = []
    nfile = 0
    ftable = []
    for f in funcs:
        if not f['ins']:
            continue
        report['functions'] += 1
        fa = f['ins'][0][0]
        addrs = {a for a, _, _ in f['ins']}
        # branch targets inside function
        tg = set()
        has_local = False
        for a, mn, ops in f['ins']:
            if re.match(r'^b(' + '|'.join(CONDS) + r')?$', mn):
                try:
                    t = target_of(ops.split(',')[0])
                except Exception:
                    continue
                if t in addrs:
                    tg.add(t)
            if (mn.startswith(('ldr', 'add')) and ops.startswith('pc,')) or re.match(r'^pc,\s*pc\b', ops):
                has_local = True
        if has_local:
            tg |= addrs
        lines = ['void F_%08x(CPU*c){ RT_ENTER(0x%x); /* %s */' % (fa, fa, f['name'])]
        bad = 0
        for a, mn, ops in f['ins']:
            report['insns'] += 1
            if a in tg:
                lines.append('L_%x:;' % a)
            try:
                body = tr_one(a, mn, ops, addrs, starts, stubs, shims, has_local, f)
                report['insns_lifted'] += 1
            except Unsupported as e:
                bad += 1
                unsup[str(e)] += 1
                body = ['rt_unsupported(c,0x%x,"%s");' % (a, str(e).replace('"', ''))]
            except Exception as e:
                bad += 1
                unsup['EXC:' + type(e).__name__ + ':' + mn] += 1
                body = ['rt_unsupported(c,0x%x,"exc");' % a]
            lines += ['  ' + x for x in body]
        if has_local:
            sw = ['#undef LOCAL_DISPATCH']
        lines.append('}')
        if has_local:
            sw = ['switch(v){'] + ['case 0x%x: goto L_%x;' % (a, a) for a in sorted(addrs)] + ['default: rt_unsupported(c,v,"bad local dispatch");}']
            text = '\n'.join(lines).replace('LOCAL_DISPATCH(v);', ' '.join(sw))
        else:
            text = '\n'.join(lines)
        if bad == 0:
            report['fully_lifted'] += 1
        buf.append(text)
        ftable.append(fa)
        if len(buf) >= 150:
            files.append(buf)
            buf = []
    if buf:
        files.append(buf)
    with open(os.path.join(outdir, 'armrt.h'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(RT)
    decl = ['#pragma once', '#include "armrt.h"'] + ['void F_%08x(CPU*);' % a for a in ftable]
    with open(os.path.join(outdir, 'funcs.h'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(decl) + '\n')
    with open(os.path.join(outdir, 'shims.h'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('#pragma once\n#include "armrt.h"\n' + '\n'.join('void S_%s(CPU*);' % s for s in sorted(shims)) + '\n')
    for i, b in enumerate(files):
        with open(os.path.join(outdir, 'gen_%03d.c' % i), 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('#include "funcs.h"\n#include "shims.h"\n' + '\n\n'.join(b) + '\n')
    with open(os.path.join(outdir, 'functable.c'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('#include "funcs.h"\n#include "shims.h"\ntypedef struct{uint32_t a;void(*f)(CPU*);}FT;\n'
                 'const FT functable[]={\n' + ',\n'.join('{0x%x,F_%08x}' % (a, a) for a in ftable) +
                 ',\n' + ',\n'.join('{0x%x,S_%s}' % (a, s) for a, s in sorted(stubs.items())) +
                 '\n};\nconst unsigned functable_n=%d;\n' % (len(ftable) + len(stubs)))
    with open(os.path.join(outdir, 'fnnames.c'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('#include <stdint.h>\nconst struct { uint32_t a; const char *n; } fnnames[] = {\n' +
                 ',\n'.join('{0x%x,"%s"}' % (f['ins'][0][0], f['name'].replace('"', '').replace('\\', '')) for f in sorted(funcs, key=lambda f: f['ins'][0][0] if f['ins'] else 0) if f['ins']) +
                 '\n};\nconst unsigned fnnames_n = sizeof(fnnames) / sizeof(fnnames[0]);\n')
    report['unsupported_top'] = unsup.most_common(40)
    report['shim_count'] = len(shims)
    report['files'] = len(files)
    json.dump(report, open(os.path.join(outdir, 'report.json'), 'w', encoding='utf-8', newline='\n'), indent=1)
    print(json.dumps(report, indent=1))


def tr_one(a, mn, ops_s, addrs, starts, stubs, shims, has_local, f):
    global SRC_PC
    ops = split_ops(ops_s)
    SRC_PC = len(ops) > 1 and any(re.fullmatch(r'pc', o.split()[0] if o.split() else '') for o in ops[1:])
    if mn.startswith('v'):
        body, cond = tr_vfp(mn, ops, a)
        return wrap(body, cond)
    base, mode, S, cond = decode_mn(mn)
    if base in ('b', 'bl', 'blx', 'bx'):
        return wrap(tr_branch(base, ops, a, addrs, starts, stubs, shims), cond, branch=True)
    if base in DP or base in SHIFTS:
        body = tr_dp(base, S, ops, a)
    elif base in LSOPS:
        body = tr_ls(base, ops, a)
    elif base in ('ldm', 'stm'):
        body = tr_ldmstm(base, mode, ops, a)
    elif base == 'push':
        body = ldmstm_gen(False, 'db', 13, True, reglist(ops[0]), a)
    elif base == 'pop':
        body = ldmstm_gen(True, 'ia', 13, True, reglist(ops[0]), a)
    elif base in MULS:
        body = tr_mul(base, S, ops, a)
    elif base in EXT:
        body = tr_ext(base, ops, a)
    elif base == 'clz':
        body = ['c->r[%d]=%s?__builtin_clz(%s):32;' % (rn(ops[0]), R(ops[1], a), R(ops[1], a))]
    elif base == 'rev':
        body = ['c->r[%d]=__builtin_bswap32(%s);' % (rn(ops[0]), R(ops[1], a))]
    elif base == 'nop':
        body = [';']
    else:
        raise Unsupported('op:' + base)
    return wrap(body, cond)


def wrap(body, cond, branch=False):
    if cond is None:
        return body
    return ['if(%s){' % COND[cond]] + body + ['}']


def tr_branch(base, ops, a, addrs, starts, stubs, shims):
    if base == 'bx':
        if ops[0] == 'lr':
            return ['return;']
        return ['{int _cl=(c->r[14]==0x%xu);ind_call(c,%s&~1u);if(!_cl)return;}' % (a + 4, R(ops[0], a))]
    if base == 'blx':
        if ops[0] in REGN:
            return ['c->r[14]=0x%xu;ind_call(c,%s&~1u);' % (a + 4, R(ops[0], a))]
        raise Unsupported('blx-imm(thumb)')
    t = target_of(ops[0])
    w = INS_WORD.get(a)
    if w is not None and ((w >> 24) & 0xf) in (0xa, 0xb) and base in ('b', 'bl'):
        # alvo exato pelos bytes (nomes de funcao podem repetir entre unidades de traducao)
        imm = w & 0xffffff
        if imm & 0x800000: imm -= 0x1000000
        t = (a + 8 + imm * 4) & 0xffffffff
    if base == 'bl' and stubs.get(t) in ('_setjmp', '_sigsetjmp', 'setjmp'):
        # setjmp real do host dentro da funcao traduzida; r4-r11/sp sao restaurados apos um longjmp
        return ['c->r[14]=0x%xu;' % (a + 4),
                '{RtJB*_j=rt_jb_get(c->r[0]);memcpy(_j->regs,c->r,sizeof _j->regs);int _v=setjmp(_j->jb);'
                'if(_v){memcpy(c->r+4,_j->regs+4,8*4);c->r[13]=_j->regs[13];}c->r[0]=(uint32_t)_v;}']
    if base == 'bl':
        return ['c->r[14]=0x%xu;' % (a + 4)] + call_to(t, starts, stubs, shims)
    # plain b
    if t in addrs:
        return ['goto L_%x;' % t]
    return call_to(t, starts, stubs, shims) + ['return;']


NAME2ADDR = {}


def target_of(tok):
    tok = tok.split()[0]
    if tok.startswith('0x'):
        return int(tok, 16)
    if tok in NAME2ADDR:
        return NAME2ADDR[tok]
    raise Unsupported('target:' + tok)


def call_to(t, starts, stubs, shims):
    if t in starts:
        return ['F_%08x(c);' % t]
    if t in stubs:
        return ['S_%s(c);' % stubs[t]]
    return ['ind_call(c,0x%xu);' % t]


if __name__ == '__main__':
    main()
