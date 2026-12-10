#include "runtime.h"
#include <math.h>
#include <string.h>

SHIM(_malloc) { RET(gmalloc(ARG(0))); }
SHIM(_free) { gfree(ARG(0)); }
SHIM(_realloc) { RET(grealloc(ARG(0), ARG(1))); }
SHIM(_calloc) { RET(gmalloc(ARG(0) * ARG(1))); }
SHIM(__Znwm) { RET(gmalloc(ARG(0))); }
SHIM(__Znam) { RET(gmalloc(ARG(0))); }
SHIM(__ZnwmRKSt9nothrow_t) { RET(gmalloc(ARG(0))); }
SHIM(__ZdlPv) { gfree(ARG(0)); }
SHIM(__ZdaPv) { gfree(ARG(0)); }
SHIM(__ZdlPvRKSt9nothrow_t) { gfree(ARG(0)); }

SHIM(_memcpy) { memcpy(GP(ARG(0)), GP(ARG(1)), ARG(2)); RET(ARG(0)); }
SHIM(_memmove) { memmove(GP(ARG(0)), GP(ARG(1)), ARG(2)); RET(ARG(0)); }
SHIM(_memset) { memset(GP(ARG(0)), (int)ARG(1), ARG(2)); RET(ARG(0)); }
SHIM(_memcmp) { RET(memcmp(GP(ARG(0)), GP(ARG(1)), ARG(2))); }
SHIM(_strlen) { RET(strlen(GSTR(ARG(0)))); }
SHIM(_strcmp) { RET(strcmp(GSTR(ARG(0)), GSTR(ARG(1)))); }
SHIM(_strncmp) { RET(strncmp(GSTR(ARG(0)), GSTR(ARG(1)), ARG(2))); }
SHIM(_strcpy) { strcpy((char *)GP(ARG(0)), GSTR(ARG(1))); RET(ARG(0)); }
SHIM(_strncpy) { strncpy((char *)GP(ARG(0)), GSTR(ARG(1)), ARG(2)); RET(ARG(0)); }
SHIM(_strcat) { strcat((char *)GP(ARG(0)), GSTR(ARG(1))); RET(ARG(0)); }

SHIM(___cxa_atexit) { RET(0); }   /* destrutores no encerramento: ignorados por enquanto */
SHIM(___cxa_guard_acquire) { uint32_t g = ARG(0); if (L8(g)) RET(0); else RET(1); }
SHIM(___cxa_guard_release) { S8(ARG(0), 1); }
SHIM(___cxa_guard_abort) { }

#define M1D(n, fn) SHIM(n) { RETD(c, fn(ARGD(c, 0))); }
M1D(_sin, sin) M1D(_cos, cos) M1D(_tan, tan) M1D(_asin, asin) M1D(_acos, acos) M1D(_atan, atan)
M1D(_sqrt, sqrt) M1D(_floor, floor) M1D(_ceil, ceil) M1D(_fabs, fabs) M1D(_exp, exp) M1D(_log, log)
SHIM(_atan2) { RETD(c, atan2(ARGD(c, 0), ARGD(c, 2))); }
SHIM(_pow) { RETD(c, pow(ARGD(c, 0), ARGD(c, 2))); }
SHIM(_fmod) { RETD(c, fmod(ARGD(c, 0), ARGD(c, 2))); }
static inline float AF(CPU *c, int i) { float f; uint32_t u = c->r[i]; memcpy(&f, &u, 4); return f; }
static inline void RF(CPU *c, float f) { uint32_t u; memcpy(&u, &f, 4); c->r[0] = u; }
#define M1F(n, fn) SHIM(n) { RF(c, fn(AF(c, 0))); }
M1F(_sinf, sinf) M1F(_cosf, cosf) M1F(_tanf, tanf) M1F(_sqrtf, sqrtf) M1F(_floorf, floorf) M1F(_ceilf, ceilf) M1F(_fabsf, fabsf)
M1F(_asinf, asinf) M1F(_acosf, acosf) M1F(_atanf, atanf) M1F(_expf, expf) M1F(_logf, logf)
SHIM(_atan2f) { RF(c, atan2f(AF(c, 0), AF(c, 1))); }
SHIM(_powf) { RF(c, powf(AF(c, 0), AF(c, 1))); }
SHIM(_fmodf) { RF(c, fmodf(AF(c, 0), AF(c, 1))); }
SHIM(___divsi3) { int32_t b = (int32_t)c->r[1]; c->r[0] = b ? (uint32_t)((int32_t)c->r[0] / b) : 0; }
SHIM(___modsi3) { int32_t b = (int32_t)c->r[1]; c->r[0] = b ? (uint32_t)((int32_t)c->r[0] % b) : 0; }
SHIM(___udivsi3) { c->r[0] = c->r[1] ? c->r[0] / c->r[1] : 0; }
SHIM(___umodsi3) { c->r[0] = c->r[1] ? c->r[0] % c->r[1] : 0; }
