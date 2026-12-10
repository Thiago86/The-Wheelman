/* Runtime Objective-C minimo (ABI "objc2" 32 bits): classes locais do Mach-O + classes nativas do host. */
#include "runtime.h"

extern const char *const ld_names[];
extern uint32_t ld_data_alloc(uint32_t);

typedef struct Meth { uint32_t sel, imp; } Meth;
typedef struct Cls {
  uint32_t addr, super, isa, instsize;
  const char *name; int is_meta, local;
  unsigned nmeth; Meth *meth;
} Cls;
static Cls *classes; static unsigned ncls, capcls;

static Cls *cls_find(uint32_t a) { for (unsigned i = 0; i < ncls; i++) if (classes[i].addr == a) return &classes[i]; return 0; }
static Cls *cls_add(uint32_t a) {
  if (ncls == capcls) { capcls = capcls ? capcls * 2 : 256; classes = (Cls *)realloc(classes, capcls * sizeof(Cls)); }
  Cls *c = &classes[ncls++]; memset(c, 0, sizeof *c); c->addr = a; return c;
}
/* tabela hash simples addr -> indice para acelerar */
#define HB 4096
static int16_t hidx[HB]; static int hready;
static void hrebuild(void) {
  memset(hidx, -1, sizeof hidx);
  for (unsigned i = 0; i < ncls; i++) { unsigned h = (classes[i].addr >> 2) & (HB - 1); while (hidx[h] >= 0) h = (h + 1) & (HB - 1); hidx[h] = (int16_t)i; }
  hready = 1;
}
static Cls *C(uint32_t a) {
  if (!hready) return 0;
  unsigned h = (a >> 2) & (HB - 1);
  while (hidx[h] >= 0) { if (classes[hidx[h]].addr == a) return &classes[hidx[h]]; h = (h + 1) & (HB - 1); }
  return 0;
}

static void load_methods(Cls *k, uint32_t ml) {
  if (!ml) return;
  uint32_t cnt = L32(ml + 4);
  k->meth = (Meth *)calloc(cnt, sizeof(Meth)); k->nmeth = cnt;
  for (uint32_t i = 0; i < cnt; i++) { uint32_t m = ml + 8 + 12 * i; k->meth[i].sel = L32(m); k->meth[i].imp = L32(m + 8); }
}
static const char *native_super(const char *n) {
  for (int i = 0; native_supers[i][0]; i++) if (!strcmp(native_supers[i][0], n)) return native_supers[i][1];
  return "NSObject";
}
static uint32_t find_import_class(const char *name, int meta) {
  char buf[128]; snprintf(buf, sizeof buf, "%s%s", meta ? "_OBJC_METACLASS_$_" : "_OBJC_CLASS_$_", name);
  return ld_find_import(buf);
}

uint32_t objc_class_by_name(const char *name) {
  for (unsigned i = 0; i < ncls; i++) if (!classes[i].is_meta && classes[i].name && !strcmp(classes[i].name, name)) return classes[i].addr;
  return 0;
}
const char *objc_class_name(uint32_t a) { Cls *k = C(a); return k ? k->name : "?"; }

extern const unsigned ld_nnames;
void objc_init(void) {
  /* 1) classes importadas (blocos de dados) */
  for (unsigned i = 0; i < ld_nnames; i++) {
    const char *n = ld_names[i];
    int meta = !strncmp(n, "_OBJC_METACLASS_$_", 18), cl = !strncmp(n, "_OBJC_CLASS_$_", 14);
    if (!meta && !cl) continue;
    Cls *k = cls_add(ld_import_addr(i)); k->name = n + (meta ? 18 : 14); k->is_meta = meta; k->local = 0; k->instsize = 256;
  }
  /* classes nativas referenciadas so por heranca (UIResponder etc.) */
  for (int i = 0; native_supers[i][0]; i++) for (int col = 1; col >= 0; col--) {
    const char *sn = native_supers[i][col];
    if (!find_import_class(sn, 0)) {
      Cls *k = cls_add(ld_alloc_data(0x40)); k->name = sn; k->instsize = 256;
      Cls *m = cls_add(ld_alloc_data(0x40)); m->name = sn; m->is_meta = 1;
      hrebuild();
    }
  }
  hrebuild();
  /* ligar isa/superclass dos blocos importados */
  for (unsigned i = 0; i < ncls; i++) {
    Cls *k = &classes[i]; if (k->local) continue;
    uint32_t sup;
    if (k->is_meta) {
      if (!strcmp(k->name, "NSObject")) sup = find_import_class("NSObject", 0);
      else sup = find_import_class(native_super(k->name), 1);
      k->isa = find_import_class("NSObject", 1);
    } else {
      sup = !strcmp(k->name, "NSObject") ? 0 : find_import_class(native_super(k->name), 0);
      k->isa = find_import_class(k->name, 1);
      if (!k->isa) { Cls *m = cls_add(ld_alloc_data(0x40)); m->name = k->name; m->is_meta = 1; k->isa = m->addr; m->isa = find_import_class("NSObject", 1); hrebuild(); k = &classes[i]; }
    }
    k->super = sup; S32(k->addr, k->isa); S32(k->addr + 4, sup);
  }
  hrebuild();
  /* 2) classes locais do __objc_classlist */
  extern const unsigned ld_classlist, ld_nclasslist;
  for (unsigned i = 0; i < ld_nclasslist; i++) {
    uint32_t a = L32(ld_classlist + 4 * i);
    for (int m = 0; m < 2; m++) {
      uint32_t ca = m ? L32(a) : a;                  /* classe e depois metaclasse (isa) */
      uint32_t ro = L32(ca + 16) & ~3u;
      Cls *k = cls_add(ca);
      k->local = 1; k->is_meta = m; k->super = L32(ca + 4); k->isa = L32(ca);
      k->name = (const char *)GP(L32(ro + 16)); k->instsize = L32(ro + 8);
      load_methods(k, L32(ro + 20));
    }
  }
  hrebuild();
  /* constantes NSString exportadas (nomes de notificacao, chaves...) */
  for (unsigned i = 0; i < ld_nnames; i++) {
    const char *n = ld_names[i];
    if (ld_is_func[i]) continue;
    size_t l = strlen(n);
    if ((l > 12 && !strcmp(n + l - 12, "Notification")) || (l > 3 && !strcmp(n + l - 3, "Key")) || (l > 4 && !strcmp(n + l - 4, "Mode")) ||
        !strncmp(n, "_kEAGL", 6) || !strncmp(n, "_kCFRunLoop", 11))
      S32(ld_import_addr(i), objc_new_string(n + 1));
  }
  fprintf(stderr, "[objc] %u classes registradas (%u locais)\n", ncls, ld_nclasslist);
}

/* ---- despacho ---- */
typedef struct { uint32_t cls, sel; uint32_t imp; NativeFn fn; } CE;
#define CS 8192
static CE cache[CS];
static const char *seen_unhandled[512]; static int nseen;

static int find_native(const char *cn, const char *sn, NativeFn *f) {
  for (const NativeMethod *m = native_methods; m->cls; m++) if (!strcmp(m->cls, cn) && !strcmp(m->sel, sn)) { *f = m->fn; return 1; }
  return 0;
}
static int lookup(uint32_t cls, uint32_t sel, uint32_t *imp, NativeFn *fn) {
  const char *sn = GSTR(sel);
  for (uint32_t a = cls; a; ) {
    Cls *k = C(a); if (!k) break;
    for (unsigned i = 0; i < k->nmeth; i++) if (k->meth[i].sel == sel || !strcmp(GSTR(k->meth[i].sel), sn)) { *imp = k->meth[i].imp; return 1; }
    if (!k->local || k->nmeth == 0 || 1) { /* nativos podem estar em qualquer nivel */
      char key[160]; snprintf(key, sizeof key, "%s%s", k->is_meta ? "+" : "-", k->name);
      NativeFn f; if (find_native(key, sn, &f)) { *fn = f; return 1; }
    }
    a = k->super;
  }
  return 0;
}
static void dispatch(CPU *c, uint32_t start_cls) {
  uint32_t sel = c->r[1];
  unsigned h = ((start_cls >> 3) ^ (sel >> 2)) & (CS - 1);
  CE *e = &cache[h];
  if (e->cls != start_cls || e->sel != sel) {
    uint32_t imp = 0; NativeFn fn = 0;
    if (!lookup(start_cls, sel, &imp, &fn)) {
      Cls *k = C(start_cls); char tag[200]; snprintf(tag, sizeof tag, "%s%s %s", k && k->is_meta ? "+" : "-", k ? k->name : "?", GSTR(sel));
      int dup = 0; for (int i = 0; i < nseen; i++) if (!strcmp(seen_unhandled[i], tag)) dup = 1;
      if (!dup && nseen < 512) { seen_unhandled[nseen++] = strdup(tag); fprintf(stderr, "[objc] mensagem nao tratada (retorna nil): %s\n", tag); }
      c->r[0] = 0; c->r[1] = 0; return;
    }
    e->cls = start_cls; e->sel = sel; e->imp = imp; e->fn = fn;
    if (getenv("DRIVER_TRACE_OBJC")) { Cls *k = C(start_cls); fprintf(stderr, "[objc] %s%s %s -> %s\n", k && k->is_meta ? "+" : "-", k ? k->name : "?", GSTR(sel), fn ? "nativo" : "guest"); }
  }
  if (e->fn) e->fn(c); else ind_call(c, e->imp);
}
SHIM(_objc_msgSend) {
  uint32_t self = c->r[0];
  if (!self) { c->r[0] = 0; c->r[1] = 0; return; }
  dispatch(c, L32(self));
}
SHIM(_objc_msgSend_stret) {   /* r0 = ponteiro de retorno, r1 = self, r2 = sel */
  uint32_t self = c->r[1];
  if (!self) return;
  uint32_t r0 = c->r[0], r1 = c->r[1], r2 = c->r[2];
  /* o handler/IMP tambem espera (ret, self, sel); so precisamos achar a classe */
  uint32_t sel = r2; (void)r0; (void)r1;
  uint32_t imp = 0; NativeFn fn = 0;
  if (lookup(L32(self), sel, &imp, &fn)) { if (fn) fn(c); else ind_call(c, imp); }
}
SHIM(_objc_msgSendSuper2) {   /* r0 = struct {receiver, class_atual} */
  uint32_t sp = c->r[0], recv = L32(sp), cur = L32(sp + 4);
  Cls *k = C(cur); c->r[0] = recv;
  dispatch(c, k ? k->super : 0);
}
SHIM(_objc_getProperty) { RET(L32(ARG(0) + ARG(2))); }
SHIM(_objc_setProperty) { /* (self, _cmd, offset, newValue, atomic, shouldCopy) */ S32(ARG(0) + ARG(2), ARG(3)); }
SHIM(_objc_enumerationMutation) { }

uint32_t objc_send(uint32_t self, const char *sel, uint32_t a2, uint32_t a3) {
  CPU c; memset(&c, 0, sizeof c);
  /* sel precisa viver no guest */
  uint32_t s = gmalloc((uint32_t)strlen(sel) + 1); memcpy(G + s, sel, strlen(sel) + 1);
  c.r[0] = self; c.r[1] = s; c.r[2] = a2; c.r[3] = a3; c.r[13] = GM_STACK_TOP - 0x4000; c.r[14] = 0xdead0000;
  S__objc_msgSend(&c);
  return c.r[0];
}

/* ---- NSString (CFConstantString) ---- */
static uint32_t cfstring_class;
uint32_t objc_new_string(const char *s) {
  if (!cfstring_class) cfstring_class = ld_find_import("___CFConstantStringClassReference");
  uint32_t o = gmalloc(16), buf = gmalloc((uint32_t)strlen(s) + 1);
  memcpy(G + buf, s, strlen(s) + 1);
  S32(o, cfstring_class); S32(o + 4, 0x7c8); S32(o + 8, buf); S32(o + 12, (uint32_t)strlen(s));
  return o;
}
const char *objc_cstr(uint32_t ns) { return ns ? GSTR(L32(ns + 8)) : ""; }

uint32_t objc_instance_size(uint32_t cls) { Cls *k = C(cls); uint32_t n = k ? k->instsize : 256; return n < 16 ? 16 : n; }

uint32_t objc_send_sel(uint32_t self, uint32_t sel, uint32_t a2, uint32_t a3) {
  CPU c; memset(&c, 0, sizeof c);
  c.r[0] = self; c.r[1] = sel; c.r[2] = a2; c.r[3] = a3; c.r[13] = GM_STACK_TOP - 0x4000; c.r[14] = 0xdead0000;
  S__objc_msgSend(&c);
  return c.r[0];
}
