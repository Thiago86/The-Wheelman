/* Executavel de teste no host (x86_64/arm64): carrega a imagem e roda os inicializadores. */
#include "runtime.h"
extern const unsigned ld_main_addr;
extern const char *rt_app_dir;
#include <pthread.h>
#ifdef _WIN32
#include <direct.h>
#define RT_CHDIR _chdir
#define RT_MKDIR(p) _mkdir(p)
#else
#include <unistd.h>
#include <sys/stat.h>
#define RT_CHDIR chdir
#define RT_MKDIR(p) mkdir(p, 0755)
#endif

/* captura de falhas: imprime endereco do erro, funcao guest corrente e ultimas funcoes */
extern void rt_dump_ring(int);
extern const char *rt_fn_name(uint32_t);
#ifdef _WIN32
#include <windows.h>
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *e) {
  EXCEPTION_RECORD *r = e->ExceptionRecord;
  fprintf(stderr, "\n[CRASH] excecao 0x%lx em host=%p", (unsigned long)r->ExceptionCode, r->ExceptionAddress);
  if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
    fprintf(stderr, " (%s endereco %p)", r->ExceptionInformation[0] ? "escrita" : "leitura", (void*)r->ExceptionInformation[1]);
  fprintf(stderr, "\n[CRASH] fn guest=0x%x %s\n", rt_cur, rt_fn_name(rt_cur));
  rt_dump_ring(40); fflush(stderr);
  return EXCEPTION_EXECUTE_HANDLER;
}
static void install_crash(void) { SetUnhandledExceptionFilter(crash_filter); }
#else
#include <signal.h>
#ifdef RT_ANDROID
#include <ucontext.h>
#include <dlfcn.h>
extern void rt_android_bt(void);
static void crash_sa(int s, siginfo_t *si, void *uc_) {
  unsigned long long pc = 0;
#ifdef __aarch64__
  pc = ((ucontext_t *)uc_)->uc_mcontext.pc;
#else
  (void)uc_;
#endif
  Dl_info di; const char *lib = "?", *nm = "?"; unsigned long long off = pc;
  if (pc && dladdr((void *)pc, &di)) { if (di.dli_fname) lib = strrchr(di.dli_fname, '/') ? strrchr(di.dli_fname, '/') + 1 : di.dli_fname; if (di.dli_sname) nm = di.dli_sname; off = pc - (unsigned long long)(uintptr_t)di.dli_fbase; }
  fprintf(stderr, "\n[CRASH] sinal %d addr=%p codigo=%d pc=%s+0x%llx %s fn guest=0x%x %s\n", s, si->si_addr, si->si_code, lib, off, nm, rt_cur, rt_fn_name(rt_cur));
  rt_android_bt();
  rt_dump_ring(40); fflush(stderr); _exit(139);
}
static void install_crash(void) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = crash_sa; sa.sa_flags = SA_SIGINFO; sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); }
#else
static void crash_sig(int s) { fprintf(stderr, "\n[CRASH] sinal %d fn guest=0x%x %s\n", s, rt_cur, rt_fn_name(rt_cur)); rt_dump_ring(40); _exit(139); }
static void install_crash(void) { signal(SIGSEGV, crash_sig); signal(SIGBUS, crash_sig); }
#endif
#endif
extern void rt_sleep_ms(int);
static void *sampler(void *p) { (void)p; for (;;) { rt_sleep_ms(1000); fprintf(stderr, "[sample] fn=0x%x\n", rt_cur); } return 0; }
#ifdef RT_ANDROID
int rt_host_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
  install_crash();
  if (argc < 2) { fprintf(stderr, "uso: %s <binario Driver do IPA>\n", argv[0]); return 2; }
  static char exe_abs[4096 + 16];
#ifdef _WIN32
  _fullpath(exe_abs, argv[1], sizeof exe_abs);
#else
  if (!realpath(argv[1], exe_abs)) strncpy(exe_abs, argv[1], sizeof exe_abs - 1);
#endif
  argv[1] = exe_abs;
  { static char dir[1024]; strncpy(dir, argv[1], sizeof dir - 1); char *sl = strrchr(dir, '/'); if (!sl) sl = strrchr(dir, '\\'); if (sl) *sl = 0; rt_app_dir = dir; RT_CHDIR(dir); RT_MKDIR("../Documents"); }
  if (getenv("DRIVER_SAMPLE")) { pthread_t t; pthread_create(&t, 0, sampler, 0); }
  mem_init();
  if (ld_load(argv[1])) return 3;
  fprintf(stderr, "[rt] imagem carregada; %u imports, %u binds, %u relocs\n", ld_nnames, ld_nbinds, ld_nrels);
  objc_init();
  ld_run_inits();
  fprintf(stderr, "[rt] inicializadores OK\n");
  extern int rt_max_frames;
  for (int i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], "--frames")) rt_max_frames = atoi(argv[i + 1]);
  if (argc > 2 && !strcmp(argv[2], "--main")) {
    uint32_t main_addr = ld_main_addr;
    uint32_t argvp = gmalloc(16), name = gmalloc(8); memcpy(G + name, "Driver", 7); S32(argvp, name);
    uint32_t r = guest_call_args(main_addr, 1, argvp, 0, 0);
    fprintf(stderr, "[rt] main retornou %u\n", r);
  }
  return 0;
}
