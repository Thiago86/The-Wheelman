/* Classes nativas (NSObject, NSString, UIKit...) e UIApplicationMain. Mensagens nao listadas aqui retornam nil e sao logadas. */
#include "runtime.h"

#define N(name) static void name(CPU *c)
extern uint32_t objc_class_by_name(const char *);
static void timer_sched(CPU *c); static void timer_invalidate(CPU *c);
static void nc_default(CPU *c), nc_add(CPU *c), nc_remove(CPU *c), nc_post(CPU *c), mp_init(CPU *c), mp_play(CPU *c), mp_stop(CPU *c);

static int is_class(uint32_t a) { return objc_class_name(a)[0] != '?' && 0; }

/* NSObject */
static uint32_t g_eaglview;
N(ns_alloc) { /* +alloc */ uint32_t cls = c->r[0]; extern uint32_t objc_instance_size(uint32_t); uint32_t o = gmalloc(objc_instance_size(cls)); S32(o, cls);
  if (!strcmp(objc_class_name(cls), "EAGLView")) g_eaglview = o; RET(o); }
N(perf_main) { objc_send_sel(c->r[0], c->r[2], c->r[3], 0); RET(0); }
N(ns_new) { ns_alloc(c); uint32_t o = c->r[0]; RET(objc_send(o, "init", 0, 0)); }
N(ns_self) { /* init, retain, autorelease, self */ c->r[0] = c->r[0]; }
N(ns_nop) { /* release, dealloc... */ }
N(ns_dealloc) { gfree(c->r[0]); }
N(ns_class) { RET(L32(c->r[0])); }
N(ns_zero) { RET(0); }
N(ns_one) { RET(1); }

/* NSString (CFConstantString) */
N(str_utf8) { RET(L32(c->r[0] + 8)); }
N(str_length) { RET(L32(c->r[0] + 12)); }
N(str_isequal) { RET(!strcmp(objc_cstr(c->r[0]), objc_cstr(c->r[2]))); }

/* NSString criacao / NSURL (so o necessario) */
N(str_initutf8) { RET(c->r[2] ? objc_new_string(GSTR(c->r[2])) : 0); }
N(str_withutf8) { RET(c->r[2] ? objc_new_string(GSTR(c->r[2])) : 0); }
N(url_with) { /* fileURLWithPath: / initFileURLWithPath: -> NSURL guarda o NSString em +8 */
  uint32_t o = gmalloc(16); S32(o, objc_class_by_name("NSURL")); S32(o + 4, 0); S32(o + 8, c->r[2]); S32(o + 12, 0); RET(o); }
N(url_path) { RET(L32(c->r[0] + 8)); }

/* ---- toques: NSSet + UITouch + bounds da view (retrato 320x480) ---- */
static void putf(uint32_t a, float f) { uint32_t u; memcpy(&u, &f, 4); S32(a, u); }
N(view_bounds) { /* stret: r0 = ret */ putf(c->r[0], 0); putf(c->r[0] + 4, 0); putf(c->r[0] + 8, 320); putf(c->r[0] + 12, 480); }
N(touch_loc) { putf(c->r[0], *(float *)(G + c->r[1] + 4)); putf(c->r[0] + 4, *(float *)(G + c->r[1] + 8)); }
N(touch_prev) { putf(c->r[0], *(float *)(G + c->r[1] + 12)); putf(c->r[0] + 4, *(float *)(G + c->r[1] + 16)); }
N(touch_tap) { RET(1); }
N(touch_view) { RET(g_eaglview); }
N(touch_phase) { RET(L32(c->r[0] + 20)); }
N(touch_ts) { c->r[0] = 0; c->r[1] = 0; }
N(set_count) { RET(L32(c->r[0] + 4)); }
N(set_any) { RET(L32(c->r[0] + 4) ? L32(L32(c->r[0] + 8)) : 0); }
N(set_all) { RET(c->r[0]); }
N(set_fastenum) { /* countByEnumeratingWithState:objects:count: (r2 = state) */
  uint32_t self = c->r[0], st = c->r[2];
  if (L32(st) == 0) { S32(st, 1); S32(st + 4, L32(self + 8)); S32(st + 8, self + 16); RET(L32(self + 4)); } else RET(0); }
N(event_all) { RET(L32(c->r[0] + 4)); }
/* multitouch: ate 10 dedos, cada um com seu proprio UITouch (o jogo identifica o toque pelo ponteiro) */
#define MAXT 10
static uint32_t g_tch[MAXT]; static float g_tx[MAXT], g_ty[MAXT]; static int g_tdown[MAXT];
static uint32_t make_set(uint32_t *ts, int n) {
  uint32_t arr = gmalloc(4 * (n ? n : 1)); for (int i = 0; i < n; i++) S32(arr + 4 * i, ts[i]);
  uint32_t set = gmalloc(32); S32(set, objc_class_by_name("NSSet")); S32(set + 4, n); S32(set + 8, arr); S32(set + 16, 0);
  return set;
}
/* chamado pelo loop principal: ev 1=down 2=move 3=up (bits 8+ = id do dedo), (x,y) = pixels da janela 480x320 */
static void touch_do(int ev, int wx, int wy);
/* toque curto demais (down e up no mesmo quadro) e perdido por alguns jogos: segura o 'up' por >= 100 ms */
#include <time.h>
static double nowms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
static double g_dn_ms[16]; static struct { int ev, wx, wy; double due; } g_pend[16]; static int g_pendn;
void rt_touch_flush(void) {
  double t = nowms(); int j = 0;
  for (int i = 0; i < g_pendn; i++) { if (g_pend[i].due <= t) touch_do(g_pend[i].ev, g_pend[i].wx, g_pend[i].wy); else g_pend[j++] = g_pend[i]; }
  g_pendn = j;
}
void rt_touch_event(int ev, int wx, int wy) {
  int k = ((ev >> 8) % MAXT) & 15, e = ev & 0xff; double t = nowms();
  if (e == 1) { for (int i = 0; i < g_pendn; ) { if ((((g_pend[i].ev >> 8) % MAXT) & 15) == k) { touch_do(g_pend[i].ev, g_pend[i].wx, g_pend[i].wy); g_pend[i] = g_pend[--g_pendn]; } else i++; } g_dn_ms[k] = t; touch_do(ev, wx, wy); return; }
  int queued = 0; for (int i = 0; i < g_pendn; i++) if ((((g_pend[i].ev >> 8) % MAXT) & 15) == k) queued = 1;
  if (e == 3 && t - g_dn_ms[k] < 100.0 && g_pendn < 16) { g_pend[g_pendn].ev = ev; g_pend[g_pendn].wx = wx; g_pend[g_pendn].wy = wy; g_pend[g_pendn++].due = g_dn_ms[k] + 100.0; return; }
  if (queued) { if (e == 3 && g_pendn < 16) { g_pend[g_pendn].ev = ev; g_pend[g_pendn].wx = wx; g_pend[g_pendn].wy = wy; g_pend[g_pendn++].due = t; } return; }
  touch_do(ev, wx, wy);
}
/* olhar para os lados / para tras por toque: duas areas no topo da tela (janela 480x320), entre o minimapa e o radio (esq) e entre o radio e o botao de pausa (dir).
 * canto esquerdo = olhar esquerda, canto direito = olhar direita, os dois juntos = olhar para tras.
 * O jogo ja tem o codigo (ProcessLooking le as flags +0x754 esq, +0x750 dir, +0x758 tras do TouchState); so nada as ligava ao toque. */
static int g_lookzone[MAXT];
static void look_update(int id, int ev, int wx, int wy) {
  if (ev == 1) g_lookzone[id] = (wy < 84 && wx >= 100 && wx <= 182) ? 1 : (wy < 84 && wx >= 328 && wx <= 410) ? 2 : 0;
  else if (ev == 3) g_lookzone[id] = 0;
  int l = 0, r = 0; for (int i = 0; i < MAXT; i++) { if (g_lookzone[i] == 1) l = 1; else if (g_lookzone[i] == 2) r = 1; }
  static int last = -1; int cur = l | (r << 1); if (cur == last) return; last = cur;
  uint32_t base = L32(0x23b4dc); if (base < 0x1000) return;
  S32(base + 0x750, (cur == 2) ? 1 : 0);   /* direita */
  S32(base + 0x754, (cur == 1) ? 1 : 0);   /* esquerda */
  S32(base + 0x758, (cur == 3) ? 1 : 0);   /* tras */
}
static void touch_do(int ev, int wx, int wy) {
  int id = (ev >> 8) % MAXT; ev &= 0xff;
  { extern int video_playing(void); extern void video_stop(void); if (video_playing()) { if (ev == 1) video_stop(); return; } }   /* toque pula o filme */
  if (!g_eaglview) return;
  look_update(id, ev, wx, wy);
  float x = 320.0f - wy, y = (float)wx;     /* inverso da rotacao exibida (ver blit_rotated) */
  float px = g_tx[id], py = g_ty[id];
  if (ev == 1) { px = x; py = y; g_tdown[id] = 1; if (!g_tch[id]) g_tch[id] = gmalloc(32); } else if (!g_tdown[id]) return;
  uint32_t t = g_tch[id]; int phase = ev == 1 ? 0 : ev == 2 ? 1 : 3;
  S32(t, objc_class_by_name("UITouch")); putf(t + 4, x); putf(t + 8, y); putf(t + 12, px); putf(t + 16, py); S32(t + 20, phase);
  uint32_t one[1] = {t}; uint32_t set = make_set(one, 1);
  uint32_t all[MAXT]; int na = 0; for (int i = 0; i < MAXT; i++) if (g_tdown[i] && g_tch[i]) all[na++] = g_tch[i];
  uint32_t ev_obj = gmalloc(16); S32(ev_obj, objc_class_by_name("UIEvent")); S32(ev_obj + 4, make_set(all, na));
  objc_send(g_eaglview, ev == 1 ? "touchesBegan:withEvent:" : ev == 2 ? "touchesMoved:withEvent:" : "touchesEnded:withEvent:", set, ev_obj);
  g_tx[id] = x; g_ty[id] = y; if (ev == 3) g_tdown[id] = 0;
}

/* EAGLContext (ponte com o backend GL) */
extern void rt_gl_setcurrent(void); extern void rt_gl_present(void);
N(eagl_setcur) { if (c->r[2]) rt_gl_setcurrent(); RET(1); }
N(eagl_present) { rt_gl_present(); RET(1); }
N(eagl_storage) { RET(1); }

/* UIAccelerometer / UIAcceleration (emulado por teclado) */
static uint32_t g_accel_obj, g_accel_delegate;
static double g_ax = -0.7071, g_ay = 0.0, g_az = -0.7071;
N(accel_shared) { if (!g_accel_obj) { g_accel_obj = gmalloc(16); S32(g_accel_obj, objc_class_by_name("UIAccelerometer")); } RET(g_accel_obj); }
N(accel_setdel) { g_accel_delegate = c->r[2]; RET(0); }
static void ret_double(CPU *c, double d) { uint64_t u; memcpy(&u, &d, 8); c->r[0] = (uint32_t)u; c->r[1] = (uint32_t)(u >> 32); }
N(acc_x) { ret_double(c, g_ax); }
N(acc_y) { ret_double(c, g_ay); }
N(acc_z) { ret_double(c, g_az); }
#ifdef RT_DISPLAY
extern int disp_key(int k);
#else
static int disp_key(int k) { (void)k; return 0; }
#endif
void rt_touch_flush(void);
/* chamado a cada tick (~60 Hz) pelo loop principal */
void rt_accel_tick(void) {
  static double steer, thr; static uint32_t aobj;
  if (!g_accel_delegate) return;
  { static int once; if (!once && getenv("DRIVER_TRACE_OBJC")) { once = 1; fprintf(stderr, "[accel] delegate=%x ativo\n", g_accel_delegate); } }
  int real = 0;
#ifdef RT_ANDROID
  { extern int disp_accel(double *, double *, double *); real = disp_accel(&g_ax, &g_ay, &g_az); }
#endif
  if (!real) {
    int l = disp_key(0), r = disp_key(1);
    double target = (r ? 1 : 0) - (l ? 1 : 0); { const char *e = getenv("DRIVER_STEER"); if (e) target = atof(e); }
    steer += (target * 0.6 - steer) * 0.25;           /* suaviza (inclinacao ate ~0.6 g) */
    thr += (((disp_key(2) ? 1 : 0) - (disp_key(3) ? 1 : 0)) * 0.3 - thr) * 0.25;
    if (getenv("DRIVER_ACCEL_SWAP")) { g_ax = -0.7071 + steer * 0; g_ay = steer; } else { g_ax = -0.7071; g_ay = steer; }
    g_az = -0.7071 + thr;
  }
  if (!aobj) { aobj = gmalloc(16); S32(aobj, objc_class_by_name("UIAcceleration")); }
  objc_send(g_accel_delegate, "accelerometer:didAccelerate:", g_accel_obj ? g_accel_obj : aobj, aobj);
}

/* UIApplication */
static uint32_t g_app;
N(app_shared) { RET(g_app); }


/* ---- stubs de UIKit/Foundation (a tela e fixa: 320x480 retrato logico; o jogo gira para paisagem) ---- */
static uint32_t g_delegate, g_keywin, g_screen, g_defaults;
N(app_setdel) { g_delegate = c->r[2]; }
N(app_getdel) { RET(g_delegate); }
N(app_keywin) { if (!g_keywin) g_keywin = objc_send(objc_class_by_name("UIWindow"), "new", 0, 0); RET(g_keywin); }
N(scr_main) { if (!g_screen) g_screen = objc_send(objc_class_by_name("UIScreen"), "new", 0, 0); RET(g_screen); }
N(scr_scale) { float f = 1.0f; uint32_t u; memcpy(&u, &f, 4); RET(u); }
N(def_shared) { if (!g_defaults) g_defaults = objc_send(objc_class_by_name("NSUserDefaults"), "new", 0, 0); RET(g_defaults); }
N(num_make) { uint32_t o = gmalloc(16); S32(o, c->r[0]); S32(o + 4, c->r[2]); RET(o); }   /* numberWithBool:/Int: (valor cru em +4) */
N(num_val) { RET(L32(c->r[0] + 4)); }
N(dict_get) { RET(0); }

const char *const native_supers[][2] = {
  {"NSTimer", "NSObject"}, {"MPMoviePlayerController", "NSObject"}, {"NSNotificationCenter", "NSObject"}, {"UIView", "NSObject"}, {"UIWindow", "UIView"}, {"UIViewController", "NSObject"}, {"UILabel", "UIView"},
  {"UIButton", "UIView"}, {"UIImageView", "UIView"}, {"UITextField", "UIView"}, {"UIAlertView", "UIView"},
  {"UIActivityIndicatorView", "UIView"}, {"NSMutableData", "NSObject"}, {"NSString", "NSObject"},
  {"CAEAGLLayer", "NSObject"}, {"EAGLContext", "NSObject"}, {"UIApplication", "NSObject"}, {"NSURL", "NSObject"}, {"NSSet", "NSObject"}, {"UITouch", "NSObject"}, {"UIEvent", "NSObject"}, {"UIAccelerometer", "NSObject"}, {"UIAcceleration", "NSObject"},
  {"UIScreen", "NSObject"}, {"NSNumber", "NSObject"}, {"NSDictionary", "NSObject"}, {"UIColor", "NSObject"}, {"UIFont", "NSObject"}, {"UIImage", "NSObject"}, {"NSUserDefaults", "NSObject"}, {"NSBundle", "NSObject"},
  {0, 0}
};
const NativeMethod native_methods[] = {
  {"+NSObject", "alloc", ns_alloc}, {"+NSObject", "new", ns_new}, {"+NSObject", "class", ns_self},
  {"-NSObject", "init", ns_self}, {"-UIView", "initWithFrame:", ns_self}, {"-UIImageView", "initWithImage:", ns_self}, {"-UIActivityIndicatorView", "initWithActivityIndicatorStyle:", ns_self}, {"-NSObject", "performSelectorOnMainThread:withObject:waitUntilDone:", perf_main}, {"-NSObject", "performSelector:withObject:", perf_main}, {"-NSObject", "retain", ns_self}, {"-NSObject", "autorelease", ns_self},
  {"-NSObject", "release", ns_nop}, {"-NSObject", "dealloc", ns_dealloc}, {"-NSObject", "class", ns_class},
  {"-NSObject", "self", ns_self}, {"-NSObject", "respondsToSelector:", ns_zero},
  {"-NSString", "UTF8String", str_utf8}, {"-NSString", "length", str_length}, {"-NSString", "isEqualToString:", str_isequal},
  {"+UIApplication", "sharedApplication", app_shared}, {"-UIApplication", "setDelegate:", app_setdel}, {"-UIApplication", "delegate", app_getdel}, {"-UIApplication", "keyWindow", app_keywin},
  {"+UIScreen", "mainScreen", scr_main}, {"-UIScreen", "bounds", view_bounds}, {"-UIScreen", "applicationFrame", view_bounds}, {"-UIScreen", "scale", scr_scale},
  {"+NSNumber", "numberWithBool:", num_make}, {"+NSNumber", "numberWithInt:", num_make}, {"+NSNumber", "numberWithInteger:", num_make}, {"-NSNumber", "boolValue", num_val}, {"-NSNumber", "intValue", num_val}, {"-NSNumber", "integerValue", num_val},
  {"+NSDictionary", "dictionaryWithObjectsAndKeys:", ns_new}, {"-NSDictionary", "objectForKey:", dict_get},
  {"+UIColor", "colorWithRed:green:blue:alpha:", ns_new}, {"+UIColor", "clearColor", ns_new}, {"+UIColor", "blackColor", ns_new}, {"+UIColor", "whiteColor", ns_new},
  {"+UIFont", "boldSystemFontOfSize:", ns_new}, {"+UIFont", "systemFontOfSize:", ns_new}, {"+UIImage", "imageNamed:", ns_new},
  {"+NSUserDefaults", "standardUserDefaults", def_shared}, {"-NSUserDefaults", "synchronize", ns_zero}, {"+NSBundle", "mainBundle", ns_new},
  {"-UIApplication", "setStatusBarOrientation:", ns_nop}, {"-UIApplication", "setStatusBarHidden:animated:", ns_nop}, {"-UIApplication", "setIdleTimerDisabled:", ns_nop},
  {"-UIWindow", "makeKeyAndVisible", ns_nop}, {"-UIView", "addSubview:", ns_nop}, {"-UIView", "removeFromSuperview", ns_nop}, {"-UIView", "setBackgroundColor:", ns_nop}, {"-UIView", "setFrame:", ns_nop}, {"-UIView", "setTransform:", ns_nop},
  {"-UIView", "setMultipleTouchEnabled:", ns_nop}, {"-UIView", "setExclusiveTouch:", ns_nop},
  {"-UILabel", "setText:", ns_nop}, {"-UILabel", "setFont:", ns_nop}, {"-UILabel", "setTextColor:", ns_nop}, {"-UILabel", "setTextAlignment:", ns_nop}, {"-UILabel", "setNumberOfLines:", ns_nop}, {"-UILabel", "setLineBreakMode:", ns_nop},
  {"-EAGLContext", "sharegroup", ns_zero}, {"-MPMoviePlayerController", "setMovieControlMode:", ns_nop},
  {"-UIView", "bounds", view_bounds},
  {"-UITouch", "locationInView:", touch_loc}, {"-UITouch", "previousLocationInView:", touch_prev}, {"-UITouch", "tapCount", touch_tap},
  {"-UITouch", "view", touch_view}, {"-UITouch", "phase", touch_phase}, {"-UITouch", "timestamp", touch_ts},
  {"-NSSet", "count", set_count}, {"-NSSet", "anyObject", set_any}, {"-NSSet", "allObjects", set_all},
  {"-NSSet", "countByEnumeratingWithState:objects:count:", set_fastenum}, {"-UIEvent", "allTouches", event_all}, {"+UIAccelerometer", "sharedAccelerometer", accel_shared}, {"-UIAccelerometer", "setDelegate:", accel_setdel}, {"-UIAccelerometer", "setUpdateInterval:", ns_nop}, {"-UIAcceleration", "x", acc_x}, {"-UIAcceleration", "y", acc_y}, {"-UIAcceleration", "z", acc_z}, {"-UIEvent", "touchesForView:", event_all},
  {"-NSString", "initWithUTF8String:", str_initutf8}, {"+NSString", "stringWithUTF8String:", str_withutf8},
  {"+NSURL", "fileURLWithPath:", url_with}, {"-NSURL", "initFileURLWithPath:", url_with}, {"-NSURL", "path", url_path},
  {"+EAGLContext", "setCurrentContext:", eagl_setcur}, {"-EAGLContext", "presentRenderbuffer:", eagl_present},
  {"-EAGLContext", "renderbufferStorage:fromDrawable:", eagl_storage},
  {"-EAGLContext", "initWithAPI:", ns_self}, {"-EAGLContext", "initWithAPI:sharegroup:", ns_self},
  {"+NSNotificationCenter", "defaultCenter", nc_default}, {"-NSNotificationCenter", "addObserver:selector:name:object:", nc_add},
  {"-NSNotificationCenter", "removeObserver:", nc_remove}, {"-NSNotificationCenter", "removeObserver:name:object:", nc_remove},
  {"-NSNotificationCenter", "postNotificationName:object:", nc_post},
  {"-MPMoviePlayerController", "initWithContentURL:", mp_init}, {"-MPMoviePlayerController", "play", mp_play}, {"-MPMoviePlayerController", "stop", mp_stop},
  {"+NSTimer", "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:", timer_sched}, {"-NSTimer", "invalidate", timer_invalidate},
  {0, 0, 0}
};

/* NSNotificationCenter + MPMoviePlayerController simulado (video "toca" e termina no proximo frame) */
typedef struct { uint32_t obs, sel, name; } Obs;
static Obs observers[128]; static int nobs; static uint32_t nc_obj;
static uint32_t pending_names[16]; static int npending;
N(nc_default) { if (!nc_obj) { nc_obj = gmalloc(32); S32(nc_obj, objc_class_by_name("NSNotificationCenter")); } RET(nc_obj); }
N(nc_add) { /* observer(r2), selector(r3), name(pilha0), object(pilha1) */
  if (nobs < 128) { observers[nobs].obs = c->r[2]; observers[nobs].sel = c->r[3]; observers[nobs].name = L32(c->r[13]); nobs++; } }
N(nc_remove) { for (int i = 0; i < nobs; i++) if (observers[i].obs == c->r[2]) { observers[i] = observers[--nobs]; i--; } }
static void post(uint32_t name) {
  uint32_t note = gmalloc(32); S32(note, objc_class_by_name("NSObject"));
  for (int i = 0; i < nobs; i++) if (observers[i].name == name) objc_send_sel(observers[i].obs, observers[i].sel, note, 0);
}
N(nc_post) { post(c->r[2]); }
static void queue_note(const char *sym) { uint32_t a = ld_find_import(sym); if (a && npending < 16) pending_names[npending++] = L32(a); }
extern int video_start(const char *path); extern void video_stop(void); extern int video_playing(void); extern int video_poll_done(void);
static char mp_path[1024];
N(mp_init) { /* initWithContentURL: -> NSURL guarda o NSString do caminho em +8 */
  mp_path[0] = 0; uint32_t url = c->r[2]; if (url) { uint32_t str = L32(url + 8); if (str) snprintf(mp_path, sizeof mp_path, "%s", objc_cstr(str)); }
  queue_note("_MPMoviePlayerContentPreloadDidFinishNotification"); }
N(mp_play) {
#ifdef RT_DISPLAY
  if (mp_path[0] && video_start(mp_path)) return;   /* o fim chega por rt_video_tick */
#endif
  fprintf(stderr, "[rt] filme nao reproduzido (%s)\n", mp_path); queue_note("_MPMoviePlayerPlaybackDidFinishNotification"); }
N(mp_stop) { if (video_playing()) video_stop(); else queue_note("_MPMoviePlayerPlaybackDidFinishNotification"); }
/* chamado a cada tick do loop principal: avisa o jogo quando o filme acaba */
void rt_video_tick(void) { if (video_poll_done()) queue_note("_MPMoviePlayerPlaybackDidFinishNotification"); }
void rt_deliver_pending(void) { int n = npending; uint32_t names[16]; memcpy(names, pending_names, sizeof names); npending = 0; for (int i = 0; i < n; i++) post(names[i]); }

/* NSTimer: o loop do jogo e um timer repetido; o host dispara os timers a cada frame */
typedef struct { uint32_t obj, target, sel, ud; double interval; int repeats, valid; } Timer;
static Timer timers[32]; static int ntimers;
N(timer_sched) { /* +scheduledTimerWithTimeInterval:target:selector:userInfo:repeats: -> r2:r3 = intervalo(double); pilha: target, sel, userInfo, repeats */
  Timer *t = &timers[ntimers++]; t->interval = ARGD(c, 2); t->target = L32(c->r[13]); t->sel = L32(c->r[13] + 4); t->ud = L32(c->r[13] + 8);
  t->repeats = (int)L32(c->r[13] + 12); t->valid = 1;
  t->obj = gmalloc(32); S32(t->obj, objc_class_by_name("NSTimer")); RET(t->obj);
  fprintf(stderr, "[rt] NSTimer agendado: %s intervalo=%.4f repeats=%d\n", GSTR(t->sel), t->interval, t->repeats);
}
N(timer_invalidate) { for (int i = 0; i < ntimers; i++) if (timers[i].obj == c->r[0]) timers[i].valid = 0; }
int rt_fire_timers(void) { int n = 0; for (int i = 0; i < ntimers; i++) { Timer *t = &timers[i]; if (!t->valid) continue; objc_send_sel(t->target, t->sel, t->obj, 0); n++; if (!t->repeats) t->valid = 0; } return n; }
double rt_timer_interval(void) { for (int i = 0; i < ntimers; i++) if (timers[i].valid) return timers[i].interval; return 0.016; }
int rt_max_frames = 0;

SHIM(_UIApplicationMain) {   /* (argc, argv, principalClassName, delegateClassName) */
  const char *dn = objc_cstr(ARG(3));
  fprintf(stderr, "[rt] UIApplicationMain: delegate=%s\n", dn);
#ifdef RT_DISPLAY
  { extern int disp_create(int, int, const char *); if (disp_create(480, 320, "Driver (recompilado)")) exit(30); }
#endif
  uint32_t app = objc_class_by_name("UIApplication");
  g_app = gmalloc(256); S32(g_app, app);
  uint32_t dcls = objc_class_by_name(dn);
  if (!dcls) { fprintf(stderr, "[rt] classe do delegate nao encontrada\n"); exit(20); }
  uint32_t del = objc_send(dcls, "alloc", 0, 0);
  del = objc_send(del, "init", 0, 0);
  objc_send(g_app, "setDelegate:", del, 0);
  fprintf(stderr, "[rt] -> applicationDidFinishLaunching:\n");
  objc_send(del, "applicationDidFinishLaunching:", g_app, 0);
  fprintf(stderr, "[rt] applicationDidFinishLaunching: retornou\n");
#ifdef RT_DISPLAY
  { /* janela: bombeia eventos a ~60 Hz e dispara os timers no intervalo deles */
    extern int disp_pump(void); extern void rt_sleep_ms(int);
    double acc = 0; unsigned long ticks = 0;
    while (rt_max_frames == 0 || ticks < (unsigned long)rt_max_frames) {
      if (!disp_pump()) break;
      { extern int disp_poll_mouse(int *, int *, int *); int ev, mx, my; while (disp_poll_mouse(&ev, &mx, &my)) rt_touch_event(ev, mx, my); }
      rt_touch_flush(); rt_sleep_ms(16); ticks++; acc += 0.016; { extern void rt_accel_tick(void); rt_accel_tick(); }
      { extern void rt_video_tick(void); rt_video_tick(); }
      { /* teste automatizado: DRIVER_TAPS="tick:x:y;tick:x:y" gera cliques */
        static const char *tp; static int init; if (!init) { init = 1; tp = getenv("DRIVER_TAPS"); }
        if (tp) { const char *p = tp; unsigned long tk; int x, y, n;
          while (sscanf(p, "%lu:%d:%d%n", &tk, &x, &y, &n) == 3) {
            int hold = 40; p += n; if (*p == ':') { p++; hold = atoi(p); while (*p && *p != ';') p++; }
            if (tk == ticks) rt_touch_event(1, x, y); if (tk + hold == ticks) rt_touch_event(3, x, y);
            if (*p == ';') p++; else break; } } }
      if (acc >= rt_timer_interval()) { acc = 0; rt_deliver_pending(); if (!rt_fire_timers() && ntimers == 0) break; }
    }
  }
#else
  for (int f = 0; rt_max_frames == 0 || f < rt_max_frames; f++) {
    rt_deliver_pending();
    if (!rt_fire_timers() && ntimers == 0) { fprintf(stderr, "[rt] sem timers; encerrando\n"); break; }
    { extern void rt_sleep_ms(int); int ms=(int)(rt_timer_interval()*1000); if (rt_max_frames) ms = 16; rt_sleep_ms(ms); }
  }
#endif
  { extern unsigned long rt_gl_draws, rt_gl_texs, rt_gl_ctex, rt_gl_presents; fprintf(stderr, "[rt] loop principal encerrado (GL: draws=%lu tex=%lu pvr=%lu present=%lu)\n", rt_gl_draws, rt_gl_texs, rt_gl_ctex, rt_gl_presents); }
  RET(0);
}
