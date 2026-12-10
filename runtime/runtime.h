#pragma once
#include "armrt.h"
#include <stdio.h>
#include <stdlib.h>

/* ---- mapa de memoria do guest ---- */
#define GM_IMAGE_END   0x01000000u   /* imagem Mach-O (inclui bss/common) */
#define GM_HEAP_BASE   0x10000000u
#define GM_HEAP_END    0x70000000u
#define GM_STACK_TOP   0x7ff00000u
#define GM_STACK_SIZE  0x00800000u
#define GM_DATA_BASE   0xE0000000u   /* objetos de dados importados (classes, vtables...) */
#define GM_DATA_SIZE   0x00100000u
#define GM_IMPORT_BASE 0xF0000000u   /* enderecos "falsos" de funcoes importadas */

typedef struct { uint32_t vm, vmsize, fileoff, filesize; } LdSeg;
typedef struct { uint32_t addr; uint32_t kind; uint32_t val; } LdBind; /* kind 0: +val ; 1: +endereco do import val */

extern const unsigned ld_entry, ld_nsegs, ld_nnames, ld_nbinds, ld_nrels, ld_ninits;
extern const LdSeg ld_segs[];
extern const char *const ld_names[];
extern const unsigned char ld_is_func[];
extern void (*const ld_shim[])(CPU *);
extern const LdBind ld_binds[], ld_rels[];
extern const unsigned ld_inits[];

/* memoria */
void mem_init(void);
void mem_commit(uint32_t addr, uint32_t size);
uint32_t gmalloc(uint32_t size);
void gfree(uint32_t p);
uint32_t grealloc(uint32_t p, uint32_t size);
uint32_t gsize(uint32_t p);

/* loader */
int ld_load(const char *exe_path);
uint32_t ld_import_addr(unsigned idx);
uint32_t ld_find_import(const char *name);
void ld_run_inits(void);
void guest_call(CPU *c, uint32_t addr);
uint32_t guest_call_args(uint32_t addr, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3);
void rt_unimplemented(CPU *c, const char *name);
extern const char *rt_last_shim;

/* convencoes de shim (ABI iOS ARM, softfp) */
#define SHIM(name) void S_##name(CPU *c)
#define ARG(i) ((i) < 4 ? c->r[i] : L32(c->r[13] + 4 * ((i) - 4)))
#define RET(v) (c->r[0] = (uint32_t)(v))
#define GP(a) ((void *)(G + (uint32_t)(a)))
#define GSTR(a) ((const char *)(G + (uint32_t)(a)))
static inline double ARGD(CPU *c, int slot) { /* double em r[slot],r[slot+1] */
  uint64_t u = (uint64_t)c->r[slot + 1] << 32 | c->r[slot]; double d; memcpy(&d, &u, 8); return d; }
static inline void RETD(CPU *c, double d) { uint64_t u; memcpy(&u, &d, 8); c->r[0] = (uint32_t)u; c->r[1] = (uint32_t)(u >> 32); }

/* ---- Objective-C ---- */
uint32_t ld_alloc_data(uint32_t size);
void objc_init(void);
uint32_t objc_class_by_name(const char *name);
const char *objc_class_name(uint32_t cls);
uint32_t objc_send(uint32_t self, const char *sel, uint32_t a2, uint32_t a3);   /* [self sel:a2 :a3] vindo do host */
uint32_t objc_new_string(const char *s);        /* cria NSString (CFConstantString) no guest */
const char *objc_cstr(uint32_t nsstring);       /* conteudo de um NSString nativo */
typedef void (*NativeFn)(CPU *);
typedef struct { const char *cls, *sel; NativeFn fn; } NativeMethod;
extern const NativeMethod native_methods[];
extern const char *const native_supers[][2];    /* {classe, superclasse} */

uint32_t ld_register_func(void (*f)(CPU *));
uint32_t objc_send_sel(uint32_t self, uint32_t sel, uint32_t a2, uint32_t a3);
