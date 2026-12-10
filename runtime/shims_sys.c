/* libc: stdio, tempo, strings, pthread, CoreFoundation basico. ABI iOS ARM (softfp). */
#include "runtime.h"
#include <math.h>
#include <time.h>
#include <ctype.h>
#include <pthread.h>
#ifdef _WIN32
#include <windows.h>
#include <sys/time.h>
#else
#include <sys/time.h>
#include <unistd.h>
#endif

const char *rt_app_dir = ".";   /* pasta do Driver.app, definida pelo main */

/* ---------- leitura de argumentos variadicos ---------- */
typedef struct { CPU *c; int reg; uint32_t sp; uint32_t va; int use_va; } VA;
static uint32_t va_next(VA *a) {
  if (a->use_va) { uint32_t v = L32(a->va); a->va += 4; return v; }
  if (a->reg < 4) return a->c->r[a->reg++];
  uint32_t v = L32(a->sp); a->sp += 4; return v;
}
static double va_double(VA *a) { uint32_t lo = va_next(a), hi = va_next(a); uint64_t u = (uint64_t)hi << 32 | lo; double d; memcpy(&d, &u, 8); return d; }
static VA va_regs(CPU *c, int first) { VA a = { c, first, c->r[13], 0, 0 }; return a; }
static VA va_list_of(CPU *c, uint32_t ptr) { VA a = { c, 0, 0, ptr, 1 }; return a; }

static int gfmt(char *out, size_t cap, const char *f, VA *a) {
  size_t n = 0; char tmp[512];
#define PUT(s, l) do { size_t L_ = (l); if (n + L_ < cap) memcpy(out + n, s, L_); n += L_; } while (0)
  while (*f) {
    if (*f != '%') { PUT(f, 1); f++; continue; }
    char spec[32]; int k = 0; spec[k++] = *f++;
    while (strchr("-+ #0123456789.", *f) && k < 20) spec[k++] = *f++;
    int ll = 0, h = 0;
    while (*f == 'l' || *f == 'h' || *f == 'z' || *f == 't' || *f == 'j') { if (*f == 'l') ll++; if (*f == 'h') h++; f++; }
    char t = *f ? *f++ : 0; int len = 0;
    if (t == '%') { PUT("%", 1); continue; }
    if (t == '@') { const char *s = objc_cstr(va_next(a)); PUT(s, strlen(s)); continue; }
    if (t == 's') { uint32_t p = va_next(a); spec[k] = 's'; spec[k + 1] = 0; len = snprintf(tmp, sizeof tmp, spec, p ? GSTR(p) : "(null)"); }
    else if (t == 'c') { spec[k] = 'c'; spec[k + 1] = 0; len = snprintf(tmp, sizeof tmp, spec, (int)va_next(a)); }
    else if (strchr("fFeEgG", t)) { spec[k] = t; spec[k + 1] = 0; len = snprintf(tmp, sizeof tmp, spec, va_double(a)); }
    else if (t == 'p') { len = snprintf(tmp, sizeof tmp, "0x%x", va_next(a)); }
    else if (strchr("diuxXo", t)) {
      if (ll >= 2) { uint32_t lo = va_next(a), hi = va_next(a); unsigned long long v = (unsigned long long)hi << 32 | lo;
        spec[k] = 'l'; spec[k + 1] = 'l'; spec[k + 2] = t; spec[k + 3] = 0; len = snprintf(tmp, sizeof tmp, spec, v); }
      else { uint32_t v = va_next(a); spec[k] = t; spec[k + 1] = 0;
        if (t == 'd' || t == 'i') len = snprintf(tmp, sizeof tmp, spec, h == 1 ? (int)(int16_t)v : h >= 2 ? (int)(int8_t)v : (int)v);
        else len = snprintf(tmp, sizeof tmp, spec, h == 1 ? (unsigned)(uint16_t)v : h >= 2 ? (unsigned)(uint8_t)v : (unsigned)v); }
    } else continue;
    PUT(tmp, (size_t)len);
  }
  if (cap) out[n < cap ? n : cap - 1] = 0;
  return (int)n;
}

/* ---------- FILE* ---------- */
#define MAXF 256
static FILE *ftab[MAXF];
static FILE *hf(uint32_t h) {
  if (h == 1) return stdin; if (h == 2) return stdout; if (h == 3) return stderr;
  if (h >= 0x100 && h < 0x100 + MAXF) return ftab[h - 0x100];
  return NULL;
}
void rt_init_std_streams(void) {
  uint32_t a;
  if ((a = ld_find_import("___stdinp"))) S32(a, 1);
  if ((a = ld_find_import("___stdoutp"))) S32(a, 2);
  if ((a = ld_find_import("___stderrp"))) S32(a, 3);
}
SHIM(_fopen) {
  const char *p = GSTR(ARG(0)); FILE *f = fopen(p, GSTR(ARG(1)));
  if (getenv("DRIVER_TRACE_IO")) fprintf(stderr, "[io] fopen(%s,%s) -> %s\n", p, GSTR(ARG(1)), f ? "ok" : "FALHOU");
  if (!f) { RET(0); return; }
  for (int i = 0; i < MAXF; i++) if (!ftab[i]) { ftab[i] = f; RET(0x100 + i); return; }
  fclose(f); RET(0);
}
SHIM(_fclose) { uint32_t h = ARG(0); FILE *f = hf(h); if (f && h >= 0x100) { fclose(f); ftab[h - 0x100] = 0; } RET(0); }
SHIM(_fread) { FILE *f = hf(ARG(3)); RET(f ? fread(GP(ARG(0)), ARG(1), ARG(2), f) : 0); }
SHIM(_fwrite) { FILE *f = hf(ARG(3)); RET(f ? fwrite(GP(ARG(0)), ARG(1), ARG(2), f) : 0); }
SHIM(_fseek) { FILE *f = hf(ARG(0)); RET(f ? fseek(f, (long)(int32_t)ARG(1), (int)ARG(2)) : -1); }
SHIM(_ftell) { FILE *f = hf(ARG(0)); RET(f ? ftell(f) : -1); }
SHIM(_rewind) { FILE *f = hf(ARG(0)); if (f) rewind(f); }
SHIM(_feof) { FILE *f = hf(ARG(0)); RET(f ? feof(f) : 1); }
SHIM(_clearerr) { FILE *f = hf(ARG(0)); if (f) clearerr(f); }
SHIM(_fflush) { FILE *f = hf(ARG(0)); if (f) fflush(f); RET(0); }
SHIM(_fgetc) { FILE *f = hf(ARG(0)); RET(f ? fgetc(f) : -1); }
SHIM(_fgets) { FILE *f = hf(ARG(2)); RET(f && fgets((char *)GP(ARG(0)), (int)ARG(1), f) ? ARG(0) : 0); }
SHIM(_fputs) { FILE *f = hf(ARG(1)); RET(f ? fputs(GSTR(ARG(0)), f) : -1); }
SHIM(_puts) { puts(GSTR(ARG(0))); RET(0); }
SHIM(_perror) { perror(GSTR(ARG(0))); }
SHIM(_remove) { RET(remove(GSTR(ARG(0)))); }
SHIM(_printf) { char b[4096]; VA a = va_regs(c, 1); int n = gfmt(b, sizeof b, GSTR(ARG(0)), &a); fputs(b, stdout); RET(n); }
SHIM(_fprintf) { char b[4096]; VA a = va_regs(c, 2); int n = gfmt(b, sizeof b, GSTR(ARG(1)), &a); FILE *f = hf(ARG(0)); if (f) fputs(b, f); RET(n); }
SHIM(_sprintf) { char b[8192]; VA a = va_regs(c, 2); int n = gfmt(b, sizeof b, GSTR(ARG(1)), &a); if (getenv("DRIVER_TRACE_IO")) fprintf(stderr, "[io] sprintf -> \"%s\"\n", b); memcpy(GP(ARG(0)), b, (size_t)n + 1); RET(n); }
SHIM(_snprintf) { VA a = va_regs(c, 3); uint32_t cap = ARG(1); char *o = (char *)GP(ARG(0)); RET(gfmt(o, cap, GSTR(ARG(2)), &a)); }
SHIM(_vsnprintf) { VA a = va_list_of(c, ARG(3)); RET(gfmt((char *)GP(ARG(0)), ARG(1), GSTR(ARG(2)), &a)); }
SHIM(_NSLog) { char b[4096]; VA a = va_regs(c, 1); gfmt(b, sizeof b, objc_cstr(ARG(0)), &a); fprintf(stderr, "[NSLog] %s\n", b); }
SHIM(_sscanf) { /* so %d/%f/%s simples */
  const char *s = GSTR(ARG(0)), *f = GSTR(ARG(1)); VA a = va_regs(c, 2); int cnt = 0;
  while (*f) {
    if (isspace((unsigned char)*f)) { while (isspace((unsigned char)*s)) s++; f++; continue; }
    if (*f != '%') { if (*s != *f) break; s++; f++; continue; }
    f++; int l = 0; while (*f == 'l') { l++; f++; } char t = *f++; char *e;
    while (isspace((unsigned char)*s) && t != 'c') s++;
    if (t == 'd') { long v = strtol(s, &e, 10); if (e == s) break; S32(va_next(&a), (uint32_t)v); s = e; cnt++; }
    else if (t == 'x') { long v = strtol(s, &e, 16); if (e == s) break; S32(va_next(&a), (uint32_t)v); s = e; cnt++; }
    else if (t == 'f') { double v = strtod(s, &e); if (e == s) break; uint32_t p = va_next(&a); if (l) memcpy(G + p, &v, 8); else { float fv = (float)v; memcpy(G + p, &fv, 4); } s = e; cnt++; }
    else if (t == 's') { uint32_t p = va_next(&a); int i = 0; while (*s && !isspace((unsigned char)*s)) G[p + i++] = (uint8_t)*s++; G[p + i] = 0; cnt++; }
    else break;
  }
  RET(cnt);
}
SHIM(_fscanf) { RET(0); }

/* ---------- strings / numeros ---------- */
SHIM(_strchr) { const char *r = strchr(GSTR(ARG(0)), (int)ARG(1)); RET(r ? (uint32_t)(r - (const char *)G) : 0); }
SHIM(_strrchr) { const char *r = strrchr(GSTR(ARG(0)), (int)ARG(1)); RET(r ? (uint32_t)(r - (const char *)G) : 0); }
SHIM(_strstr) { const char *r = strstr(GSTR(ARG(0)), GSTR(ARG(1))); RET(r ? (uint32_t)(r - (const char *)G) : 0); }
SHIM(_memchr) { const void *r = memchr(GP(ARG(0)), (int)ARG(1), ARG(2)); RET(r ? (uint32_t)((const char *)r - (const char *)G) : 0); }
static int ci(int x) { return tolower((unsigned char)x); }
SHIM(_strcasecmp) { const char *a = GSTR(ARG(0)), *b = GSTR(ARG(1)); while (*a && ci(*a) == ci(*b)) { a++; b++; } RET(ci(*a) - ci(*b)); }
SHIM(_strncasecmp) { const char *a = GSTR(ARG(0)), *b = GSTR(ARG(1)); uint32_t n = ARG(2); while (n && *a && ci(*a) == ci(*b)) { a++; b++; n--; } RET(n ? ci(*a) - ci(*b) : 0); }
SHIM(___tolower) { RET(tolower((int)ARG(0))); }
SHIM(___toupper) { RET(toupper((int)ARG(0))); }
SHIM(_atoi) { RET(atoi(GSTR(ARG(0)))); }
SHIM(_atol) { RET(atol(GSTR(ARG(0)))); }
SHIM(_atof) { RETD(c, atof(GSTR(ARG(0)))); }
SHIM(_strtol) { char *e; long v = strtol(GSTR(ARG(0)), &e, (int)ARG(2)); if (ARG(1)) S32(ARG(1), (uint32_t)(e - (char *)G)); RET(v); }
SHIM(_strtod) { char *e; double v = strtod(GSTR(ARG(0)), &e); if (ARG(1)) S32(ARG(1), (uint32_t)(e - (char *)G)); RETD(c, v); }
SHIM(_rand) { RET(rand()); }
SHIM(_srand) { srand(ARG(0)); }
SHIM(_fmax) { RETD(c, fmax(ARGD(c, 0), ARGD(c, 2))); }
SHIM(_fmin) { RETD(c, fmin(ARGD(c, 0), ARGD(c, 2))); }
SHIM(_log2) { RETD(c, log2(ARGD(c, 0))); }
SHIM(_roundf) { float f; uint32_t u = c->r[0]; memcpy(&f, &u, 4); f = roundf(f); memcpy(&u, &f, 4); c->r[0] = u; }
SHIM(_fesetround) { RET(0); }
SHIM(___floatundidf) { uint64_t v = (uint64_t)c->r[1] << 32 | c->r[0]; RETD(c, (double)v); }
static uint32_t errno_cell;
SHIM(___error) { if (!errno_cell) errno_cell = gmalloc(4); RET(errno_cell); }
SHIM(_qsort) { /* base, n, size, cmp(guest) : ordenacao por insercao chamando o comparador guest */
  uint32_t base = ARG(0), n = ARG(1), sz = ARG(2), cmp = ARG(3);
  uint32_t tmp = gmalloc(sz);
  for (uint32_t i = 1; i < n; i++) {
    memcpy(G + tmp, G + base + i * sz, sz); int32_t j = (int32_t)i - 1;
    while (j >= 0 && (int32_t)guest_call_args(cmp, base + (uint32_t)j * sz, tmp, 0, 0) > 0) { memcpy(G + base + (uint32_t)(j + 1) * sz, G + base + (uint32_t)j * sz, sz); j--; }
    memcpy(G + base + (uint32_t)(j + 1) * sz, G + tmp, sz);
  }
  gfree(tmp);
}

/* ---------- tempo ---------- */
SHIM(_gettimeofday) { struct timeval tv; gettimeofday(&tv, 0); if (ARG(0)) { S32(ARG(0), (uint32_t)tv.tv_sec); S32(ARG(0) + 4, (uint32_t)tv.tv_usec); } RET(0); }
SHIM(_time) { uint32_t t = (uint32_t)time(0); if (ARG(0)) S32(ARG(0), t); RET(t); }
SHIM(_localtime) { time_t t = (time_t)(int32_t)L32(ARG(0)); struct tm *m = localtime(&t); static uint32_t g; if (!g) g = gmalloc(64);
  int *f = (int *)(G + g); f[0] = m->tm_sec; f[1] = m->tm_min; f[2] = m->tm_hour; f[3] = m->tm_mday; f[4] = m->tm_mon; f[5] = m->tm_year; f[6] = m->tm_wday; f[7] = m->tm_yday; f[8] = m->tm_isdst; RET(g); }
extern int video_playing(void); extern void rt_gl_video_pump(void);
/* dorme em fatias; durante um filme a thread do jogo (dona do contexto GL) apresenta os quadros do video entre as fatias */
static void sleep_pump_us(double us) {
  while (us > 0) {
    double s = video_playing() ? (us > 4000 ? 4000 : us) : us;
#ifdef _WIN32
    Sleep((DWORD)(s / 1000 + 0.5));
#else
    usleep((useconds_t)s);
#endif
    us -= s; if (video_playing()) rt_gl_video_pump();
  }
}
#ifdef _WIN32
SHIM(_usleep) { sleep_pump_us(ARG(0)); RET(0); }
SHIM(_sleep) { sleep_pump_us(ARG(0) * 1e6); RET(0); }
#else
SHIM(_usleep) { sleep_pump_us(ARG(0)); RET(0); }
SHIM(_sleep) { sleep_pump_us(ARG(0) * 1e6); RET(0); }
#endif
SHIM(_sysctlbyname) { RET(-1); }
SHIM(_exit) { fprintf(stderr, "[rt] guest chamou exit(%d)\n", (int)ARG(0)); exit((int)ARG(0)); }

/* ---------- arquivos POSIX (mmap emulado por copia) ---------- */
#define MAXFD 256
static struct { FILE *f; long size; long pos; } fdt[MAXFD];
static pthread_mutex_t fdmu = PTHREAD_MUTEX_INITIALIZER;
static int fd_ok(int fd) { fd -= 100; return fd >= 0 && fd < MAXFD && fdt[fd].f; }
SHIM(_open) {
  const char *p = GSTR(ARG(0)); uint32_t fl = ARG(1);
  FILE *f = (fl & 3) == 0 ? fopen(p, "rb") : NULL; /* somente leitura (O_RDONLY) */
  if (getenv("DRIVER_TRACE_IO")) fprintf(stderr, "[io] open(%s) -> %s\n", p, f ? "ok" : "FALHOU");
  if (!f) { RET(-1); return; }
  pthread_mutex_lock(&fdmu);
  int k; for (k = 0; k < MAXFD && fdt[k].f; k++) ;
  if (k == MAXFD) { pthread_mutex_unlock(&fdmu); fclose(f); RET(-1); return; }
  fseek(f, 0, SEEK_END); fdt[k].f = f; fdt[k].size = ftell(f); fdt[k].pos = 0; fseek(f, 0, SEEK_SET);
  pthread_mutex_unlock(&fdmu);
  RET(100 + k);
}
SHIM(_close) {
  int fd = (int)ARG(0);
  pthread_mutex_lock(&fdmu);
  if (fd_ok(fd)) { fclose(fdt[fd - 100].f); fdt[fd - 100].f = NULL; }
  pthread_mutex_unlock(&fdmu);
  RET(0);
}
SHIM(_lseek) {
  /* ABI iOS armv6: lseek(fd=r0, off64=r1:r2 (lo,hi), whence=r3); retorno 64 bits em r0:r1 */
  int fd = (int)ARG(0); int64_t off = (int64_t)(((uint64_t)ARG(2) << 32) | ARG(1)); int wh = (int)ARG(3);
  if (!fd_ok(fd)) { RET(-1); c->r[1] = 0xffffffffu; return; }
  long np = wh == 0 ? (long)off : wh == 1 ? fdt[fd - 100].pos + (long)off : fdt[fd - 100].size + (long)off;
  if (np < 0) { RET(-1); c->r[1] = 0xffffffffu; return; }
  fdt[fd - 100].pos = np; RET((uint32_t)np); c->r[1] = (uint32_t)((uint64_t)np >> 32);
}
SHIM(_read) {
  int fd = (int)ARG(0); uint32_t buf = ARG(1), n = ARG(2);
  if (!fd_ok(fd)) { RET(-1); return; }
  pthread_mutex_lock(&fdmu);
  fseek(fdt[fd - 100].f, fdt[fd - 100].pos, SEEK_SET);
  size_t r = fread(GP(buf), 1, n, fdt[fd - 100].f); fdt[fd - 100].pos += (long)r;
  pthread_mutex_unlock(&fdmu);
  RET(r);
}
SHIM(_chdir) { RET(0); }
/* mmap emulado: aloca memoria guest e copia o arquivo (offset em r?; ABI: addr,len,prot,flags,fd(stack0),off(stack1..2)) */
SHIM(_mmap) {
  uint32_t len = ARG(1); int fd = (int)ARG(4);
  uint64_t off = ((uint64_t)ARG(6) << 32) | ARG(5);
  if (!fd_ok(fd)) { RET(-1); return; }
  uint32_t p = gmalloc(len + 16);
  pthread_mutex_lock(&fdmu);
  fseek(fdt[fd - 100].f, (long)off, SEEK_SET);
  size_t r = fread(GP(p), 1, len, fdt[fd - 100].f); (void)r;
  pthread_mutex_unlock(&fdmu);
  if (getenv("DRIVER_TRACE_IO")) fprintf(stderr, "[io] mmap(fd=%d,len=%u,off=%llu) -> %x\n", fd, len, (unsigned long long)off, p);
  RET(p);
}
SHIM(_munmap) { gfree(ARG(0)); RET(0); }

/* ---------- pthread (threads reais do host; mutex guest guarda indice) ---------- */
#define MAXM 1024
static pthread_mutex_t *mtab[MAXM]; static int nm = 1;
static pthread_mutex_t mm = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t *M(uint32_t p) {
  uint32_t i = L32(p);
  if (!i) { pthread_mutex_lock(&mm); i = L32(p); if (!i) { pthread_mutex_t *x = (pthread_mutex_t *)malloc(sizeof *x); pthread_mutexattr_t at; pthread_mutexattr_init(&at); pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(x, &at); mtab[nm] = x; i = (uint32_t)nm++; S32(p, i); } pthread_mutex_unlock(&mm); }
  return mtab[i];
}
SHIM(_pthread_mutexattr_init) { RET(0); }
SHIM(_pthread_mutexattr_settype) { RET(0); }
SHIM(_pthread_attr_init) { S32(ARG(0), 0); RET(0); }
SHIM(_pthread_attr_setstacksize) { S32(ARG(0), ARG(1)); RET(0); }
SHIM(_pthread_mutex_init) { S32(ARG(0), 0); (void)M(ARG(0)); RET(0); }
SHIM(_pthread_mutex_destroy) { RET(0); }
SHIM(_pthread_mutex_lock) { pthread_mutex_lock(M(ARG(0))); RET(0); }
SHIM(_pthread_mutex_unlock) { pthread_mutex_unlock(M(ARG(0))); RET(0); }
SHIM(_pthread_mutex_trylock) { RET(pthread_mutex_trylock(M(ARG(0)))); }
typedef struct { uint32_t fn, arg, stack_top; } TArg;
static void *thread_main(void *p) {
  TArg t = *(TArg *)p; free(p);
  extern void rt_set_thread_stack(uint32_t);
  rt_set_thread_stack(t.stack_top);
  if (getenv("DRIVER_TRACE_IO")) fprintf(stderr, "[thr] inicio fn=0x%x\n", t.fn);
  guest_call_args(t.fn, t.arg, 0, 0, 0);
  if (getenv("DRIVER_TRACE_IO")) { fprintf(stderr, "[thr] fim fn=0x%x\n", t.fn); extern void rt_dump_ring(int); if (getenv("DRIVER_TRACE_RING")) rt_dump_ring(60); }
  return 0;
}
static pthread_t jtab[MAXM]; static int nj = 1;
SHIM(_pthread_create) { /* thread*, attr*, fn, arg */
  uint32_t ss = ARG(1) ? L32(ARG(1)) : 0; if (ss < 0x10000) ss = 0x80000;
  uint32_t stk = gmalloc(ss);
  TArg *t = (TArg *)malloc(sizeof *t); t->fn = ARG(2); t->arg = ARG(3); t->stack_top = stk + ss - 0x40;
  pthread_t th; pthread_attr_t pa; pthread_attr_init(&pa); pthread_attr_setstacksize(&pa, (size_t)32 << 20);   /* recursao profunda do codigo recompilado */
  int r = pthread_create(&th, &pa, thread_main, t);
  if (!r) { jtab[nj] = th; S32(ARG(0), (uint32_t)nj++); }
  RET(r);
}
SHIM(_pthread_join) { uint32_t i = ARG(0); if (i && i < (uint32_t)nj) pthread_join(jtab[i], 0); RET(0); }

/* ---------- CoreFoundation minimo ---------- */
static uint32_t mk_url(const char *path) { uint32_t o = gmalloc(16), s = gmalloc((uint32_t)strlen(path) + 1); memcpy(G + s, path, strlen(path) + 1); S32(o + 4, s); return o; }
SHIM(_CFBundleGetMainBundle) { static uint32_t b; if (!b) b = gmalloc(16); RET(b); }
SHIM(_CFBundleCopyResourcesDirectoryURL) { RET(mk_url(rt_app_dir)); }
SHIM(_CFURLCreateFromFileSystemRepresentation) { RET(mk_url(GSTR(ARG(1)))); }
SHIM(_CFURLGetFileSystemRepresentation) { const char *p = GSTR(L32(ARG(0) + 4)); uint32_t cap = ARG(3); if (strlen(p) + 1 > cap) RET(0); else { strcpy((char *)GP(ARG(2)), p); RET(1); } }
SHIM(_CFRelease) { }
SHIM(_CFRunLoopRunInMode) { /* mode, seconds(double r2:r3), returnAfterHandled */
  double s = ARGD(c, 1);
  sleep_pump_us(s * 1e6);
  RET(3);
}
static void setf(uint32_t a, int i, float v) { memcpy(G + a + 4 * i, &v, 4); }
static float getf(uint32_t a, int i) { float v; memcpy(&v, G + a + 4 * i, 4); return v; }
static float fa(CPU *c, int i) { float f; uint32_t u = c->r[i]; memcpy(&f, &u, 4); return f; }
SHIM(_CGAffineTransformMakeTranslation) { uint32_t o = c->r[0]; setf(o, 0, 1); setf(o, 1, 0); setf(o, 2, 0); setf(o, 3, 1); setf(o, 4, fa(c, 1)); setf(o, 5, fa(c, 2)); }
SHIM(_CGAffineTransformRotate) { /* ret, t(6 floats: r1,r2,r3,stack0..2), angle(stack3) */
  uint32_t o = c->r[0]; float t[6] = { fa(c, 1), fa(c, 2), fa(c, 3), getf(c->r[13], 0), getf(c->r[13], 1), getf(c->r[13], 2) };
  float ang = getf(c->r[13], 3), s = sinf(ang), co = cosf(ang);
  setf(o, 0, co * t[0] + s * t[2]); setf(o, 1, co * t[1] + s * t[3]); setf(o, 2, -s * t[0] + co * t[2]); setf(o, 3, -s * t[1] + co * t[3]); setf(o, 4, t[4]); setf(o, 5, t[5]);
}

void rt_sleep_ms(int ms) {
#ifdef _WIN32
  Sleep((DWORD)ms);
#else
  usleep((useconds_t)ms * 1000);
#endif
}


