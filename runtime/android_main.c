/* Ponto de entrada Android (NativeActivity + android_native_app_glue). Procura os dados do jogo, ajusta logs e chama o
   mesmo caminho de inicializacao do executavel de desktop (rt_host_main). */
#ifdef RT_ANDROID
#include <android_native_app_glue.h>
#include <android/log.h>
#include <sys/system_properties.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <signal.h>
#include <dlfcn.h>
#include <unwind.h>
#include <sys/syscall.h>
#include <sys/stat.h>

extern struct android_app *g_android_app;
extern int rt_host_main(int argc, char **argv);
extern void disp_error_screen(float r, float g, float b, int seconds);

static FILE *g_logf;   /* copia do log em <files>/driver_log.txt (para quem nao tem adb) */
static void *log_thread(void *p) {
  int fd = (int)(intptr_t)p; char buf[2048], line[2048]; size_t n = 0; ssize_t r;
  while ((r = read(fd, buf, sizeof buf)) > 0) {
    for (ssize_t i = 0; i < r; i++) { if (buf[i] == '\n' || n >= sizeof line - 1) { line[n] = 0; __android_log_write(ANDROID_LOG_INFO, "driver", line); if (g_logf) { fputs(line, g_logf); fputc(10, g_logf); fflush(g_logf); } n = 0; } else line[n++] = buf[i]; }
  }
  return 0;
}
extern unsigned long rt_gl_draws, rt_gl_texs, rt_gl_ctex, rt_gl_presents;
volatile int rt_game_tid;
struct bt_st { int n; };
static _Unwind_Reason_Code bt_cb(struct _Unwind_Context *ctx, void *arg) {
  struct bt_st *st = (struct bt_st *)arg; uintptr_t pc = _Unwind_GetIP(ctx); if (!pc) return _URC_END_OF_STACK;
  Dl_info di; const char *nm = "?", *lib = "?"; uintptr_t off = pc;
  if (dladdr((void *)pc, &di)) { if (di.dli_sname) nm = di.dli_sname; if (di.dli_fname) lib = strrchr(di.dli_fname, '/') ? strrchr(di.dli_fname, '/') + 1 : di.dli_fname; off = pc - (uintptr_t)di.dli_fbase; }
  fprintf(stderr, "[bt] #%d %s+0x%lx %s\n", st->n, lib, (unsigned long)off, nm);
  return ++st->n >= 24 ? _URC_END_OF_STACK : _URC_NO_REASON;
}
static void bt_handler(int sig) { (void)sig; struct bt_st st = {0}; _Unwind_Backtrace(bt_cb, &st); }
void rt_android_bt(void) { struct bt_st st = {0}; _Unwind_Backtrace(bt_cb, &st); }
extern void rt_dump_ring(int); extern volatile uint32_t rt_cur; extern const char *rt_fn_name(uint32_t);
static void *hb_thread(void *p) {
  (void)p; unsigned long last = 0;
  for (int i = 0;; i++) {
    sleep(2);
    fprintf(stderr, "[hb] %ds presents=%lu (+%lu) draws=%lu tex=%lu pvr=%lu\n", (i + 1) * 2, rt_gl_presents, rt_gl_presents - last, rt_gl_draws, rt_gl_texs, rt_gl_ctex);
    { static int stall; if (rt_gl_presents == last && rt_gl_presents > 100) { if (++stall == 2 || stall == 10) { fprintf(stderr, "[hb] TRAVADO? ultima fn guest=0x%x %s\n", rt_cur, rt_fn_name(rt_cur)); rt_dump_ring(30); if (rt_game_tid) { signal(SIGUSR2, bt_handler); syscall(SYS_tgkill, getpid(), rt_game_tid, SIGUSR2); } } } else stall = 0; }
    last = rt_gl_presents;
  }
  return 0;
}
/* env.txt (na pasta de dados do app): linhas CHAVE=VALOR viram variaveis de ambiente (ex.: DRIVER_TRACE_IO=1) */
static void load_env(const char *dir) {
  if (!dir) return; char p[1024];
 snprintf(p, sizeof p, "%s/env.txt", dir); FILE *f = fopen(p, "r"); if (!f) return;
  char l[512]; while (fgets(l, sizeof l, f)) { char *e = strchr(l, '='); if (!e) continue; *e = 0; char *v = e + 1; v[strcspn(v, "\r\n")] = 0;
    if (l[0] == '#') continue; setenv(l, v, 1); fprintf(stderr, "[android] env %s=%s\n", l, v); }
  fclose(f);
}
static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }


/* "Carro do Take a Ride" (launcher): troca a linha PlayerCarType dos scripts do Take a Ride. Guarda .orig e restaura a cada abertura. */
static void apply_car(const char *appdir, const char *datadir) {
  int car = -1; char p[1100];
  snprintf(p, sizeof p, "%s/car.txt", datadir); FILE *cf = fopen(p, "r");
  if (cf) { if (fscanf(cf, "%d", &car) != 1) car = -1; fclose(cf); }
  static const int ids[] = {46,47,48,49,146,147,148,149,246,247,248,249,346,347,446,447,546};
  int changed = 0;
  for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; i++) for (int e = 0; e < 2; e++) {
    char f[1100], o[1110]; snprintf(f, sizeof f, "%s/scripts/missions/mission%d%s.dms", appdir, ids[i], e ? "_easy" : "");
    snprintf(o, sizeof o, "%s.orig", f);
    if (!exists(f)) continue;
    if (!exists(o)) { if (car < 0) continue; if (rename(f, o) != 0) continue; /* guarda o original */
      FILE *a = fopen(o, "rb"), *b = fopen(f, "wb"); if (a && b) { char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, n, b); } if (a) fclose(a); if (b) fclose(b); }
    FILE *a = fopen(o, "rb"); if (!a) continue;
    fseek(a, 0, SEEK_END); long sz = ftell(a); fseek(a, 0, SEEK_SET);
    char *buf = malloc(sz + 64); if (!buf) { fclose(a); continue; }
    long n = (long)fread(buf, 1, sz, a); fclose(a); buf[n] = 0;
    char *out = malloc(n + 64); if (!out) { free(buf); continue; }
    long w = 0; char *ln = buf;
    while (ln < buf + n) {
      char *nl = memchr(ln, '\n', buf + n - ln); long len = nl ? (nl - ln + 1) : (buf + n - ln);
      const char *t = ln; while (t < ln + len && (*t == ' ' || *t == '\t')) t++;
      if (car >= 0 && !strncmp(t, "PlayerCarType", 13)) {
        w += sprintf(out + w, "PlayerCarType %d%s", car, (len >= 2 && ln[len-2] == '\r') ? "\r\n" : "\n");
      } else { memcpy(out + w, ln, len); w += len; }
      ln += len;
    }
    FILE *b = fopen(f, "wb"); if (b) { fwrite(out, 1, w, b); fclose(b); changed++; }
    free(buf); free(out);
  }
  fprintf(stderr, "[android] carro do Take a Ride: %d (%d scripts)\n", car, changed);
}
/* encerra a activity de forma limpa (exit() com o runtime Java ativo derruba o processo com SIGSEGV) */
static void finish_and_wait(struct android_app *app) {
  ANativeActivity_finish(app->activity);
  while (!app->destroyRequested) {
    int ev; struct android_poll_source *src;
    if (ALooper_pollOnce(100, NULL, &ev, (void **)&src) >= 0 && src) src->process(app, src);
  }
}

void android_main(struct android_app *app) {
  g_android_app = app;
  { const char *d = app->activity->externalDataPath; if (d) { char lp[1100]; snprintf(lp, sizeof lp, "%s/driver_log.txt", d); { char pp[1100]; snprintf(pp, sizeof pp, "%s/driver_log_prev.txt", d); rename(lp, pp); } g_logf = fopen(lp, "w"); } }
  if (g_logf) { char m[92] = "", a[92] = "", h[92] = "", b[92] = ""; __system_property_get("ro.product.model", m); __system_property_get("ro.build.version.release", a); __system_property_get("ro.hardware", h); __system_property_get("ro.product.board", b);
    fprintf(g_logf, "[device] modelo=%s android=%s hardware=%s board=%s\n", m, a, h, b); fflush(g_logf); }
  int fds[2]; if (pipe(fds) == 0) { dup2(fds[1], 1); dup2(fds[1], 2); setvbuf(stderr, 0, _IOLBF, 0); setvbuf(stdout, 0, _IOLBF, 0);
    pthread_t t; pthread_create(&t, 0, log_thread, (void *)(intptr_t)fds[0]); }
  load_env(app->activity->externalDataPath);
  { pthread_t h; pthread_create(&h, 0, hb_thread, 0); }
  static char path[1024]; const char *bases[3] = {app->activity->externalDataPath, app->activity->internalDataPath, 0};
  const char *rels[2] = {"Driver.app/Driver", "Payload/Driver.app/Driver"};
  path[0] = 0;
  for (int b = 0; b < 2 && !path[0]; b++) for (int r = 0; r < 2 && !path[0]; r++) {
    if (!bases[b]) continue; char p[1024]; snprintf(p, sizeof p, "%s/%s", bases[b], rels[r]); if (exists(p)) strcpy(path, p); }
  if (!path[0]) {
    fprintf(stderr, "[android] dados do jogo nao encontrados. Copie a pasta Driver.app do IPA para: %s/Driver.app\n", bases[0] ? bases[0] : "(sem armazenamento)");
    finish_and_wait(app);
    _exit(0);
  }
  fprintf(stderr, "[android] binario do jogo: %s\n", path);
  { char ad[1024]; snprintf(ad, sizeof ad, "%s", path); char *sl2 = strrchr(ad, '/'); if (sl2) { *sl2 = 0; apply_car(ad, bases[0] ? bases[0] : ""); } }
  { /* converte o audio (musicas/videos) antes de abrir o jogo, com barra de progresso; so na primeira vez */
    extern int audio_prep_count_missing(void); extern void audio_prep_start(void); extern volatile int rt_prep_done, rt_prep_total, rt_prep_finished;
    extern void disp_prep_screen(volatile int *, volatile int *, volatile int *);
    char dir[1024]; snprintf(dir, sizeof dir, "%s", path); char *sl = strrchr(dir, '/'); if (sl) *sl = 0;
    if (sl && chdir(dir) == 0 && audio_prep_count_missing() > 0) {
      fprintf(stderr, "[android] preparando audio (%d arquivos)...\n", rt_prep_total);
      audio_prep_start(); disp_prep_screen(&rt_prep_done, &rt_prep_total, &rt_prep_finished);
      if (g_android_app->destroyRequested) { finish_and_wait(app); _exit(0); }
    }
  }
  char *argv[] = {(char *)"driver", path, (char *)"--main", 0};
  int rc = rt_host_main(3, argv);
  fprintf(stderr, "[android] jogo terminou (%d)\n", rc);
  finish_and_wait(app);
  _exit(0);   /* o processo do jogo nunca e reaproveitado: o estado global do runtime nao e reinicializavel */
}
#endif
