/* zlib (inflate) portatil para o jogo recompilado.
 * Implementa a API z_stream (layout ARM 32-bit) sobre a memoria guest, sem libz do host.
 * Suporta fluxo zlib e raw deflate (windowBits < 0), de forma retomavel (streaming). */
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

/* offsets do z_stream de 32 bits */
enum { ZS_NEXT_IN = 0, ZS_AVAIL_IN = 4, ZS_TOTAL_IN = 8, ZS_NEXT_OUT = 12, ZS_AVAIL_OUT = 16,
       ZS_TOTAL_OUT = 20, ZS_MSG = 24, ZS_STATE = 28, ZS_ZALLOC = 32, ZS_ZFREE = 36,
       ZS_OPAQUE = 40, ZS_DATA_TYPE = 44, ZS_ADLER = 48 };

#define Z_OK 0
#define Z_STREAM_END 1
#define Z_NEED_DICT 2
#define Z_STREAM_ERROR (-2)
#define Z_DATA_ERROR (-3)
#define Z_MEM_ERROR (-4)
#define Z_BUF_ERROR (-5)

typedef struct { uint16_t count[16]; uint16_t sym[320]; } Huff;

enum { S_HEAD, S_BLOCK, S_STORED_HDR, S_STORED, S_DYN_COUNTS, S_DYN_CLEN, S_DYN_LENS, S_CODES,
       S_MATCH, S_TRAILER, S_DONE, S_BAD };

typedef struct {
  int used, stage, wrap, last;
  uint64_t bb; int bc;
  Huff lit, dist, clen;
  int nlit, ndist, ncode, idx;
  uint8_t lens[320];
  int stored_left, mlen, mdist;
  uint8_t win[32768];
  uint32_t wpos, adler;
} Z;

#define MAXZ 256
static Z *ztab[MAXZ];

static int build(Huff *h, const uint8_t *len, int n) {
  uint16_t offs[16]; int left = 1;
  memset(h->count, 0, sizeof h->count);
  for (int i = 0; i < n; i++) h->count[len[i]]++;
  if (h->count[0] == n) return 0;
  for (int l = 1; l < 16; l++) { left <<= 1; left -= h->count[l]; if (left < 0) return -1; }
  offs[1] = 0;
  for (int l = 1; l < 15; l++) offs[l + 1] = offs[l] + h->count[l];
  for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
  return left;
}

/* decodifica sem consumir; retorna simbolo, -1 se faltam bits, -2 se invalido; *nb = bits do codigo */
static int decb(uint64_t bb, int bc, const Huff *h, int *nb) {
  int code = 0, first = 0, index = 0;
  for (int l = 1; l < 16; l++) {
    if (l > bc) return -1;
    code |= (int)((bb >> (l - 1)) & 1);
    int count = h->count[l];
    if (code - count < first) { *nb = l; return h->sym[index + (code - first)]; }
    index += count; first += count; first <<= 1; code <<= 1;
  }
  return -2;
}

static int dec(Z *z, const Huff *h, int *nb) { return decb(z->bb, z->bc, h, nb); }
static void drop(Z *z, int n) { z->bb >>= n; z->bc -= n; }

static const uint16_t lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uint8_t lext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const uint16_t dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uint8_t dext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
static const uint8_t corder[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

static uint32_t adler_upd(uint32_t a, const uint8_t *p, uint32_t n) {
  uint32_t s1 = a & 0xffff, s2 = a >> 16;
  while (n) { uint32_t k = n < 5552 ? n : 5552; n -= k; while (k--) { s1 += *p++; s2 += s1; } s1 %= 65521; s2 %= 65521; }
  return (s2 << 16) | s1;
}

static void fixed_tables(Z *z) {
  uint8_t l[320]; int i;
  for (i = 0; i < 144; i++) l[i] = 8;
  for (; i < 256; i++) l[i] = 9;
  for (; i < 280; i++) l[i] = 7;
  for (; i < 288; i++) l[i] = 8;
  build(&z->lit, l, 288);
  for (i = 0; i < 30; i++) l[i] = 5;
  build(&z->dist, l, 30);
}

#define ZG(off) L32(sp + (off))
#define ZS(off, v) S32(sp + (off), (v))

static void zreset(Z *z, int wrap) {
  z->stage = wrap ? S_HEAD : S_BLOCK; z->wrap = wrap; z->last = 0; z->bb = 0; z->bc = 0;
  z->wpos = 0; z->adler = 1; z->mlen = 0;
}

static int zinit(uint32_t sp, int wbits) {
  if (!sp) return Z_STREAM_ERROR;
  int slot = -1;
  for (int i = 1; i < MAXZ; i++) if (!ztab[i]) { slot = i; break; }
  if (slot < 0) return Z_MEM_ERROR;
  Z *z = (Z *)calloc(1, sizeof(Z));
  if (!z) return Z_MEM_ERROR;
  ztab[slot] = z;
  zreset(z, wbits < 0 ? 0 : 1);
  ZS(ZS_STATE, slot); ZS(ZS_TOTAL_IN, 0); ZS(ZS_TOTAL_OUT, 0); ZS(ZS_MSG, 0); ZS(ZS_ADLER, 1);
  return Z_OK;
}

static Z *zget(uint32_t sp) {
  if (!sp) return 0;
  uint32_t s = ZG(ZS_STATE);
  return (s > 0 && s < MAXZ) ? ztab[s] : 0;
}

SHIM(_inflateInit_) { RET(zinit(ARG(0), 15)); }
SHIM(_inflateInit2_) { RET(zinit(ARG(0), (int)ARG(1))); }
SHIM(_inflateEnd) {
  uint32_t sp = ARG(0); Z *z = zget(sp);
  if (!z) { RET(Z_STREAM_ERROR); return; }
  free(z); ztab[ZG(ZS_STATE)] = 0; ZS(ZS_STATE, 0); RET(Z_OK);
}
SHIM(_inflateReset) {
  uint32_t sp = ARG(0); Z *z = zget(sp);
  if (!z) { RET(Z_STREAM_ERROR); return; }
  zreset(z, z->wrap); ZS(ZS_TOTAL_IN, 0); ZS(ZS_TOTAL_OUT, 0); RET(Z_OK);
}
SHIM(_updatewindow) { RET(0); }
SHIM(_zcalloc) { RET(gmalloc(ARG(1) * ARG(2))); }
SHIM(_zcfree) { gfree(ARG(1)); }
SHIM(_adler32) {
  uint32_t a = ARG(0), p = ARG(1), n = ARG(2);
  RET(p ? adler_upd(a, (const uint8_t *)GP(p), n) : 1);
}
static uint32_t crct[256]; static int crcinit;
SHIM(_crc32) {
  if (!crcinit) { for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xedb88320u ^ (k >> 1) : k >> 1; crct[i] = k; } crcinit = 1; }
  uint32_t crc = ARG(0), p = ARG(1), n = ARG(2);
  if (!p) { RET(0); return; }
  const uint8_t *b = (const uint8_t *)GP(p);
  crc = ~crc; while (n--) crc = crct[(crc ^ *b++) & 0xff] ^ (crc >> 8);
  RET(~crc);
}

SHIM(_inflate) {
  uint32_t sp = ARG(0); int flush = (int)ARG(1);
  Z *z = zget(sp);
  if (!z) { RET(Z_STREAM_ERROR); return; }
  (void)flush;
  uint32_t in = ZG(ZS_NEXT_IN), ain = ZG(ZS_AVAIL_IN), out = ZG(ZS_NEXT_OUT), aout = ZG(ZS_AVAIL_OUT);
  uint32_t in0 = in, ain0 = ain, out0 = out;
  int ret = Z_OK, progress = 1;
  uint8_t *O = (uint8_t *)GP(out);
  uint8_t *I = (uint8_t *)GP(in);
  (void)I;
  while (progress && ret == Z_OK) {
    progress = 0;
    /* enche o buffer de bits */
    while (z->bc <= 56 && ain) { z->bb |= (uint64_t)(*(uint8_t *)GP(in)) << z->bc; z->bc += 8; in++; ain--; }
    switch (z->stage) {
    case S_HEAD:
      if (z->bc < 16) break;
      { unsigned cmf = z->bb & 0xff, flg = (z->bb >> 8) & 0xff;
        if (((cmf << 8) | flg) % 31 || (cmf & 15) != 8) { z->stage = S_BAD; break; }
        if (flg & 0x20) { z->stage = S_BAD; break; }
        drop(z, 16); z->stage = S_BLOCK; progress = 1; }
      break;
    case S_BLOCK:
      if (z->last) { drop(z, z->bc & 7); z->stage = z->wrap ? S_TRAILER : S_DONE; progress = 1; break; }
      if (z->bc < 3) break;
      { int t = (z->bb >> 1) & 3; z->last = z->bb & 1; drop(z, 3);
        if (t == 0) { drop(z, z->bc & 7); z->stage = S_STORED_HDR; }
        else if (t == 1) { fixed_tables(z); z->stage = S_CODES; }
        else if (t == 2) z->stage = S_DYN_COUNTS;
        else z->stage = S_BAD;
        progress = 1; }
      break;
    case S_STORED_HDR:
      if (z->bc < 32) break;
      { unsigned len = z->bb & 0xffff, nlen = (z->bb >> 16) & 0xffff;
        if ((len ^ 0xffff) != nlen) { z->stage = S_BAD; break; }
        drop(z, 32); z->stored_left = (int)len; z->stage = S_STORED; progress = 1; }
      break;
    case S_STORED:
      while (z->stored_left > 0 && aout && z->bc >= 8) {
        uint8_t b = z->bb & 0xff; drop(z, 8);
        *O++ = b; out++; aout--; z->win[z->wpos++ & 32767] = b; z->stored_left--; progress = 1;
      }
      if (z->stored_left == 0) { z->stage = S_BLOCK; progress = 1; }
      break;
    case S_DYN_COUNTS:
      if (z->bc < 14) break;
      z->nlit = (z->bb & 31) + 257; z->ndist = ((z->bb >> 5) & 31) + 1; z->ncode = ((z->bb >> 10) & 15) + 4;
      if (z->nlit > 286 || z->ndist > 30) { z->stage = S_BAD; break; }
      drop(z, 14); z->idx = 0; memset(z->lens, 0, sizeof z->lens); z->stage = S_DYN_CLEN; progress = 1;
      break;
    case S_DYN_CLEN:
      while (z->idx < z->ncode && z->bc >= 3) { z->lens[corder[z->idx++]] = z->bb & 7; drop(z, 3); progress = 1; }
      if (z->idx == z->ncode) {
        if (build(&z->clen, z->lens, 19) != 0) { z->stage = S_BAD; break; }
        z->idx = 0; memset(z->lens, 0, sizeof z->lens); z->stage = S_DYN_LENS; progress = 1;
      }
      break;
    case S_DYN_LENS:
      while (z->idx < z->nlit + z->ndist) {
        int nb, s = dec(z, &z->clen, &nb);
        if (s == -2) { z->stage = S_BAD; break; }
        if (s < 0) break;
        if (s < 16) { z->lens[z->idx++] = (uint8_t)s; drop(z, nb); progress = 1; continue; }
        int eb = s == 16 ? 2 : s == 17 ? 3 : 7;
        if (z->bc < nb + eb) break;
        int rep, val = 0; unsigned x = (z->bb >> nb) & ((1u << eb) - 1);
        if (s == 16) { if (z->idx == 0) { z->stage = S_BAD; break; } val = z->lens[z->idx - 1]; rep = 3 + x; }
        else if (s == 17) rep = 3 + x; else rep = 11 + x;
        if (z->idx + rep > z->nlit + z->ndist) { z->stage = S_BAD; break; }
        drop(z, nb + eb); while (rep--) z->lens[z->idx++] = (uint8_t)val; progress = 1;
      }
      if (z->stage == S_DYN_LENS && z->idx == z->nlit + z->ndist) {
        if (z->lens[256] == 0) { z->stage = S_BAD; break; }
        if (build(&z->lit, z->lens, z->nlit) < 0 || build(&z->dist, z->lens + z->nlit, z->ndist) < 0) { z->stage = S_BAD; break; }
        z->stage = S_CODES; progress = 1;
      }
      break;
    case S_MATCH:
    case S_CODES:
      for (;;) {
        if (z->stage == S_MATCH) {
          while (z->mlen > 0 && aout) {
            uint8_t b = z->win[(z->wpos - z->mdist) & 32767];
            *O++ = b; out++; aout--; z->win[z->wpos++ & 32767] = b; z->mlen--; progress = 1;
          }
          if (z->mlen > 0) break; /* sem espaco de saida */
          z->stage = S_CODES;
        }
        int nb, s = dec(z, &z->lit, &nb);
        if (s == -2) { z->stage = S_BAD; break; }
        if (s < 0) break;
        if (s < 256) {
          if (!aout) break;
          drop(z, nb); *O++ = (uint8_t)s; out++; aout--; z->win[z->wpos++ & 32767] = (uint8_t)s; progress = 1; continue;
        }
        if (s == 256) { drop(z, nb); z->stage = S_BLOCK; progress = 1; break; }
        s -= 257;
        if (s >= 29) { z->stage = S_BAD; break; }
        if (z->bc < nb + lext[s]) break;
        int len = lbase[s] + (int)((z->bb >> nb) & ((1u << lext[s]) - 1));
        /* distancia: precisa de bits extras tambem; decodifica sobre copia do estado */
        uint64_t bb = z->bb >> (nb + lext[s]); int bc = z->bc - nb - lext[s];
        int nb2, ds = decb(bb, bc, &z->dist, &nb2);
        if (ds == -2 || ds >= 30) { z->stage = S_BAD; break; }
        if (ds < 0) break;
        if (bc < nb2 + dext[ds]) break;
        int dist = dbase[ds] + (int)((bb >> nb2) & ((1u << dext[ds]) - 1));
        drop(z, nb + lext[s] + nb2 + dext[ds]);
        z->mlen = len; z->mdist = dist; z->stage = S_MATCH; progress = 1;
      }
      break;
    case S_TRAILER:
      if (z->bc < 32) break;
      drop(z, 32); z->stage = S_DONE; progress = 1; break;
    case S_DONE: ret = Z_STREAM_END; break;
    case S_BAD: ret = Z_DATA_ERROR; break;
    }
    if (z->stage == S_DONE) ret = Z_STREAM_END;
    if (z->stage == S_BAD) ret = Z_DATA_ERROR;
  }
  /* devolve bytes inteiros nao usados da entrada atual ao terminar */
  if (z->stage == S_DONE) {
    while (z->bc >= 8 && in > in0) { in--; ain++; z->bc -= 8; z->bb &= ((uint64_t)1 << z->bc) - 1; }
  }
  uint32_t produced = out - out0, consumed = in - in0;
  if (produced) z->adler = adler_upd(z->adler, (const uint8_t *)GP(out0), produced);
  ZS(ZS_NEXT_IN, in); ZS(ZS_AVAIL_IN, ain); ZS(ZS_TOTAL_IN, ZG(ZS_TOTAL_IN) + consumed);
  ZS(ZS_NEXT_OUT, out); ZS(ZS_AVAIL_OUT, aout); ZS(ZS_TOTAL_OUT, ZG(ZS_TOTAL_OUT) + produced);
  ZS(ZS_ADLER, z->adler);
  (void)ain0;
  if (ret == Z_OK && !produced && !consumed) ret = Z_BUF_ERROR;
  RET(ret);
}
