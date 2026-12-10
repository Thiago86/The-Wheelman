#include "runtime.h"
#include <stdlib.h>

typedef struct { uint32_t a; void (*f)(CPU *); } FT;
extern const FT functable[];
extern const unsigned functable_n;

volatile uint32_t rt_cur, rt_ri;
uint32_t rt_ring[1024];
extern const struct { uint32_t a; const char *n; } fnnames[];
extern const unsigned fnnames_n;
const char *rt_fn_name(uint32_t a) { unsigned lo = 0, hi = fnnames_n; while (lo < hi) { unsigned mid = (lo + hi) / 2; if (fnnames[mid].a < a) lo = mid + 1; else hi = mid; } return lo < fnnames_n && fnnames[lo].a == a ? fnnames[lo].n : "?"; }
void rt_dump_ring(int n) {
  fprintf(stderr,"[dbg] display_w=%u h=%u depth=%u\n",*(uint32_t*)(G+0x805898),*(uint32_t*)(G+0x805894),*(uint32_t*)(G+0x805890)); uint32_t end = rt_ri; for (int i = n; i >= 1; i--) { uint32_t a = rt_ring[(end - i) & 1023]; fprintf(stderr, "[ring] 0x%x %s\n", a, rt_fn_name(a)); } }
static FT *tab; static unsigned ntab;
static uint32_t *imp_addr;
static uint32_t data_top = GM_DATA_BASE;
static __thread uint32_t g_sp;
void rt_set_thread_stack(uint32_t sp) { g_sp = sp; }

static int ftcmp(const void *x, const void *y) {
  uint32_t a = ((const FT *)x)->a, b = ((const FT *)y)->a; return a < b ? -1 : a > b;
}

void rt_unimplemented(CPU *c, const char *name) {
  fprintf(stderr, "[rt] shim NAO IMPLEMENTADO: %s (r0=%x r1=%x r2=%x r3=%x lr=%x)\n", name, c->r[0], c->r[1], c->r[2], c->r[3], c->r[14]);
  exit(10);
}
void rt_unsupported(CPU *c, uint32_t addr, const char *why) {
  fprintf(stderr, "[rt] instrucao nao suportada em 0x%x: %s\n", addr, why); exit(11);
}
typedef struct { uint32_t a; void (*f)(CPU *); } DYN;
static DYN dyn[64]; static int ndyn;
uint32_t ld_register_func(void (*f)(CPU *)) {
  for (int i = 0; i < ndyn; i++) if (dyn[i].f == f) return dyn[i].a;
  dyn[ndyn].a = GM_IMPORT_BASE + 0x10000 + 4 * ndyn; dyn[ndyn].f = f; return dyn[ndyn++].a;
}
void ind_call(CPU *c, uint32_t t) {
  for (int i = 0; i < ndyn; i++) if (dyn[i].a == t) { dyn[i].f(c); return; }
  FT key = { t, 0 };
  const FT *f = (const FT *)bsearch(&key, tab, ntab, sizeof(FT), ftcmp);
  if (!f) { fprintf(stderr, "[rt] chamada indireta para endereco guest desconhecido 0x%x (lr=%x)\n", t, c->r[14]); exit(12); }
  f->f(c);
}

uint32_t ld_import_addr(unsigned i) { return imp_addr[i]; }
uint32_t ld_find_import(const char *n) {
  for (unsigned i = 0; i < ld_nnames; i++) if (!strcmp(ld_names[i], n)) return imp_addr[i];
  return 0;
}

int ld_load(const char *path) {
  FILE *f = fopen(path, "rb"); if (!f) { perror(path); return -1; }
  for (unsigned i = 0; i < ld_nsegs; i++) {
    const LdSeg *s = &ld_segs[i];
    fseek(f, s->fileoff, SEEK_SET);
    if (fread(G + s->vm, 1, s->filesize, f) != s->filesize) { fprintf(stderr, "leitura curta do segmento %u\n", i); return -1; }
  }
  fclose(f);
  /* tabela de funcoes: lifted + stubs + imports falsos */
  ntab = functable_n + ld_nnames;
  tab = (FT *)malloc(sizeof(FT) * ntab);
  memcpy(tab, functable, sizeof(FT) * functable_n);
  unsigned n = functable_n;
  imp_addr = (uint32_t *)calloc(ld_nnames, 4);
  for (unsigned i = 0; i < ld_nnames; i++) {
    if (ld_is_func[i]) { imp_addr[i] = GM_IMPORT_BASE + 4 * i; tab[n].a = imp_addr[i]; tab[n].f = ld_shim[i]; n++; }
    else { imp_addr[i] = data_top; data_top += 0x100; }
  }
  ntab = n; qsort(tab, ntab, sizeof(FT), ftcmp);
  for (unsigned i = 0; i < ld_nbinds; i++) { const LdBind *b = &ld_binds[i]; S32(b->addr, b->kind ? imp_addr[b->val] : b->val); }
  for (unsigned i = 0; i < ld_nrels; i++) { const LdBind *b = &ld_rels[i]; S32(b->addr, L32(b->addr) + (b->kind ? imp_addr[b->val] : b->val)); }
  g_sp = GM_STACK_TOP - 0x100;
  { extern void rt_init_std_streams(void); rt_init_std_streams(); }
  return 0;
}

void guest_call(CPU *c, uint32_t addr) { c->r[14] = 0xdead0000; ind_call(c, addr); }
uint32_t guest_call_args(uint32_t addr, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
  CPU c; memset(&c, 0, sizeof c);
  c.r[0] = a0; c.r[1] = a1; c.r[2] = a2; c.r[3] = a3; c.r[13] = g_sp;
  guest_call(&c, addr);
  return c.r[0];
}
void ld_run_inits(void) {
  for (unsigned i = 0; i < ld_ninits; i++) {
    fprintf(stderr, "[rt] init %u/%u @0x%x\n", i + 1, ld_ninits, ld_inits[i]);
    guest_call_args(ld_inits[i], 0, 0, 0, 0);
  }
}

uint32_t ld_alloc_data(uint32_t size) { uint32_t a = data_top; data_top += (size + 15) & ~15u; return a; }

/* ---- setjmp/longjmp: tabela de jmp_bufs do host indexada pelo endereco guest do jmp_buf ---- */
#include <pthread.h>
static RtJB jbtab[512]; static int njb; static pthread_mutex_t jb_mu = PTHREAD_MUTEX_INITIALIZER;
RtJB *rt_jb_get(uint32_t g) {
  pthread_mutex_lock(&jb_mu);
  for (int i = 0; i < njb; i++) if (jbtab[i].g == g) { pthread_mutex_unlock(&jb_mu); return &jbtab[i]; }
  if (njb == 512) njb = 0;   /* reaproveita (buffers antigos) */
  RtJB *j = &jbtab[njb++]; j->g = g; pthread_mutex_unlock(&jb_mu); return j;
}
SHIM(_longjmp) { RtJB *j = rt_jb_get(ARG(0)); int v = (int)ARG(1); longjmp(j->jb, v ? v : 1); }
