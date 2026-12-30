/* OpenGL ES 1.x. Com -DRT_REAL_GL chama o GLES de verdade (Android: <GLES/gl.h>); sem ele roda "headless" so respondendo ids/consultas. */
#include "runtime.h"
#ifdef RT_REAL_GL
#ifdef RT_DESKTOP_GL
#include "gl_desktop.h"
#include "display.h"
#else
#define GL_GLEXT_PROTOTYPES 1
#include <GLES/gl.h>
#include <GLES/glext.h>
#include "display.h"
#endif
#define GL(x) x
#else
#define GL(x) ((void)0)
#endif

static float AFl(CPU *c, int i) { float f; uint32_t u = ARG(i); memcpy(&f, &u, 4); return f; }
static uint32_t next_id = 1;
unsigned long rt_gl_draws, rt_gl_texs, rt_gl_ctex, rt_gl_calls;
static void gen(uint32_t n, uint32_t ptr) { for (uint32_t i = 0; i < n; i++) S32(ptr + 4 * i, next_id++); }

#define SIMPLE1(n, call) SHIM(n) { GL(call(ARG(0))); }
SIMPLE1(_glEnable, glEnable) SIMPLE1(_glDisable, glDisable) SIMPLE1(_glEnableClientState, glEnableClientState)
SIMPLE1(_glDisableClientState, glDisableClientState)
SIMPLE1(_glClientActiveTexture, glClientActiveTexture) SIMPLE1(_glCullFace, glCullFace) SIMPLE1(_glFrontFace, glFrontFace)
SIMPLE1(_glDepthFunc, glDepthFunc) SIMPLE1(_glClear, glClear) SIMPLE1(_glShadeModel, glShadeModel)
SHIM(_glDepthMask) { GL(glDepthMask(ARG(0))); }
SHIM(_glBindTexture) { GL(glBindTexture(ARG(0), ARG(1))); }
SHIM(_glBlendFunc) { GL(glBlendFunc(ARG(0), ARG(1))); }
SHIM(_glAlphaFunc) { GL(glAlphaFunc(ARG(0), AFl(c, 1))); }
SHIM(_glHint) { GL(glHint(ARG(0), ARG(1))); }
SHIM(_glColorMask) { GL(glColorMask(ARG(0), ARG(1), ARG(2), ARG(3))); }
SHIM(_glClearColor) { GL(glClearColor(AFl(c, 0), AFl(c, 1), AFl(c, 2), AFl(c, 3))); }
SHIM(_glClearDepthf) { GL(glClearDepthf(AFl(c, 0))); }
SHIM(_glDepthRangef) { GL(glDepthRangef(AFl(c, 0), AFl(c, 1))); }
SHIM(_glColor4f) { GL(glColor4f(AFl(c, 0), AFl(c, 1), AFl(c, 2), AFl(c, 3))); }
SHIM(_glColor4ub) { GL(glColor4ub(ARG(0), ARG(1), ARG(2), ARG(3))); }
SHIM(_glFogf) { GL(glFogf(ARG(0), AFl(c, 1))); }
SHIM(_glFogfv) { GL(glFogfv(ARG(0), (const GLfloat *)GP(ARG(1)))); }
int rt_up = 1;   /* fator de resolucao interna (1 = original 480x320; Android le upscale.txt) */
SHIM(_glLineWidth) { GL(glLineWidth(AFl(c, 0) * rt_up)); }
SHIM(_glPointSize) { GL(glPointSize(AFl(c, 0) * rt_up)); }
SHIM(_glLoadIdentity) { GL(glLoadIdentity()); }
/* Pilhas de matrizes emuladas em software. O jogo (feito p/ iPhone) empilha mais fundo do que algumas GPUs permitem (ex.: PowerVR D-Series/ANGLE:
   projecao = 2 niveis), o que da GL_STACK_OVERFLOW/UNDERFLOW e derruba o driver. Aqui push guarda a matriz atual (glGetFloatv) e pop a restaura (glLoadMatrixf). */
static unsigned g_mm = 0x1700; static int g_atex;
#define MSTK 48
static float g_mstk[4][MSTK][16]; static int g_mdepth[4];
static int mm_idx(void) { return g_mm == 0x1701 ? 1 : g_mm == 0x1702 ? (g_atex ? 3 : 2) : 0; }
SHIM(_glActiveTexture) { g_atex = (int)ARG(0) - 0x84C0; GL(glActiveTexture(ARG(0))); }
SHIM(_glMatrixMode) { g_mm = (unsigned)ARG(0); GL(glMatrixMode(g_mm)); }
SHIM(_glPushMatrix) {
  int i = mm_idx();
  if (g_mdepth[i] >= MSTK) { static int w; if (w++ < 5) fprintf(stderr, "[gl] pilha de matrizes cheia (modo 0x%x)\n", g_mm); return; }
  GL(glGetFloatv(i == 1 ? 0x0BA7 : i == 0 ? 0x0BA6 : 0x0BA8, g_mstk[i][g_mdepth[i]]));
  g_mdepth[i]++;
}
SHIM(_glPopMatrix) {
  int i = mm_idx();
  if (g_mdepth[i] <= 0) { static int w; if (w++ < 5) fprintf(stderr, "[gl] glPopMatrix sem push ignorado (modo 0x%x)\n", g_mm); return; }
  g_mdepth[i]--;
  GL(glLoadMatrixf(g_mstk[i][g_mdepth[i]]));
}
SHIM(_glLoadMatrixf) { GL(glLoadMatrixf((const GLfloat *)GP(ARG(0)))); }
SHIM(_glMultMatrixf) { GL(glMultMatrixf((const GLfloat *)GP(ARG(0)))); }
SHIM(_glOrthof) { GL(glOrthof(AFl(c, 0), AFl(c, 1), AFl(c, 2), AFl(c, 3), AFl(c, 4), AFl(c, 5))); }
SHIM(_glRotatef) { GL(glRotatef(AFl(c, 0), AFl(c, 1), AFl(c, 2), AFl(c, 3))); }
SHIM(_glScalef) { GL(glScalef(AFl(c, 0), AFl(c, 1), AFl(c, 2))); }
SHIM(_glTranslatef) { GL(glTranslatef(AFl(c, 0), AFl(c, 1), AFl(c, 2))); }
SHIM(_glScissor) { GL(glScissor(ARG(0) * rt_up, ARG(1) * rt_up, ARG(2) * rt_up, ARG(3) * rt_up)); }
SHIM(_glViewport) { if (getenv("DRIVER_TRACE_GL")) fprintf(stderr, "[gl] Viewport %d %d %d %d\n", ARG(0), ARG(1), ARG(2), ARG(3)); GL(glViewport(ARG(0) * rt_up, ARG(1) * rt_up, ARG(2) * rt_up, ARG(3) * rt_up)); }
SHIM(_glPixelStorei) { GL(glPixelStorei(ARG(0), ARG(1))); }
SHIM(_glTexEnvf) { GL(glTexEnvf(ARG(0), ARG(1), AFl(c, 2))); }
SHIM(_glTexEnvi) { GL(glTexEnvi(ARG(0), ARG(1), ARG(2))); }
SHIM(_glTexEnvfv) { GL(glTexEnvfv(ARG(0), ARG(1), (const GLfloat *)GP(ARG(2)))); }
SHIM(_glTexParameterf) { GL(glTexParameterf(ARG(0), ARG(1), AFl(c, 2))); }
SHIM(_glTexParameteri) { GL(glTexParameteri(ARG(0), ARG(1), ARG(2))); }
/* ponteiros de vertice: o endereco guest vira ponteiro do host (arrays client-side) */
extern unsigned long rt_gl_presents;
#define DLOG (getenv("DRIVER_DRAWLOG") && rt_gl_presents==(unsigned long)atoi(getenv("DRIVER_DRAWLOG")))
SHIM(_glVertexPointer) { if (DLOG) fprintf(stderr,"[dl] VertexPtr %d type=%x stride=%d p=%x\n",ARG(0),ARG(1),ARG(2),ARG(3)); GL(glVertexPointer(ARG(0), ARG(1), ARG(2), GP(ARG(3)))); }
SHIM(_glColorPointer) { if (DLOG) fprintf(stderr,"[dl] ColorPtr %d type=%x stride=%d\n",ARG(0),ARG(1),ARG(2)); GL(glColorPointer(ARG(0), ARG(1), ARG(2), GP(ARG(3)))); }
SHIM(_glTexCoordPointer) { if (DLOG) fprintf(stderr,"[dl] TexCoordPtr %d type=%x stride=%d\n",ARG(0),ARG(1),ARG(2)); GL(glTexCoordPointer(ARG(0), ARG(1), ARG(2), GP(ARG(3)))); }
SHIM(_glDrawArrays) { if (DLOG) fprintf(stderr,"[dl] DrawArrays mode=%x first=%d n=%d err=%x\n",ARG(0),ARG(1),ARG(2),0); rt_gl_draws++; GL(glDrawArrays(ARG(0), ARG(1), ARG(2))); }
SHIM(_glDrawElements) { if (DLOG) fprintf(stderr,"[dl] DrawElements mode=%x n=%d type=%x err=%x\n",ARG(0),ARG(1),ARG(2),0); rt_gl_draws++; GL(glDrawElements(ARG(0), ARG(1), ARG(2), GP(ARG(3)))); }
SHIM(_glGenTextures) {
#ifdef RT_REAL_GL
  glGenTextures(ARG(0), (GLuint *)GP(ARG(1)));
#else
  gen(ARG(0), ARG(1));
#endif
}
SHIM(_glDeleteTextures) { GL(glDeleteTextures(ARG(0), (const GLuint *)GP(ARG(1)))); }
/* texturas: PVRTC nao existe em GPUs nao-PowerVR -> o Android precisa decodificar para RGBA antes (ver README) */
SHIM(_glTexImage2D) { rt_gl_texs++; GL(glTexImage2D(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8) ? GP(ARG(8)) : 0)); }
SHIM(_glTexSubImage2D) { GL(glTexSubImage2D(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), GP(ARG(8)))); }
extern int pvrtc_decode(const uint8_t *d, int W, int H, int bpp, int has_alpha, uint8_t *out);
SHIM(_glCompressedTexImage2D) { /* PVRTC (0x8C00..0x8C03) -> RGBA8 por software */
  rt_gl_ctex++;
#ifdef RT_REAL_GL
  uint32_t fmt = ARG(2); int w = ARG(3), h = ARG(4);
  if (getenv("DRIVER_TRACE_GL")) fprintf(stderr, "[gl] CompressedTexImage2D lvl=%d fmt=%x %dx%d size=%d\n", (int)ARG(1), fmt, w, h, (int)ARG(6));
  if (fmt >= 0x8C00 && fmt <= 0x8C03 && w > 0 && h > 0) {
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * h * 4);
    pvrtc_decode((const uint8_t *)GP(ARG(7)), w, h, (fmt == 0x8C01 || fmt == 0x8C03) ? 2 : 4, fmt >= 0x8C02, rgba);
    glTexImage2D(ARG(0), ARG(1), 0x1908, w, h, 0, 0x1908, 0x1401, rgba);
    free(rgba);
  }
#endif
}
SHIM(_glReadPixels) { GL(glReadPixels(ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), GP(ARG(6)))); }
SHIM(_glGetError) { RET(0); }
SHIM(_glGetIntegerv) {
  uint32_t p = ARG(0), out = ARG(1);
#ifdef RT_REAL_GL
#ifdef RT_ANDROID
  if (p == 0x8D42 || p == 0x8D43) { S32(out, p == 0x8D42 ? 480 : 320); return; }   /* tela logica do iOS: 480x320 */
#else
  if (p == 0x8D42 || p == 0x8D43) { int w, h; disp_size(&w, &h); S32(out, p == 0x8D42 ? w : h); return; }
#endif
  glGetIntegerv(p, (GLint *)GP(out));
#else
  S32(out, p == 0x8D42 ? 480 : p == 0x8D43 ? 320 : p == 0x0D33 ? 1024 : 0);
#endif
}

extern int video_frame(uint8_t **out, int *w, int *h, unsigned *serial); extern void video_frame_done(void);
static unsigned vid_ser = ~0u; static int vid_w, vid_h;
#if defined(RT_REAL_GL) && (defined(RT_DESKTOP_GL) || defined(RT_ANDROID))
static GLuint vid_tex;
/* desenha o quadro do filme (se houver) sobre o quadrilatero de tela cheia; estado ja preparado pelo blit */
static int video_overlay(void) {
  uint8_t *px; int w, h; unsigned ser;
  if (!video_frame(&px, &w, &h, &ser)) return 0;
  if (!vid_tex) { glGenTextures(1, &vid_tex); glBindTexture(0x0DE1, vid_tex); glTexParameteri(0x0DE1, 0x2801, 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601); glTexParameteri(0x0DE1, 0x2802, 0x812F); glTexParameteri(0x0DE1, 0x2803, 0x812F); }
  glBindTexture(0x0DE1, vid_tex);
  if (ser != vid_ser) { if (w != vid_w || h != vid_h) { glTexImage2D(0x0DE1, 0, 0x1908, w, h, 0, 0x1908, 0x1401, px); vid_w = w; vid_h = h; } else glTexSubImage2D(0x0DE1, 0, 0, 0, w, h, 0x1908, 0x1401, px); vid_ser = ser; }
  video_frame_done(); return 1;
}
#endif
#if defined(RT_REAL_GL) && defined(RT_DESKTOP_GL)
/* A "tela" do iOS e um framebuffer RETRATO 320x480 que o UIKit gira para paisagem. Desenhamos num FBO fora da tela
   e giramos 90 graus ao apresentar. */
#define SURF_W 320
#define SURF_H 480
static __thread GLuint t_fbo, t_tex, t_depth;
static void make_surface(void) {
  glGenTextures(1, &t_tex); glBindTexture(0x0DE1, t_tex);
  glTexParameteri(0x0DE1, 0x2801, 0x2600); glTexParameteri(0x0DE1, 0x2800, 0x2600);
  glTexParameteri(0x0DE1, 0x2802, 0x812F); glTexParameteri(0x0DE1, 0x2803, 0x812F);
  glTexImage2D(0x0DE1, 0, 0x1908, SURF_W, SURF_H, 0, 0x1908, 0x1401, 0);
  glGenFramebuffers(1, &t_fbo); glBindFramebuffer(0x8D40, t_fbo);
  glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, t_tex, 0);
  glGenRenderbuffers(1, &t_depth); glBindRenderbuffer(0x8D41, t_depth);
  glRenderbufferStorage(0x8D41, 0x81A6, SURF_W, SURF_H);   /* DEPTH_COMPONENT24 */
  glFramebufferRenderbuffer(0x8D40, 0x8D00, 0x8D41, t_depth);
  if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) fprintf(stderr, "[gl] FBO incompleto\n");
  glBindTexture(0x0DE1, 0);
}
static void blit_rotated(void) {
  int ww, wh; disp_size(&ww, &wh);
  glPushAttrib(0xFFFFFFFF); glPushClientAttrib(0xFFFFFFFF);
  glBindFramebuffer(0x8D40, 0);
  glViewport(0, 0, ww, wh); glDisable(0x0B71); glDisable(0x0BE2); glDisable(0x0B44); glDisable(0x0B50); glDisable(0x0C11);
  glDisable(0x0B60); glDisable(0x0BC0);
  glMatrixMode(0x1701); glPushMatrix(); glLoadIdentity(); glMatrixMode(0x1700); glPushMatrix(); glLoadIdentity();
  glMatrixMode(0x1702); glPushMatrix(); glLoadIdentity();
  glColor4f(1, 1, 1, 1); glEnable(0x0DE1); glBindTexture(0x0DE1, t_tex);
  glTexEnvi(0x2300, 0x2200, 0x1E01);
  static int rot = -1; if (rot < 0) { const char *e = getenv("DRIVER_ROT"); rot = e ? atoi(e) : 1; }
  static const float cw[8]  = {1,0, 1,1, 0,1, 0,0};   /* BL BR TR TL -> (s,t): giro horario */
  static const float ccw[8] = {0,1, 0,0, 1,0, 1,1};
  const float *tc = rot ? ccw : cw; static const float vx[8] = {-1,-1, 1,-1, 1,1, -1,1};
  glBegin(0x0007);
  for (int i = 0; i < 4; i++) { glTexCoord2f(tc[i*2], tc[i*2+1]); glVertex2f(vx[i*2], vx[i*2+1]); }
  glEnd();
  if (video_overlay()) { static const float vt[8] = {0,1, 1,1, 1,0, 0,0}; glBegin(0x0007); for (int i = 0; i < 4; i++) { glTexCoord2f(vt[i*2], vt[i*2+1]); glVertex2f(vx[i*2], vx[i*2+1]); } glEnd(); }
  glMatrixMode(0x1702); glPopMatrix(); glMatrixMode(0x1701); glPopMatrix(); glMatrixMode(0x1700); glPopMatrix();
  glPopClientAttrib(); glPopAttrib();
}
#endif
#if defined(RT_REAL_GL) && defined(RT_ANDROID)
/* Android (GLES 1.x): mesma ideia do desktop, com as funcoes OES de framebuffer e um quadrilatero por arrays. */
#define SURF_W (320 * rt_up)
#define SURF_H (480 * rt_up)
static GLuint t_fbo, t_tex, t_depth;
extern void disp_letterbox(int *x, int *y, int *w, int *h);
static void make_surface(void) {
  glGenTextures(1, &t_tex); glBindTexture(0x0DE1, t_tex);
  glTexParameteri(0x0DE1, 0x2801, 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601);
  glTexParameteri(0x0DE1, 0x2802, 0x812F); glTexParameteri(0x0DE1, 0x2803, 0x812F);
  glTexImage2D(0x0DE1, 0, 0x1908, SURF_W, SURF_H, 0, 0x1908, 0x1401, 0);
  glGenFramebuffersOES(1, &t_fbo); glBindFramebufferOES(0x8D40, t_fbo);
  glFramebufferTexture2DOES(0x8D40, 0x8CE0, 0x0DE1, t_tex, 0);
  glGenRenderbuffersOES(1, &t_depth); glBindRenderbufferOES(0x8D41, t_depth);
  glRenderbufferStorageOES(0x8D41, 0x81A6 /* DEPTH_COMPONENT24_OES */, SURF_W, SURF_H);
  glFramebufferRenderbufferOES(0x8D40, 0x8D00, 0x8D41, t_depth);
  if (glCheckFramebufferStatusOES(0x8D40) != 0x8CD5) {   /* sem depth24: tenta 16 bits */
    glRenderbufferStorageOES(0x8D41, 0x81A5 /* DEPTH_COMPONENT16_OES */, SURF_W, SURF_H);
    glFramebufferRenderbufferOES(0x8D40, 0x8D00, 0x8D41, t_depth);
    if (glCheckFramebufferStatusOES(0x8D40) != 0x8CD5) fprintf(stderr, "[gl] FBO incompleto\n");
  }
  fprintf(stderr, "[gl] %s | %s | %s | FBO=%x err=%x\n", (const char *)glGetString(0x1F00), (const char *)glGetString(0x1F01), (const char *)glGetString(0x1F02), glCheckFramebufferStatusOES(0x8D40), glGetError());
  glBindTexture(0x0DE1, 0);
}
static const int caps_off[] = {0x0B71, 0x0BE2, 0x0B44, 0x0B50, 0x0C11, 0x0B60, 0x0BC0, 0x0B57 /* COLOR_MATERIAL */, 0x0BD0 /* DITHER */, 0x0B90 /* STENCIL */, 0x0BF1 /* LOGIC_OP */, 0x809E /* ALPHA_TO_COVERAGE */, 0x3000 /* CLIP_PLANE0 */, 0x0BA1 /* NORMALIZE */};
static void blit_rotated(void) {
  int ww, wh; disp_size(&ww, &wh);
  int lx, ly, lw, lh; disp_letterbox(&lx, &ly, &lw, &lh);
  int vp[4]; glGetIntegerv(0x0BA2, vp);
  GLint bound_tex = 0; glGetIntegerv(0x8069, &bound_tex);
  GLint mm = 0; glGetIntegerv(0x0BA0, &mm);
  GLfloat cc[4]; glGetFloatv(0x0B00, cc); GLfloat clr[4]; glGetFloatv(0x0C22, clr);
  GLint env = 0; glGetTexEnviv(0x2300, 0x2200, &env);
  GLint at = 0, cat = 0; glGetIntegerv(0x84E0, &at); glGetIntegerv(0x84E1, &cat);
  GLboolean caps[sizeof caps_off / sizeof *caps_off], tx2d, ca_v, ca_t, ca_c, ca_n;
  for (unsigned i = 0; i < sizeof caps_off / sizeof *caps_off; i++) caps[i] = glIsEnabled(caps_off[i]);
  glActiveTexture(0x84C0); glClientActiveTexture(0x84C0);
  tx2d = glIsEnabled(0x0DE1); ca_v = glIsEnabled(0x8074); ca_t = glIsEnabled(0x8078); ca_c = glIsEnabled(0x8076); ca_n = glIsEnabled(0x8075);
  glBindFramebufferOES(0x8D40, 0);
  GLboolean unit_on[3]; GLint ncu = 0;
  for (int u = 1; u <= 3; u++) { glActiveTexture(0x84C0 + u); glClientActiveTexture(0x84C0 + u); unit_on[u - 1] = glIsEnabled(0x0DE1); glDisable(0x0DE1); glDisableClientState(0x8078); }
  (void)ncu; glActiveTexture(0x84C0); glClientActiveTexture(0x84C0);
  for (unsigned i = 0; i < sizeof caps_off / sizeof *caps_off; i++) glDisable(caps_off[i]);
  glViewport(0, 0, ww, wh); glClearColor(0, 0, 0, 1); glClear(0x4000); glColorMask(1, 1, 1, 1);
  glViewport(lx, ly, lw, lh);
  glMatrixMode(0x1701); glPushMatrix(); glLoadIdentity(); glMatrixMode(0x1700); glPushMatrix(); glLoadIdentity();
  glMatrixMode(0x1702); glPushMatrix(); glLoadIdentity();
  glColor4f(1, 1, 1, 1); glEnable(0x0DE1); glBindTexture(0x0DE1, t_tex); glTexEnvi(0x2300, 0x2200, 0x1E01);
  static int rot = -1; if (rot < 0) rot = 1;
  static const float cw[8]  = {1,0, 1,1, 0,1, 0,0};
  static const float ccw[8] = {0,1, 0,0, 1,0, 1,1};
  static const float vx[8] = {-1,-1, 1,-1, 1,1, -1,1};
  glEnableClientState(0x8074); glEnableClientState(0x8078); glDisableClientState(0x8076); glDisableClientState(0x8075);
  glVertexPointer(2, 0x1406, 0, vx); glTexCoordPointer(2, 0x1406, 0, rot ? ccw : cw);
  glDrawArrays(6 /* TRIANGLE_FAN */, 0, 4);
  if (video_overlay()) { static const float vt[8] = {0,1, 1,1, 1,0, 0,0}; glTexCoordPointer(2, 0x1406, 0, vt); glDrawArrays(6, 0, 4); }
  glMatrixMode(0x1702); glPopMatrix(); glMatrixMode(0x1701); glPopMatrix(); glMatrixMode(0x1700); glPopMatrix(); glMatrixMode(mm);
  glBindTexture(0x0DE1, bound_tex);
  if (!tx2d) glDisable(0x0DE1);
  if (!ca_v) glDisableClientState(0x8074); if (!ca_t) glDisableClientState(0x8078); if (ca_c) glEnableClientState(0x8076); if (ca_n) glEnableClientState(0x8075);
  for (unsigned i = 0; i < sizeof caps_off / sizeof *caps_off; i++) if (caps[i]) glEnable(caps_off[i]);
  glColor4f(cc[0], cc[1], cc[2], cc[3]); glClearColor(clr[0], clr[1], clr[2], clr[3]); glTexEnvi(0x2300, 0x2200, env);
  for (int u = 1; u <= 3; u++) { glActiveTexture(0x84C0 + u); if (unit_on[u - 1]) glEnable(0x0DE1); }
  glActiveTexture(at); glClientActiveTexture(cat);
  glViewport(vp[0], vp[1], vp[2], vp[3]);
}
#endif

#if defined(RT_REAL_GL) && defined(RT_ANDROID)
static void dbg_readback(const char *tag, const uint8_t *vpx, int vw_, int vh_) {
  static int n; n++; if (n > 8 && n % 150) return;
  int ww, wh; disp_size(&ww, &wh); uint8_t px[4] = {0, 0, 0, 0};
  glFinish(); glReadPixels(ww / 2, wh / 2, 1, 1, 0x1908, 0x1401, px);
  GLenum e = glGetError(); int vs = -1;
  if (vpx && vw_ > 0 && vh_ > 0) { const uint8_t *q = vpx + ((size_t)(vh_ / 2) * vw_ + vw_ / 2) * 4; vs = q[0] + q[1] + q[2]; }
  fprintf(stderr, "[gl] %s #%d janela(centro)=%d,%d,%d,%d glerr=%x video(centro soma rgb)=%d\n", tag, n, px[0], px[1], px[2], px[3], e, vs);
}
#endif
/* framebuffers (OES): o framebuffer 0 e a janela; a "renderbuffer" do EAGL e so um nome (sem objetos GL reais) */
SHIM(_glGenFramebuffersOES) { gen(ARG(0), ARG(1)); }
SHIM(_glGenRenderbuffersOES) { gen(ARG(0), ARG(1)); }
SHIM(_glDeleteFramebuffersOES) { }
SHIM(_glDeleteRenderbuffersOES) { }
SHIM(_glBindFramebufferOES) {
#if defined(RT_REAL_GL) && defined(RT_DESKTOP_GL)
  if (t_fbo) glBindFramebuffer(0x8D40, ARG(1) ? t_fbo : 0);
#elif defined(RT_REAL_GL) && defined(RT_ANDROID)
  if (t_fbo) glBindFramebufferOES(0x8D40, ARG(1) ? t_fbo : 0);
#endif
}
SHIM(_glBindRenderbufferOES) { if (getenv("DRIVER_TRACE_GL")) fprintf(stderr, "[gl] BindRenderbuffer %x %u\n", ARG(0), ARG(1)); }
SHIM(_glFramebufferRenderbufferOES) { if (getenv("DRIVER_TRACE_GL")) fprintf(stderr, "[gl] FbRb %x %x %x %u\n", ARG(0), ARG(1), ARG(2), ARG(3)); }
SHIM(_glRenderbufferStorageOES) { if (getenv("DRIVER_TRACE_GL")) fprintf(stderr, "[gl] RbStorage %x %x %d %d\n", ARG(0), ARG(1), ARG(2), ARG(3)); }
SHIM(_glCheckFramebufferStatusOES) { RET(0x8CD5); }

/* ---- ponte com o EAGLContext ---- */
unsigned long rt_gl_presents;
static int gl_ready;
void rt_gl_setcurrent(void) {
#if defined(RT_REAL_GL) && defined(RT_DESKTOP_GL)
  disp_make_current();
  if (!gl_ready) { gl_load_all(); gl_ready = 1; }
  if (!t_fbo) { make_surface(); glBindFramebuffer(0x8D40, t_fbo); glViewport(0, 0, SURF_W, SURF_H); }
#elif defined(RT_REAL_GL) && defined(RT_ANDROID)
  disp_make_current();
  if (!t_fbo) { make_surface(); glBindFramebufferOES(0x8D40, t_fbo); glViewport(0, 0, SURF_W, SURF_H); }
#endif
}
static void write_ppm(const char *path) {
#if defined(RT_REAL_GL) && defined(RT_DESKTOP_GL)
  int w, h; disp_size(&w, &h);
  uint8_t *px = (uint8_t *)malloc((size_t)w * h * 4);
  glPixelStorei(0x0D05, 1); glReadPixels(0, 0, w, h, 0x1908, 0x1401, px);
  FILE *f = fopen(path, "wb"); if (!f) { free(px); return; }
  fprintf(f, "P6 %d %d 255\n", w, h);
  for (int y = h - 1; y >= 0; y--) for (int x = 0; x < w; x++) fwrite(px + ((size_t)y * w + x) * 4, 1, 3, f);
  fclose(f); free(px);
#else
  (void)path;
#endif
}
/* chamado pela thread do jogo enquanto dorme durante um filme: desenha e apresenta o quadro novo do video */
extern unsigned video_serial(void);
void rt_gl_video_pump(void) {
#if defined(RT_REAL_GL) && (defined(RT_DESKTOP_GL) || defined(RT_ANDROID))
  static __thread unsigned last = ~0u;
  disp_make_current();
  if (!t_fbo) return;
  unsigned s = video_serial(); if (s == last) return; last = s;
  { static int n; if (n < 3) { n++; fprintf(stderr, "[video] pump #%d serial=%u\n", n, s); } }
  blit_rotated();
#ifdef RT_ANDROID
  { uint8_t *vp_; int vw2, vh2; unsigned sr; extern int video_frame(uint8_t **, int *, int *, unsigned *); extern void video_frame_done(void); if (video_frame(&vp_, &vw2, &vh2, &sr)) { dbg_readback("video", vp_, vw2, vh2); video_frame_done(); } }
#endif
  { static int n; const char *vs = getenv("DRIVER_VSNAP"); if (vs && ++n == 90) write_ppm(vs); }
  disp_swap();
#if defined(RT_DESKTOP_GL)
  glBindFramebuffer(0x8D40, t_fbo);
#else
  glBindFramebufferOES(0x8D40, t_fbo);
#endif
#endif
}
#ifdef RT_ANDROID
#include <unistd.h>
#include <sys/syscall.h>
#endif
extern volatile int rt_game_tid;
void rt_gl_present(void) {
  rt_gl_presents++;
#ifdef RT_ANDROID
  rt_game_tid = (int)syscall(SYS_gettid);   /* ultima thread que apresentou = thread do jogo (a principal apresenta so no inicio) */
#endif
#if defined(RT_REAL_GL) && defined(RT_DESKTOP_GL)
  const char *snap = getenv("DRIVER_SNAPSHOT"); const char *at = getenv("DRIVER_SNAPSHOT_AT");
  if (!t_fbo) return;
  blit_rotated();
  if (snap && (unsigned long)(at ? atoi(at) : 60) == rt_gl_presents) write_ppm(snap);
  disp_swap();
  glBindFramebuffer(0x8D40, t_fbo);
#elif defined(RT_REAL_GL) && defined(RT_ANDROID)
  disp_make_current();
  if (!t_fbo) { static int w; if (!w++) fprintf(stderr, "[gl] present sem FBO (jogo ainda nao criou a superficie)\n"); return; }
  blit_rotated();
  dbg_readback("present", 0, 0, 0);
  { static int n; if (n < 3) { n++; int lx, ly, lw, lh; disp_letterbox(&lx, &ly, &lw, &lh); fprintf(stderr, "[gl] present #%d letterbox=%d,%d %dx%d glerr=%x\n", n, lx, ly, lw, lh, glGetError()); } }
  disp_swap();
  glBindFramebufferOES(0x8D40, t_fbo);
#endif
}
