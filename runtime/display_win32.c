/* Janela Win32 + contexto WGL (Windows). Requer -lgdi32 -lopengl32 -luser32. */
#if defined(RT_DISPLAY) && defined(_WIN32)
#include "display.h"
#include <windows.h>
#include <stdio.h>
static HWND hwnd; static HDC hdc; static HGLRC rc; static __thread HGLRC trc; static int W, H, closed;
static HMODULE glmod;
void disp_size(int *w, int *h) { *w = W; *h = H; }
static int mq[256][3], mqh, mqt;
static void mq_push(int e, int a, int b) { int n = (mqt + 1) & 255; if (n == mqh) return; mq[mqt][0] = e; mq[mqt][1] = a; mq[mqt][2] = b; mqt = n; }
int disp_poll_mouse(int *ev, int *x, int *y) { if (mqh == mqt) return 0; *ev = mq[mqh][0]; *x = mq[mqh][1]; *y = mq[mqh][2]; mqh = (mqh + 1) & 255; return 1; }
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_CLOSE || m == WM_DESTROY) { closed = 1; return 0; }
  if (m == WM_LBUTTONDOWN) { SetCapture(h); mq_push(1, (short)LOWORD(l), (short)HIWORD(l)); return 0; }
  if (m == WM_LBUTTONUP) { ReleaseCapture(); mq_push(3, (short)LOWORD(l), (short)HIWORD(l)); return 0; }
  if (m == WM_MOUSEMOVE && (w & MK_LBUTTON)) { mq_push(2, (short)LOWORD(l), (short)HIWORD(l)); return 0; }
  return DefWindowProcA(h, m, w, l);
}
int disp_create(int w, int h, const char *title) {
  WNDCLASSA wc = {0}; wc.lpfnWndProc = wp; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "DriverRecomp"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  wc.style = CS_OWNDC; RegisterClassA(&wc);
  RECT r = {0, 0, w, h}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowA("DriverRecomp", title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
  if (!hwnd) { fprintf(stderr, "[disp] CreateWindow falhou\n"); return -1; }
  hdc = GetDC(hwnd);
  PIXELFORMATDESCRIPTOR pfd = {0}; pfd.nSize = sizeof pfd; pfd.nVersion = 1;
  pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; pfd.iPixelType = PFD_TYPE_RGBA;
  pfd.cColorBits = 32; pfd.cDepthBits = 24; pfd.cStencilBits = 8; pfd.iLayerType = PFD_MAIN_PLANE;
  int pf = ChoosePixelFormat(hdc, &pfd);
  if (!pf || !SetPixelFormat(hdc, pf, &pfd)) { fprintf(stderr, "[disp] formato de pixel falhou\n"); return -1; }
  glmod = LoadLibraryA("opengl32.dll");
  W = w; H = h; return 0;
}
int disp_key(int k) {
  static const int vk[4][2] = {{VK_LEFT, 0x41}, {VK_RIGHT, 0x44}, {VK_UP, 0x57}, {VK_DOWN, 0x53}};
  if (k < 0 || k > 3) return 0;
  return (GetAsyncKeyState(vk[k][0]) & 0x8000) || (GetAsyncKeyState(vk[k][1]) & 0x8000);
}
int disp_pump(void) {
  MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
  return !closed;
}
/* um contexto por thread (como no iOS), compartilhando texturas com o primeiro */
void disp_make_current(void) {
  if (!trc) {
    trc = wglCreateContext(hdc);
    if (!trc) { fprintf(stderr, "[disp] wglCreateContext falhou\n"); return; }
    if (rc) wglShareLists(rc, trc); else rc = trc;
  }
  wglMakeCurrent(hdc, trc);
}
void disp_swap(void) { SwapBuffers(hdc); }
void *disp_getproc(const char *n) {
  void *p = (void *)wglGetProcAddress(n);
  if (!p || p == (void *)1 || p == (void *)2 || p == (void *)3 || p == (void *)-1) p = glmod ? (void *)GetProcAddress(glmod, n) : 0;
  return p;
}
#endif
