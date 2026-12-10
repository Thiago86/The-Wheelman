/* Decodificador PVRTC1 (2bpp/4bpp) -> RGBA8. GPUs nao-PowerVR (Android/PC) nao tem esse formato. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

static uint32_t twiddle(uint32_t ysize, uint32_t xsize, uint32_t y, uint32_t x) {
  uint32_t mn = ysize < xsize ? ysize : xsize, mx = ysize < xsize ? xsize : ysize, t = 0;
  uint32_t seg = 0;
  if (mn != mx) { /* retangular: segmentos quadrados ao longo do lado maior */
    if (ysize < xsize) { seg = x / ysize; x %= ysize; } else { seg = y / xsize; y %= xsize; }
    t = seg * mn * mn;
  }
  for (uint32_t s = 1, d = 1; s < mn; d <<= 2, s <<= 1) {
    if (y & s) t |= d << 1;
    if (x & s) t |= d;
  }
  return t;
}
typedef struct { int r, g, b, a; } C4;
static C4 colA(uint32_t w) {
  C4 c; w = (w >> 1) & 0x3fff;  /* 14 bits + bit de opacidade em 15 */
  return c;
}
static void unpack(uint32_t cw, C4 *A, C4 *B, int *mode) {
  *mode = cw & 1;
  uint32_t a = (cw >> 1) & 0x7fff, b = (cw >> 16) & 0xffff;
  if (a & 0x4000) { /* opaco: R5 G5 B4 */
    int r = (a >> 9) & 31, g = (a >> 4) & 31, bl = a & 15;
    A->r = (r << 3) | (r >> 2); A->g = (g << 3) | (g >> 2); bl = (bl << 1) | (bl >> 3); A->b = (bl << 3) | (bl >> 2); A->a = 255;
  } else { /* A3 R4 G4 B3 */
    int al = (a >> 11) & 7, r = (a >> 7) & 15, g = (a >> 3) & 15, bl = a & 7;
    A->a = (al << 5) | (al << 2) | (al >> 1); A->r = r * 17; A->g = g * 17;
    bl = (bl << 2) | (bl >> 1); A->b = (bl << 3) | (bl >> 2);
  }
  if (b & 0x8000) { /* opaco: R5 G5 B5 */
    int r = (b >> 10) & 31, g = (b >> 5) & 31, bl = b & 31;
    B->r = (r << 3) | (r >> 2); B->g = (g << 3) | (g >> 2); B->b = (bl << 3) | (bl >> 2); B->a = 255;
  } else { /* A3 R4 G4 B4 */
    int al = (b >> 12) & 7, r = (b >> 8) & 15, g = (b >> 4) & 15, bl = b & 15;
    B->a = (al << 5) | (al << 2) | (al >> 1); B->r = r * 17; B->g = g * 17; B->b = bl * 17;
  }
}
int pvrtc_decode(const uint8_t *d, int W, int H, int bpp, int has_alpha, uint8_t *out) {
  int bw = bpp == 2 ? 8 : 4, bh = 4;            /* pixels por bloco */
  int nbx = W / bw, nby = H / bh;
  if (nbx < 2) nbx = 2; if (nby < 2) nby = 2;     /* minimo 2x2 blocos */
  const uint32_t *blk = (const uint32_t *)d;
  static const int mod4[4] = {0, 3, 5, 8};
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    /* posicao em unidades de bloco, centros dos blocos em (i+0.5)*bw */
    float fx = (x + 0.5f - bw * 0.5f) / bw, fy = (y + 0.5f - bh * 0.5f) / bh;
    int ix = (int)(fx < 0 ? fx - 1 : fx); if (fx < 0 && fx == (int)fx) ix = (int)fx;
    int iy = (int)(fy < 0 ? fy - 1 : fy);
    float ux = fx - ix, uy = fy - iy;
    float accA[4] = {0}, accB[4] = {0}; int modeHere = 0, punch = 0;
    for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
      int bx = ((ix + i) % nbx + nbx) % nbx, by = ((iy + j) % nby + nby) % nby;
      uint32_t idx = twiddle(nbx, nby, bx, by);
      C4 A, B; int m; unpack(blk[idx * 2 + 1], &A, &B, &m);
      float wgt = (i ? ux : 1 - ux) * (j ? uy : 1 - uy);
      accA[0] += A.r * wgt; accA[1] += A.g * wgt; accA[2] += A.b * wgt; accA[3] += A.a * wgt;
      accB[0] += B.r * wgt; accB[1] += B.g * wgt; accB[2] += B.b * wgt; accB[3] += B.a * wgt;
    }
    /* modulacao do bloco que contem o pixel */
    int bx = x / bw, by = y / bh; if (bx >= nbx) bx = nbx - 1; if (by >= nby) by = nby - 1;
    uint32_t idx = twiddle(nbx, nby, bx, by);
    uint32_t mw = blk[idx * 2], cw = blk[idx * 2 + 1]; modeHere = cw & 1;
    int px = x % bw, py = y % bh; float m;
    if (bpp == 4) {
      int v = (mw >> ((py * 4 + px) * 2)) & 3; m = mod4[v] / 8.0f;
      if (modeHere) { static const int pm[4] = {0, 4, 4, 8}; m = pm[v] / 8.0f; punch = (v == 2); }
    } else {
      /* 2bpp: 1 bit por pixel (modo 0): 0 -> A, 1 -> B (aprox. sem interpolacao de modulacao) */
      int v = (mw >> (py * 8 + px)) & 1; m = v ? 1.0f : 0.0f;
      (void)modeHere;
    }
    uint8_t *o = out + (y * W + x) * 4;
    for (int k = 0; k < 4; k++) { if (k == 3 && !has_alpha) { o[3] = 255; continue; } float v = accA[k] * (1 - m) + accB[k] * m; o[k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f); }
    if (punch && has_alpha) o[3] = 0;
  }
  return 0;
}
