/* Camada C++ do iOS antigo (libstdc++ do GCC 4.2): std::string COW, list, rb-tree, SjLj, new/delete. Tudo opera na memoria guest. */
#include "runtime.h"

/* ---------------- std::string (layout: _M_p aponta para os chars; rep fica 12 bytes antes) ---------------- */
#define NPOS 0xffffffffu
#define REP(p)   ((p) - 12)
#define LEN(p)   L32((p) - 12)
#define CAP(p)   L32((p) - 8)
#define RC(p)    ((int32_t)L32((p) - 4))
static uint32_t empty_data(void) { static uint32_t e; if (!e) e = ld_find_import("__ZNSs4_Rep20_S_empty_rep_storageE") + 12; return e; }
static uint32_t rep_create(uint32_t len, uint32_t oldcap) {
  uint32_t cap = len;
  if (cap > oldcap && cap < 2 * oldcap) cap = 2 * oldcap;
  uint32_t r = gmalloc(12 + cap + 1);
  S32(r, len); S32(r + 4, cap); S32(r + 8, 0); G[r + 12 + len] = 0;
  return r + 12;
}
static void dispose(uint32_t p) {            /* _Rep::_M_dispose */
  if (p == empty_data()) return;
  int32_t old = RC(p); S32(p - 4, (uint32_t)(old - 1));
  if (old <= 0) gfree(REP(p));
}
static void set_len(uint32_t p, uint32_t n) { if (p == empty_data()) return; S32(p - 12, n); S32(p - 4, 0); G[p + n] = 0; }
static uint32_t data_of(uint32_t self) { return L32(self); }
static void str_assign_raw(uint32_t self, const char *s, uint32_t n) {
  uint32_t np = n ? rep_create(n, 0) : empty_data();
  if (n) memcpy(G + np, s, n);
  uint32_t op = data_of(self); S32(self, np); dispose(op);
}
static void mutate(uint32_t self, uint32_t pos, uint32_t len1, uint32_t len2) {
  uint32_t p = data_of(self), old = LEN(p), nsz = old + len2 - len1, how = old - pos - len1;
  uint32_t cap = p == empty_data() ? 0 : CAP(p);
  if (nsz > cap || RC(p) > 0) {
    uint32_t np = rep_create(nsz, cap);
    if (pos) memcpy(G + np, G + p, pos);
    if (how) memcpy(G + np + pos + len2, G + p + pos + len1, how);
    dispose(p); S32(self, np); p = np;
  } else if (how && len1 != len2) memmove(G + p + pos + len2, G + p + pos + len1, how);
  set_len(p, nsz);
}
static void reserve_n(uint32_t self, uint32_t n) {
  uint32_t p = data_of(self); uint32_t cap = p == empty_data() ? 0 : CAP(p);
  if (n != cap || RC(p) > 0) {
    if (n < LEN(p)) n = LEN(p);
    uint32_t np = rep_create(n, 0); memcpy(G + np, G + p, LEN(p) + 1); S32(np - 12, LEN(p));
    dispose(p); S32(self, np);
  }
}
SHIM(__ZNSsC1EPKcRKSaIcE) { const char *s = GSTR(ARG(1)); S32(ARG(0), empty_data()); str_assign_raw(ARG(0), s, (uint32_t)strlen(s)); RET(ARG(0)); }
SHIM(__ZNSsC1EPKcmRKSaIcE) { S32(ARG(0), empty_data()); str_assign_raw(ARG(0), GSTR(ARG(1)), ARG(2)); RET(ARG(0)); }
SHIM(__ZNSsC1ERKSs) { uint32_t o = L32(ARG(1)); if (o != empty_data() && RC(o) >= 0) S32(o - 4, (uint32_t)(RC(o) + 1)); else if (o != empty_data()) { S32(ARG(0), empty_data()); str_assign_raw(ARG(0), GSTR(o), LEN(o)); RET(ARG(0)); return; } S32(ARG(0), o); RET(ARG(0)); }
SHIM(__ZNSsC1ERKSsmm) { uint32_t o = L32(ARG(1)), pos = ARG(2), n = ARG(3); uint32_t sz = LEN(o); if (pos > sz) pos = sz; if (n > sz - pos) n = sz - pos;
  S32(ARG(0), empty_data()); str_assign_raw(ARG(0), GSTR(o) + pos, n); RET(ARG(0)); }
SHIM(__ZNSs4_Rep10_M_destroyERKSaIcE) { gfree(ARG(0)); }
SHIM(__ZNSs7reserveEm) { reserve_n(ARG(0), ARG(1)); }
SHIM(__ZNSs9_M_mutateEmmm) { mutate(ARG(0), ARG(1), ARG(2), ARG(3)); }
SHIM(__ZNSs14_M_replace_auxEmmmc) { uint32_t self = ARG(0), pos = ARG(1), n1 = ARG(2), n2 = ARG(3); mutate(self, pos, n1, n2); if (n2) memset(G + data_of(self) + pos, (int)ARG(4), n2); RET(self); }
static void append_raw(uint32_t self, const char *s, uint32_t n) {
  if (!n) return; uint32_t p = data_of(self), len = LEN(p) + n; char *tmp = (char *)malloc(n); memcpy(tmp, s, n);
  uint32_t cap = p == empty_data() ? 0 : CAP(p);
  if (len > cap || RC(p) > 0) reserve_n(self, len > 2 * cap ? len : 2 * cap > len ? 2 * cap : len);
  p = data_of(self); memcpy(G + p + LEN(p), tmp, n); free(tmp); set_len(p, len);
}
SHIM(__ZNSs6appendEPKc) { const char *s = GSTR(ARG(1)); append_raw(ARG(0), s, (uint32_t)strlen(s)); RET(ARG(0)); }
SHIM(__ZNSs6appendEPKcm) { append_raw(ARG(0), GSTR(ARG(1)), ARG(2)); RET(ARG(0)); }
SHIM(__ZNSs6appendERKSs) { uint32_t o = L32(ARG(1)); append_raw(ARG(0), GSTR(o), LEN(o)); RET(ARG(0)); }
SHIM(__ZNSs6appendEmc) { uint32_t n = ARG(1); if (n) { char *t = (char *)malloc(n); memset(t, (int)ARG(2), n); append_raw(ARG(0), t, n); free(t); } RET(ARG(0)); }
SHIM(__ZNSs6assignEPKcm) { uint32_t self = ARG(0); char *t = (char *)malloc(ARG(2) + 1); memcpy(t, GSTR(ARG(1)), ARG(2)); str_assign_raw(self, t, ARG(2)); free(t); RET(self); }
SHIM(__ZNSs6assignERKSs) { uint32_t self = ARG(0), o = L32(ARG(1)), cur = data_of(self);
  if (o != cur) { if (o != empty_data() && RC(o) >= 0) { S32(o - 4, (uint32_t)(RC(o) + 1)); S32(self, o); } else if (o == empty_data()) S32(self, o); else str_assign_raw(self, GSTR(o), LEN(o)); if (o != cur) dispose(cur); }
  RET(self); }
SHIM(__ZNSs7replaceEmmPKcm) { uint32_t self = ARG(0), pos = ARG(1), n1 = ARG(2), n2 = ARG(4); uint32_t sz = LEN(data_of(self)); if (pos > sz) { fprintf(stderr, "[rt] std::string::replace fora do intervalo\n"); exit(30); }
  if (n1 > sz - pos) n1 = sz - pos; char *t = (char *)malloc(n2 + 1); memcpy(t, GSTR(ARG(3)), n2); mutate(self, pos, n1, n2); if (n2) memcpy(G + data_of(self) + pos, t, n2); free(t); RET(self); }
SHIM(__ZNKSs4findEPKcmm) { uint32_t p = data_of(ARG(0)), sz = LEN(p), pos = ARG(2), n = ARG(3); const char *s = GSTR(ARG(1));
  if (n == 0) { RET(pos <= sz ? pos : NPOS); return; }
  for (; pos + n <= sz; pos++) if (!memcmp(G + p + pos, s, n)) { RET(pos); return; } RET(NPOS); }
SHIM(__ZNKSs4findEcm) { uint32_t p = data_of(ARG(0)), sz = LEN(p), pos = ARG(2); for (; pos < sz; pos++) if (G[p + pos] == (uint8_t)ARG(1)) { RET(pos); return; } RET(NPOS); }
SHIM(__ZNKSs5rfindEcm) { uint32_t p = data_of(ARG(0)), sz = LEN(p); if (!sz) { RET(NPOS); return; } uint32_t pos = ARG(2); if (pos > sz - 1) pos = sz - 1;
  for (int64_t i = pos; i >= 0; i--) if (G[p + i] == (uint8_t)ARG(1)) { RET((uint32_t)i); return; } RET(NPOS); }
SHIM(__ZNKSs12find_last_ofEPKcmm) { uint32_t p = data_of(ARG(0)), sz = LEN(p), pos = ARG(2), n = ARG(3); const char *s = GSTR(ARG(1)); if (!sz || !n) { RET(NPOS); return; }
  if (pos > sz - 1) pos = sz - 1; for (int64_t i = pos; i >= 0; i--) if (memchr(s, G[p + i], n)) { RET((uint32_t)i); return; } RET(NPOS); }
SHIM(__ZNKSs7compareEPKc) { uint32_t p = data_of(ARG(0)), sz = LEN(p); const char *s = GSTR(ARG(1)); uint32_t os = (uint32_t)strlen(s), l = sz < os ? sz : os; int r = memcmp(G + p, s, l); RET(r ? r : (int)(sz - os)); }

/* ---------------- std::list / std::map (rb-tree) ---------------- */
SHIM(__ZNSt15_List_node_base4hookEPS_) { uint32_t x = ARG(0), pos = ARG(1); S32(x, pos); S32(x + 4, L32(pos + 4)); S32(L32(pos + 4), x); S32(pos + 4, x); }
SHIM(__ZNSt15_List_node_base6unhookEv) { uint32_t x = ARG(0), nx = L32(x), pv = L32(x + 4); S32(pv, nx); S32(nx + 4, pv); }
#define COLOR(x) L32(x)
#define PARENT(x) L32((x) + 4)
#define LEFT(x) L32((x) + 8)
#define RIGHT(x) L32((x) + 12)
#define SET_COLOR(x, v) S32(x, v)
#define SET_PARENT(x, v) S32((x) + 4, v)
#define SET_LEFT(x, v) S32((x) + 8, v)
#define SET_RIGHT(x, v) S32((x) + 12, v)
enum { RED = 0, BLACK = 1 };
static uint32_t rb_inc(uint32_t x) {
  if (RIGHT(x)) { x = RIGHT(x); while (LEFT(x)) x = LEFT(x); }
  else { uint32_t y = PARENT(x); while (x == RIGHT(y)) { x = y; y = PARENT(y); } if (RIGHT(x) != y) x = y; }
  return x;
}
static uint32_t rb_dec(uint32_t x) {
  if (COLOR(x) == RED && PARENT(PARENT(x)) == x) x = RIGHT(x);
  else if (LEFT(x)) { uint32_t y = LEFT(x); while (RIGHT(y)) y = RIGHT(y); x = y; }
  else { uint32_t y = PARENT(x); while (x == LEFT(y)) { x = y; y = PARENT(y); } x = y; }
  return x;
}
SHIM(__ZSt18_Rb_tree_incrementPSt18_Rb_tree_node_base) { RET(rb_inc(ARG(0))); }
SHIM(__ZSt18_Rb_tree_incrementPKSt18_Rb_tree_node_base) { RET(rb_inc(ARG(0))); }
SHIM(__ZSt18_Rb_tree_decrementPSt18_Rb_tree_node_base) { RET(rb_dec(ARG(0))); }
static void rot_left(uint32_t x, uint32_t *root) {
  uint32_t y = RIGHT(x); SET_RIGHT(x, LEFT(y)); if (LEFT(y)) SET_PARENT(LEFT(y), x);
  SET_PARENT(y, PARENT(x));
  if (x == *root) *root = y; else if (x == LEFT(PARENT(x))) SET_LEFT(PARENT(x), y); else SET_RIGHT(PARENT(x), y);
  SET_LEFT(y, x); SET_PARENT(x, y);
}
static void rot_right(uint32_t x, uint32_t *root) {
  uint32_t y = LEFT(x); SET_LEFT(x, RIGHT(y)); if (RIGHT(y)) SET_PARENT(RIGHT(y), x);
  SET_PARENT(y, PARENT(x));
  if (x == *root) *root = y; else if (x == RIGHT(PARENT(x))) SET_RIGHT(PARENT(x), y); else SET_LEFT(PARENT(x), y);
  SET_RIGHT(y, x); SET_PARENT(x, y);
}
SHIM(__ZSt29_Rb_tree_insert_and_rebalancebPSt18_Rb_tree_node_baseS0_RS_) { /* (bool left, x, p, header) */
  uint32_t left = ARG(0) & 0xff, x = ARG(1), p = ARG(2), h = ARG(3); uint32_t root = PARENT(h);
  SET_PARENT(x, p); SET_LEFT(x, 0); SET_RIGHT(x, 0); SET_COLOR(x, RED);
  if (left) { SET_LEFT(p, x); if (p == h) { SET_PARENT(h, x); SET_RIGHT(h, x); root = x; } else if (p == LEFT(h)) SET_LEFT(h, x); }
  else { SET_RIGHT(p, x); if (p == RIGHT(h)) SET_RIGHT(h, x); }
  while (x != root && COLOR(PARENT(x)) == RED) {
    uint32_t xpp = PARENT(PARENT(x));
    if (PARENT(x) == LEFT(xpp)) {
      uint32_t y = RIGHT(xpp);
      if (y && COLOR(y) == RED) { SET_COLOR(PARENT(x), BLACK); SET_COLOR(y, BLACK); SET_COLOR(xpp, RED); x = xpp; }
      else { if (x == RIGHT(PARENT(x))) { x = PARENT(x); rot_left(x, &root); } SET_COLOR(PARENT(x), BLACK); SET_COLOR(PARENT(PARENT(x)), RED); rot_right(PARENT(PARENT(x)), &root); }
    } else {
      uint32_t y = LEFT(xpp);
      if (y && COLOR(y) == RED) { SET_COLOR(PARENT(x), BLACK); SET_COLOR(y, BLACK); SET_COLOR(xpp, RED); x = xpp; }
      else { if (x == LEFT(PARENT(x))) { x = PARENT(x); rot_right(x, &root); } SET_COLOR(PARENT(x), BLACK); SET_COLOR(PARENT(PARENT(x)), RED); rot_left(PARENT(PARENT(x)), &root); }
    }
  }
  SET_PARENT(h, root); SET_COLOR(root, BLACK);
}
static uint32_t rb_min(uint32_t x) { while (LEFT(x)) x = LEFT(x); return x; }
static uint32_t rb_max(uint32_t x) { while (RIGHT(x)) x = RIGHT(x); return x; }
SHIM(__ZSt28_Rb_tree_rebalance_for_erasePSt18_Rb_tree_node_baseRS_) {
  uint32_t z = ARG(0), h = ARG(1), root = PARENT(h), leftmost = LEFT(h), rightmost = RIGHT(h);
  uint32_t y = z, x = 0, xp = 0;
  if (!LEFT(y)) x = RIGHT(y); else if (!RIGHT(y)) x = LEFT(y); else { y = RIGHT(y); while (LEFT(y)) y = LEFT(y); x = RIGHT(y); }
  if (y != z) {
    SET_PARENT(LEFT(z), y); SET_LEFT(y, LEFT(z));
    if (y != RIGHT(z)) { xp = PARENT(y); if (x) SET_PARENT(x, PARENT(y)); SET_LEFT(PARENT(y), x); SET_RIGHT(y, RIGHT(z)); SET_PARENT(RIGHT(z), y); } else xp = y;
    if (root == z) root = y; else if (LEFT(PARENT(z)) == z) SET_LEFT(PARENT(z), y); else SET_RIGHT(PARENT(z), y);
    SET_PARENT(y, PARENT(z)); { uint32_t t = COLOR(y); SET_COLOR(y, COLOR(z)); SET_COLOR(z, t); } y = z;
  } else {
    xp = PARENT(y); if (x) SET_PARENT(x, PARENT(y));
    if (root == z) root = x; else if (LEFT(PARENT(z)) == z) SET_LEFT(PARENT(z), x); else SET_RIGHT(PARENT(z), x);
    if (leftmost == z) leftmost = !RIGHT(z) ? PARENT(z) : rb_min(x);
    if (rightmost == z) rightmost = !LEFT(z) ? PARENT(z) : rb_max(x);
  }
  if (COLOR(y) != RED) {
    while (x != root && (x == 0 || COLOR(x) == BLACK)) {
      if (x == LEFT(xp)) {
        uint32_t w = RIGHT(xp);
        if (COLOR(w) == RED) { SET_COLOR(w, BLACK); SET_COLOR(xp, RED); rot_left(xp, &root); w = RIGHT(xp); }
        if ((!LEFT(w) || COLOR(LEFT(w)) == BLACK) && (!RIGHT(w) || COLOR(RIGHT(w)) == BLACK)) { SET_COLOR(w, RED); x = xp; xp = PARENT(xp); }
        else { if (!RIGHT(w) || COLOR(RIGHT(w)) == BLACK) { SET_COLOR(LEFT(w), BLACK); SET_COLOR(w, RED); rot_right(w, &root); w = RIGHT(xp); }
          SET_COLOR(w, COLOR(xp)); SET_COLOR(xp, BLACK); if (RIGHT(w)) SET_COLOR(RIGHT(w), BLACK); rot_left(xp, &root); break; }
      } else {
        uint32_t w = LEFT(xp);
        if (COLOR(w) == RED) { SET_COLOR(w, BLACK); SET_COLOR(xp, RED); rot_right(xp, &root); w = LEFT(xp); }
        if ((!RIGHT(w) || COLOR(RIGHT(w)) == BLACK) && (!LEFT(w) || COLOR(LEFT(w)) == BLACK)) { SET_COLOR(w, RED); x = xp; xp = PARENT(xp); }
        else { if (!LEFT(w) || COLOR(LEFT(w)) == BLACK) { SET_COLOR(RIGHT(w), BLACK); SET_COLOR(w, RED); rot_left(w, &root); w = LEFT(xp); }
          SET_COLOR(w, COLOR(xp)); SET_COLOR(xp, BLACK); if (LEFT(w)) SET_COLOR(LEFT(w), BLACK); rot_right(xp, &root); break; }
      }
    }
    if (x) SET_COLOR(x, BLACK);
  }
  SET_PARENT(h, root); SET_LEFT(h, leftmost); SET_RIGHT(h, rightmost);
  RET(y);
}

/* ---------------- excecoes SjLj / runtime C++ ---------------- */
SHIM(__Unwind_SjLj_Register) { }
SHIM(__Unwind_SjLj_Unregister) { }
SHIM(__Unwind_SjLj_Resume) { fprintf(stderr, "[rt] _Unwind_SjLj_Resume: excecao C++ propagada (nao suportado ainda)\n"); exit(40); }
SHIM(___cxa_begin_catch) { RET(ARG(0)); }
SHIM(___cxa_end_catch) { }
SHIM(___cxa_rethrow) { fprintf(stderr, "[rt] __cxa_rethrow nao suportado\n"); exit(41); }
SHIM(___cxa_pure_virtual) { fprintf(stderr, "[rt] chamada virtual pura\n"); exit(42); }
SHIM(___gxx_personality_sj0) { fprintf(stderr, "[rt] personality chamada\n"); exit(43); }
SHIM(__ZSt17__throw_bad_allocv) { fprintf(stderr, "[rt] std::bad_alloc\n"); exit(44); }
SHIM(__ZSt20__throw_length_errorPKc) { fprintf(stderr, "[rt] std::length_error: %s\n", GSTR(ARG(0))); exit(45); }
SHIM(__ZSt20__throw_out_of_rangePKc) { fprintf(stderr, "[rt] std::out_of_range: %s\n", GSTR(ARG(0))); exit(46); }
SHIM(__ZN9__gnu_cxx18__exchange_and_addEPVii) { uint32_t p = ARG(0); uint32_t old = L32(p); S32(p, old + ARG(1)); RET(old); }
SHIM(__ZNSt8ios_base4InitC1Ev) { }
SHIM(__ZNSt8ios_base4InitD1Ev) { }
SHIM(__ZSt16__ostream_insertIcSt11char_traitsIcEERSt13basic_ostreamIT_T0_ES6_PKS3_i) { RET(ARG(0)); }
SHIM(___tcf_0) { } SHIM(___tcf_1) { } SHIM(___tcf_2) { } SHIM(___tcf_3) { } SHIM(___tcf_4) { } SHIM(___tcf_5) { } SHIM(___tcf_27) { } SHIM(___tcf_28) { }
SHIM(___switch8) { rt_unimplemented(c, "___switch8 (Thumb)"); }
SHIM(___switch16) { rt_unimplemented(c, "___switch16 (Thumb)"); }

/* depuracao: valida uma arvore rb (header guest) e imprime resumo */
static int dbg_rb_walk(uint32_t n, uint32_t par, uint32_t lo, uint32_t hi, int *cnt, int *bad, int d) {
  if (!n) return 0;
  if (d > 200) { (*bad)++; return 0; }
  (*cnt)++;
  uint32_t k = L32(n + 16);
  if (PARENT(n) != par) { (*bad)++; }
  if (k < lo || k > hi) { (*bad)++; }
  dbg_rb_walk(LEFT(n), n, lo, k, cnt, bad, d + 1);
  dbg_rb_walk(RIGHT(n), n, k, hi, cnt, bad, d + 1);
  return 0;
}
void dbg_rb(uint32_t hdr) {
  int cnt = 0, bad = 0;
  dbg_rb_walk(PARENT(hdr), hdr, 0, 0xffffffffu, &cnt, &bad, 0);
  fprintf(stderr, "[rbdbg] hdr=%x root=%x nodes_walk=%d node_count=%u bad=%d leftmost=%x rightmost=%x\n", hdr, PARENT(hdr), cnt, L32(hdr + 16), bad, LEFT(hdr), RIGHT(hdr));
}
