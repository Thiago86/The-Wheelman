/* Android: janela (ANativeWindow) + EGL/GLES1 + toque + acelerometro, via android_native_app_glue.
   Implementa a mesma API de display.h usada no desktop. O "thread principal" do jogo e a thread do android_main. */
#if defined(RT_DISPLAY) && defined(RT_ANDROID)
#include "display.h"
#include <android_native_app_glue.h>
#include <android/looper.h>
#include <android/sensor.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct android_app *g_android_app;
static EGLDisplay edpy = EGL_NO_DISPLAY; static EGLSurface esurf = EGL_NO_SURFACE; static EGLContext ectx = EGL_NO_CONTEXT;
static EGLConfig ecfg; static int W, H; static int destroyed; static volatile int lost;
static __thread int bound;
static ANativeWindow *surf_win, *dead_win;   /* janela da superficie atual / janela que o sistema esta destruindo */
static volatile int main_tid;   /* thread que criou a janela (android_main): ela solta o contexto apos cada swap para a thread do jogo poder usa-lo */
#include <sys/syscall.h>
#include <unistd.h>
static int bind_ctx(void) {
  for (int i = 0; i < 400; i++) {   /* ate ~2s: o contexto pode estar preso na thread principal */
    if (eglMakeCurrent(edpy, esurf, esurf, ectx)) { bound = 1; return 1; }
    usleep(5000);
  }
  fprintf(stderr, "[egl] eglMakeCurrent falhou err=%x\n", eglGetError()); return 0;
}

/* ---- fila de toque (a thread principal produz e consome; o mutex protege caso mude) ---- */
#define QN 256
static struct { int ev, x, y; } q[QN]; static int qh, qt; static pthread_mutex_t qmu = PTHREAD_MUTEX_INITIALIZER;
static void qpush(int ev, int x, int y) { pthread_mutex_lock(&qmu); int n = (qt + 1) % QN; if (n != qh) { q[qt].ev = ev; q[qt].x = x; q[qt].y = y; qt = n; } pthread_mutex_unlock(&qmu); }
int disp_poll_mouse(int *ev, int *x, int *y) {
  pthread_mutex_lock(&qmu); int r = 0;
  if (qh != qt) { *ev = q[qh].ev; *x = q[qh].x; *y = q[qh].y; qh = (qh + 1) % QN; r = 1; }
  pthread_mutex_unlock(&qmu); return r;
}

/* retangulo 3:2 centralizado dentro da superficie (mesma conta do blit em shims_gl.c) */
static int g_mode;   /* 0 = original 3:2 (barras), 1 = widescreen 16:9 (barras menores), 2 = esticar e preencher tudo */
extern int rt_up;
static void load_up(void) {
  const char *bases[2] = {g_android_app->activity->externalDataPath, g_android_app->activity->internalDataPath};
  for (int i = 0; i < 2; i++) {
    if (!bases[i]) continue; char p[1100]; snprintf(p, sizeof p, "%s/upscale.txt", bases[i]);
    FILE *f = fopen(p, "r"); if (!f) continue; int m = 1; if (fscanf(f, "%d", &m) == 1 && m >= 1 && m <= 8) rt_up = m; fclose(f); return;
  }
}
static void load_mode(void) {
  const char *bases[2] = {g_android_app->activity->externalDataPath, g_android_app->activity->internalDataPath};
  for (int i = 0; i < 2; i++) {
    if (!bases[i]) continue; char p[1100]; snprintf(p, sizeof p, "%s/screen_mode.txt", bases[i]);
    FILE *f = fopen(p, "r"); if (!f) continue; int m = 0; if (fscanf(f, "%d", &m) == 1 && m >= 0 && m <= 2) g_mode = m; fclose(f); return;
  }
}
void disp_letterbox(int *x, int *y, int *w, int *h) {
  int ww = W, wh = H;
  if (g_mode == 2) { *x = 0; *y = 0; *w = ww; *h = wh; return; }
  int num = g_mode == 1 ? 16 : 3, den = g_mode == 1 ? 9 : 2;
  int vw = ww, vh = ww * den / num;
  if (vh > wh) { vh = wh; vw = wh * num / den; }
  *w = vw; *h = vh; *x = (ww - vw) / 2; *y = (wh - vh) / 2;
}

/* ---- acelerometro: Android (m/s2, sem sinal invertido) -> iOS (g) ---- */
static ASensorEventQueue *sq; static float sax = -0.7071f, say_ = 0, saz = -0.7071f; static int have_sensor;
int disp_accel(double *x, double *y, double *z) {
  if (!have_sensor) return 0;
  *x = sax; *y = say_; *z = saz; return 1;
}
static void sensors_read(void);
static int sensor_cb(int fd, int events, void *data) { (void)fd; (void)events; (void)data; sensors_read(); return 1; }
static void sensors_start(void) {
  ASensorManager *m = ASensorManager_getInstance(); if (!m) return;
  const ASensor *s = ASensorManager_getDefaultSensor(m, ASENSOR_TYPE_ACCELEROMETER); if (!s) return;
  sq = ASensorManager_createEventQueue(m, g_android_app->looper, LOOPER_ID_USER, sensor_cb, NULL); if (!sq) return;
  ASensorEventQueue_enableSensor(sq, s); ASensorEventQueue_setEventRate(sq, s, 16000);
}
static void sensors_stop(void) { if (!sq) return; ASensorManager *m = ASensorManager_getInstance(); const ASensor *s = ASensorManager_getDefaultSensor(m, ASENSOR_TYPE_ACCELEROMETER); if (s) ASensorEventQueue_disableSensor(sq, s); ASensorManager_destroyEventQueue(m, sq); sq = 0; }
static void sensors_read(void) {
  if (!sq) return; ASensorEvent ev; static int flip;
  for (int guard = 0; guard < 64 && ASensorEventQueue_getEvents(sq, &ev, 1) > 0; guard++) {
    if (ev.type != ASENSOR_TYPE_ACCELEROMETER) continue;
    float ax = -ev.acceleration.x / 9.80665f, ay = -ev.acceleration.y / 9.80665f, az = -ev.acceleration.z / 9.80665f;
    /* o iPhone do jogo e segurado em paisagem com gravidade em -x; no outro lado da paisagem giramos 180 graus (com histerese) */
    if (ax > 0.35f) flip = 1; else if (ax < -0.35f) flip = 0;
    if (flip) { ax = -ax; ay = -ay; }
    sax = ax; say_ = ay; saz = az; have_sensor = 1;
  }
}

/* ---- EGL ---- */
static int egl_init_display(void) {
  edpy = eglGetDisplay(EGL_DEFAULT_DISPLAY); if (edpy == EGL_NO_DISPLAY || !eglInitialize(edpy, 0, 0)) return -1;
  const EGLint ca[] = {EGL_RENDERABLE_TYPE, 1 /* EGL_OPENGL_ES_BIT */, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0, EGL_DEPTH_SIZE, 0, EGL_NONE};
  EGLint n = 0; if (!eglChooseConfig(edpy, ca, &ecfg, 1, &n) || n < 1) return -2;
  const EGLint xa[] = {EGL_CONTEXT_CLIENT_VERSION, 1, EGL_NONE};
  ectx = eglCreateContext(edpy, ecfg, EGL_NO_CONTEXT, xa); return ectx == EGL_NO_CONTEXT ? -3 : 0;
}
static int egl_make_surface(void) {
  if (esurf != EGL_NO_SURFACE) return 0;
  ANativeWindow *w = g_android_app->window; if (!w || w == dead_win) return -1;   /* nunca recria em cima de uma janela que esta morrendo */
  EGLint fmt; eglGetConfigAttrib(edpy, ecfg, EGL_NATIVE_VISUAL_ID, &fmt); ANativeWindow_setBuffersGeometry(w, 0, 0, fmt);
  esurf = eglCreateWindowSurface(edpy, ecfg, w, NULL); if (esurf == EGL_NO_SURFACE) return -2; surf_win = w;
  eglQuerySurface(edpy, esurf, EGL_WIDTH, &W); eglQuerySurface(edpy, esurf, EGL_HEIGHT, &H); return 0;
}
static void egl_drop_surface(void) {
  if (esurf == EGL_NO_SURFACE) return;
  eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); bound = 0;
  eglDestroySurface(edpy, esurf); esurf = EGL_NO_SURFACE; surf_win = 0;
}

static int32_t on_input(struct android_app *app, AInputEvent *e) {
  (void)app;
  if (AInputEvent_getType(e) != AINPUT_EVENT_TYPE_MOTION) return 0;
  int raw = AMotionEvent_getAction(e); int act = raw & AMOTION_EVENT_ACTION_MASK;
  int aidx = (raw & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
  int lx, ly, lw, lh; disp_letterbox(&lx, &ly, &lw, &lh); if (lw < 1 || lh < 1) return 1;
  int n = (int)AMotionEvent_getPointerCount(e);
  for (int i = 0; i < n; i++) {
    int ev = 0;
    if (act == AMOTION_EVENT_ACTION_MOVE) ev = 2;
    else if (i == aidx && (act == AMOTION_EVENT_ACTION_DOWN || act == AMOTION_EVENT_ACTION_POINTER_DOWN)) ev = 1;
    else if (act == AMOTION_EVENT_ACTION_CANCEL) ev = 3;
    else if (i == aidx && (act == AMOTION_EVENT_ACTION_UP || act == AMOTION_EVENT_ACTION_POINTER_UP)) ev = 3;
    if (!ev) continue;
    float px = AMotionEvent_getX(e, i), py = AMotionEvent_getY(e, i);
    int gx = (int)((px - lx) * 480.0f / lw), gy = (int)((py - ly) * 320.0f / lh);
    if (gx < 0) gx = 0; if (gx > 479) gx = 479; if (gy < 0) gy = 0; if (gy > 319) gy = 319;
    qpush(ev | (AMotionEvent_getPointerId(e, i) << 8), gx, gy);
  }
  return 1;
}
static void on_cmd(struct android_app *app, int32_t cmd) {
  switch (cmd) {
    case APP_CMD_INIT_WINDOW: dead_win = 0; break;                 /* a thread do jogo recria a superficie sob demanda */
    case APP_CMD_TERM_WINDOW: dead_win = app->window; lost = 1; for (int i = 0; i < 100 && lost; i++) usleep(5000); break;      /* a thread do jogo solta a superficie em disp_make_current/disp_swap */
    case APP_CMD_GAINED_FOCUS: sensors_start(); break;
    case APP_CMD_LOST_FOCUS: sensors_stop(); break;
    case APP_CMD_DESTROY: destroyed = 1; break;
  }
  (void)app;
}

int disp_create(int w, int h, const char *title) {
  (void)w; (void)h; (void)title;
  g_android_app->onAppCmd = on_cmd; g_android_app->onInputEvent = on_input; load_mode(); load_up();
  while (!g_android_app->window && !g_android_app->destroyRequested) {
    int ev; struct android_poll_source *src;
    if (ALooper_pollOnce(100, NULL, &ev, (void **)&src) >= 0 && src) src->process(g_android_app, src);
  }
  if (g_android_app->destroyRequested) return -1;
  main_tid = (int)syscall(SYS_gettid);
  if (egl_init_display()) return -2;
  if (egl_make_surface()) return -3;
  eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);   /* o contexto pertence a thread do jogo */
  sensors_start();
  return 0;
}
int disp_pump(void) {
  int ev, id; struct android_poll_source *src;
  /* o sensor entra na mesma fila (ident LOOPER_ID_USER, sem source): precisa ser lido AQUI, senao a fila nunca esvazia e este laco prende a thread principal */
  for (int guard = 0; guard < 32 && (id = ALooper_pollOnce(0, NULL, &ev, (void **)&src)) >= 0; guard++) {
    if (src) src->process(g_android_app, src);
    else if (id == LOOPER_ID_USER) sensors_read();
    if (g_android_app->destroyRequested || destroyed) return 0;
  }
  sensors_read();
  return 1;
}
void disp_make_current(void) {
  if (lost) { lost = 0; egl_drop_surface(); }
  if (esurf != EGL_NO_SURFACE && g_android_app->window && g_android_app->window != surf_win) egl_drop_surface();   /* voltou do segundo plano com janela nova */
  if (esurf == EGL_NO_SURFACE) egl_make_surface();
  if (!bound && esurf != EGL_NO_SURFACE) bind_ctx();
}
void disp_swap(void) {
  if (lost) { lost = 0; egl_drop_surface(); }
  if (esurf != EGL_NO_SURFACE && g_android_app->window && g_android_app->window != surf_win) egl_drop_surface();
  if (esurf == EGL_NO_SURFACE) { egl_make_surface(); if (esurf == EGL_NO_SURFACE) { usleep(16000); return; } }
  if (!bound && !bind_ctx()) return;
  if (!eglSwapBuffers(edpy, esurf)) {
    EGLint err = eglGetError();
    if (err == EGL_BAD_SURFACE || err == EGL_BAD_NATIVE_WINDOW || err == EGL_CONTEXT_LOST) { egl_drop_surface(); }
  }
  if (bound && (int)syscall(SYS_gettid) == main_tid) { eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); bound = 0; }
  /* superficie pode ter mudado de tamanho (rotacao) */
  if (esurf != EGL_NO_SURFACE) { eglQuerySurface(edpy, esurf, EGL_WIDTH, &W); eglQuerySurface(edpy, esurf, EGL_HEIGHT, &H); }
}
void *disp_getproc(const char *name) { return (void *)eglGetProcAddress(name); }
void disp_size(int *w, int *h) { *w = W; *h = H; }
int disp_key(int k) { (void)k; return 0; }
#endif

#if defined(RT_DISPLAY) && defined(RT_ANDROID)
#include <GLES/gl.h>
static void prep_cmd(struct android_app *app, int32_t cmd) { (void)app; if (cmd == APP_CMD_TERM_WINDOW) egl_drop_surface(); }
/* tela de preparo: barra de progresso (sem texto) enquanto o audio e convertido. Devolve tudo ao estado inicial ao terminar. */
void disp_prep_screen(volatile int *done, volatile int *total, volatile int *finished) {
  g_android_app->onAppCmd = prep_cmd;
  if (egl_init_display()) return;
  while (!*finished && !g_android_app->destroyRequested) {
    int ev; struct android_poll_source *src; int id;
    id = ALooper_pollOnce(60, NULL, &ev, (void **)&src);
    while (id >= 0) { if (src) src->process(g_android_app, src); id = ALooper_pollOnce(0, NULL, &ev, (void **)&src); }
    if (esurf == EGL_NO_SURFACE && g_android_app->window) egl_make_surface();
    if (esurf == EGL_NO_SURFACE) continue;
    if (!bound) { if (!eglMakeCurrent(edpy, esurf, esurf, ectx)) continue; bound = 1; }
    int w = W, h = H; if (w < 1 || h < 1) continue;
    float f = *total > 0 ? (float)*done / (float)*total : 0; if (f > 1) f = 1;
    int bw = w * 6 / 10, bh = h / 32 > 10 ? h / 32 : 10, x = (w - bw) / 2, y = h / 2 - bh / 2;
    glDisable(GL_SCISSOR_TEST); glViewport(0, 0, w, h);
    glClearColor(0.04f, 0.05f, 0.07f, 1); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x - 3, y - 3, bw + 6, bh + 6); glClearColor(0.45f, 0.48f, 0.55f, 1); glClear(GL_COLOR_BUFFER_BIT);
    glScissor(x, y, bw, bh); glClearColor(0.08f, 0.09f, 0.12f, 1); glClear(GL_COLOR_BUFFER_BIT);
    glScissor(x, y, (int)(bw * f), bh); glClearColor(0.976f, 0.706f, 0.078f, 1); glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    eglSwapBuffers(edpy, esurf);
  }
  eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); bound = 0;
  egl_drop_surface();
  if (ectx != EGL_NO_CONTEXT) eglDestroyContext(edpy, ectx);
  eglTerminate(edpy); edpy = EGL_NO_DISPLAY; ectx = EGL_NO_CONTEXT; W = H = 0;
  g_android_app->onAppCmd = NULL;
}

/* tela de erro simples (sem texto): cor solida por alguns segundos. 1=vermelho (dados do jogo nao encontrados) */
void disp_error_screen(float r, float g, float b, int seconds) {
  if (egl_init_display() || egl_make_surface()) return;
  eglMakeCurrent(edpy, esurf, esurf, ectx);
  for (int i = 0; i < seconds * 20; i++) {
    int ev; struct android_poll_source *src;
    int id; while ((id = ALooper_pollOnce(0, NULL, &ev, (void **)&src)) >= 0) { if (src) src->process(g_android_app, src); else if (id == LOOPER_ID_USER) sensors_read(); if (g_android_app->destroyRequested) return; }
    glClearColor(r, g, b, 1); glClear(GL_COLOR_BUFFER_BIT); eglSwapBuffers(edpy, esurf); usleep(50000);
  }
}
#endif
