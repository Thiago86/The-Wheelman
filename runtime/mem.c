/* Memoria do guest: bloco de 4 GB reservado; alocador simples por classes de tamanho. */
#include "runtime.h"
#include <pthread.h>
static pthread_mutex_t heap_mu = PTHREAD_MUTEX_INITIALIZER;
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

uint8_t *G;
static uint32_t heap_top = GM_HEAP_BASE;
static uint32_t committed_heap = GM_HEAP_BASE;

#ifdef _WIN32
#include <windows.h>
/* Como no Linux (mmap NORESERVE), acessos a paginas nao comprometidas do guest viram zeros em vez de crash. */
static LONG WINAPI guest_fault(EXCEPTION_POINTERS *e) {
  EXCEPTION_RECORD *r = e->ExceptionRecord;
  if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
  uintptr_t a = (uintptr_t)r->ExceptionInformation[1], b = (uintptr_t)G;
  if (a < b || a >= b + (1ull << 32)) return EXCEPTION_CONTINUE_SEARCH;
  uintptr_t pg = a & ~(uintptr_t)0xffff;
  if (!VirtualAlloc((void *)pg, 0x10000, MEM_COMMIT, PAGE_READWRITE)) return EXCEPTION_CONTINUE_SEARCH;
  static int n; if (n++ < 8) fprintf(stderr, "[mem] pagina guest 0x%x comprometida sob demanda\n", (unsigned)(a - b));
  return EXCEPTION_CONTINUE_EXECUTION;
}
#endif
void mem_commit(uint32_t addr, uint32_t size) {
#ifdef _WIN32
  if (!VirtualAlloc(G + addr, size, MEM_COMMIT, PAGE_READWRITE)) { fprintf(stderr, "commit falhou %x+%x\n", addr, size); exit(4); }
#else
  (void)addr; (void)size;
#endif
}

void mem_init(void) {
#ifdef _WIN32
  G = (uint8_t *)VirtualAlloc(NULL, 1ull << 32, MEM_RESERVE, PAGE_READWRITE);
  if (!G) { fprintf(stderr, "reserva de 4GB falhou\n"); exit(4); }
  mem_commit(0, GM_IMAGE_END);
  mem_commit(GM_DATA_BASE, GM_DATA_SIZE);
  mem_commit(GM_STACK_TOP - GM_STACK_SIZE, GM_STACK_SIZE);
  AddVectoredExceptionHandler(1, guest_fault);
#else
  G = (uint8_t *)mmap(NULL, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (G == (uint8_t *)MAP_FAILED) { perror("mmap 4GB"); exit(4); }
#endif
}

/* cabecalho de 16 bytes antes de cada bloco: [classe][tamanho pedido][-][-] */
#define NCLS 32
static uint32_t freelist[NCLS];
static int cls_of(uint32_t n) { int k = 4; while (((uint32_t)1 << k) < n && k < 31) k++; return k; }

uint32_t gmalloc(uint32_t size) {
  pthread_mutex_lock(&heap_mu);
  if (!size) size = 1;
  int k = cls_of(size + 16);
  uint32_t p = freelist[k];
  if (p) { freelist[k] = L32(p); }
  else {
    uint32_t sz = (uint32_t)1 << k;
    p = heap_top; heap_top += sz;
    if (heap_top > GM_HEAP_END) { fprintf(stderr, "guest sem memoria\n"); exit(5); }
#ifdef _WIN32
    if (heap_top > committed_heap) {
      uint32_t need = (heap_top - committed_heap + 0xfffff) & ~0xfffffu;
      mem_commit(committed_heap, need); committed_heap += need;
    }
#endif
  }
  S32(p, k); S32(p + 4, size);
  uint32_t u = p + 16;
  memset(G + u, 0, ((uint32_t)1 << k) - 16);
  pthread_mutex_unlock(&heap_mu);
  return u;
}
void gfree(uint32_t u) {
  if (!u) return;
  pthread_mutex_lock(&heap_mu);
  uint32_t p = u - 16;
  if (u < 16 || u >= heap_top) { pthread_mutex_unlock(&heap_mu); if (getenv("DRIVER_TRACE_MEM")) fprintf(stderr, "[mem] free invalido %08x\n", u); return; }
  int k = (int)L32(p);
  if (k < 4 || k >= NCLS) { pthread_mutex_unlock(&heap_mu); if (getenv("DRIVER_TRACE_MEM")) fprintf(stderr, "[mem] free de bloco invalido %08x k=%d\n", u, k); return; }
  if (L32(p + 8) == (uint32_t)k && (uint32_t)k < NCLS && 0) {}
  S32(p, freelist[k]); freelist[k] = p; /* reutiliza o campo da classe como link: reescrito ao realocar */
  S32(p + 8, k);
  pthread_mutex_unlock(&heap_mu);
}
uint32_t gsize(uint32_t u) { return L32(u - 12); }
uint32_t grealloc(uint32_t u, uint32_t size) {
  if (!u) return gmalloc(size);
  uint32_t old = gsize(u); uint32_t n = gmalloc(size);
  memcpy(G + n, G + u, old < size ? old : size);
  gfree(u); return n;
}
