/* Janela X11 + contexto GLX (Linux). Carrega libX11/libGL por dlopen-free link: -lX11 e libGL.so.1 via dlopen. */
#if defined(RT_DISPLAY) && !defined(_WIN32)
#include "display.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
typedef struct __GLXcontextRec *GLXContext;
static XVisualInfo *(*p_ChooseVisual)(Display *, int, int *);
static GLXContext (*p_CreateContext)(Display *, XVisualInfo *, GLXContext, int);
static int (*p_MakeCurrent)(Display *, XID, GLXContext);
static void (*p_Swap)(Display *, XID);
static void *(*p_GetProc)(const unsigned char *);
static Display *dpy; static Window win; static GLXContext ctx; static XVisualInfo *g_vi; static __thread GLXContext tctx; static int W, H; static Atom wm_del;
void disp_size(int *w, int *h) { *w = W; *h = H; }
int disp_create(int w, int h, const char *title) {
  XInitThreads();
  void *gl = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
  if (!gl) { fprintf(stderr, "[disp] libGL.so.1 nao encontrada\n"); return -1; }
  p_ChooseVisual = dlsym(gl, "glXChooseVisual"); p_CreateContext = dlsym(gl, "glXCreateContext");
  p_MakeCurrent = dlsym(gl, "glXMakeCurrent"); p_Swap = dlsym(gl, "glXSwapBuffers"); p_GetProc = dlsym(gl, "glXGetProcAddressARB");
  dpy = XOpenDisplay(NULL);
  if (!dpy) { fprintf(stderr, "[disp] sem display X (use xvfb-run)\n"); return -1; }
  int attr[] = {4 /*RGBA*/, 5 /*DOUBLEBUFFER*/, 8, 8, 9, 8, 10, 8, 12, 16, 0};
  XVisualInfo *vi = p_ChooseVisual(dpy, DefaultScreen(dpy), attr);
  if (!vi) { fprintf(stderr, "[disp] sem visual GLX\n"); return -1; }
  XSetWindowAttributes sa; sa.colormap = XCreateColormap(dpy, RootWindow(dpy, vi->screen), vi->visual, AllocNone);
  sa.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | StructureNotifyMask;
  win = XCreateWindow(dpy, RootWindow(dpy, vi->screen), 0, 0, w, h, 0, vi->depth, InputOutput, vi->visual, CWColormap | CWEventMask, &sa);
  XStoreName(dpy, win, title); wm_del = XInternAtom(dpy, "WM_DELETE_WINDOW", False); XSetWMProtocols(dpy, win, &wm_del, 1);
  XMapWindow(dpy, win); XFlush(dpy);
  g_vi = vi; ctx = NULL;
  W = w; H = h; return 0;
}
static int mq[256][3], mqh, mqt;
static void mq_push(int e, int a, int b) { int n = (mqt + 1) & 255; if (n == mqh) return; mq[mqt][0] = e; mq[mqt][1] = a; mq[mqt][2] = b; mqt = n; }
int disp_poll_mouse(int *ev, int *x, int *y) { if (mqh == mqt) return 0; *ev = mq[mqh][0]; *x = mq[mqh][1]; *y = mq[mqh][2]; mqh = (mqh + 1) & 255; return 1; }
static int keys[4];
int disp_key(int k) { return k >= 0 && k < 4 ? keys[k] : 0; }
static void key_ev(XKeyEvent *k, int down) {
  KeySym s = XLookupKeysym(k, 0); int i = -1;
  if (s == 0xff51 || s == 0x61 || s == 0x41) i = 0; else if (s == 0xff53 || s == 0x64 || s == 0x44) i = 1;
  else if (s == 0xff52 || s == 0x77 || s == 0x57) i = 2; else if (s == 0xff54 || s == 0x73 || s == 0x53) i = 3;
  if (i >= 0) keys[i] = down;
}
int disp_pump(void) {
  static int held;
  while (XPending(dpy)) { XEvent e; XNextEvent(dpy, &e);
    if (e.type == KeyPress) key_ev(&e.xkey, 1); else if (e.type == KeyRelease) key_ev(&e.xkey, 0);
    if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == wm_del) return 0;
    if (e.type == ButtonPress && e.xbutton.button == 1) { held = 1; mq_push(1, e.xbutton.x, e.xbutton.y); }
    else if (e.type == ButtonRelease && e.xbutton.button == 1) { held = 0; mq_push(3, e.xbutton.x, e.xbutton.y); }
    else if (e.type == MotionNotify && held) mq_push(2, e.xmotion.x, e.xmotion.y); }
  return 1;
}
/* um contexto por thread (como no iOS), compartilhando texturas com o primeiro */
void disp_make_current(void) {
  if (!tctx) {
    tctx = p_CreateContext(dpy, g_vi, ctx, 1);
    if (!tctx) { fprintf(stderr, "[disp] glXCreateContext falhou\n"); return; }
    if (!ctx) ctx = tctx;
  }
  p_MakeCurrent(dpy, win, tctx);
}
void disp_swap(void) { p_Swap(dpy, win); }
void *disp_getproc(const char *n) {
  void *p = p_GetProc ? p_GetProc((const unsigned char *)n) : 0;
  if (!p) p = dlsym(RTLD_DEFAULT, n);
  return p;
}
#endif
