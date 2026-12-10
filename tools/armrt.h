#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
typedef struct CPU {
  uint32_t r[16];
  uint32_t N, Z, C, V, fN, fZ, fC, fV;
  union { uint32_t u[64]; float f[64]; double d[32]; } s;
} CPU;
extern uint8_t *G; /* guest memory base (guest addr == offset) */
#define L32(a) (*(uint32_t*)(G+(uint32_t)(a)))
#define L16(a) ((uint32_t)*(uint16_t*)(G+(uint32_t)(a)))
#define L8(a)  ((uint32_t)*(uint8_t*)(G+(uint32_t)(a)))
#define LS16(a) ((uint32_t)(int32_t)*(int16_t*)(G+(uint32_t)(a)))
#define LS8(a)  ((uint32_t)(int32_t)*(int8_t*)(G+(uint32_t)(a)))
#define S32(a,v) (*(uint32_t*)(G+(uint32_t)(a))=(uint32_t)(v))
#define S16(a,v) (*(uint16_t*)(G+(uint32_t)(a))=(uint16_t)(v))
#define S8(a,v)  (*(uint8_t*)(G+(uint32_t)(a))=(uint8_t)(v))
#define SU(n) (c->s.u[n])
#define SF(n) (c->s.f[n])
#define DF(n) (c->s.d[n])
static inline uint32_t ror32(uint32_t v,unsigned n){n&=31;return n?(v>>n)|(v<<(32-n)):v;}
static inline uint32_t shl_r(uint32_t v,uint32_t s){s&=255;return s>=32?0:v<<s;}
static inline uint32_t shr_r(uint32_t v,uint32_t s){s&=255;return s>=32?0:v>>s;}
static inline uint32_t sar_r(uint32_t v,uint32_t s){s&=255;return (uint32_t)((int32_t)v>>(s>=32?31:s));}
static inline uint32_t ror_r(uint32_t v,uint32_t s){return ror32(v,s&255);}
static inline uint32_t add_f(CPU*c,uint32_t a,uint32_t b,uint32_t cin,int s){
  uint64_t r=(uint64_t)a+b+cin;uint32_t res=(uint32_t)r;
  if(s){c->N=res>>31;c->Z=(res==0);c->C=(uint32_t)(r>>32);c->V=((~(a^b)&(a^res))>>31)&1;}
  return res;}
static inline void fcmp(CPU*c,double a,double b){
  if(isnan(a)||isnan(b)){c->fN=0;c->fZ=0;c->fC=1;c->fV=1;}
  else if(a==b){c->fN=0;c->fZ=1;c->fC=1;c->fV=0;}
  else if(a<b){c->fN=1;c->fZ=0;c->fC=0;c->fV=0;}
  else{c->fN=0;c->fZ=0;c->fC=1;c->fV=0;}}
static inline uint32_t f2s(double v){if(isnan(v))return 0;if(v>=2147483647.0)return 0x7fffffffu;if(v<=-2147483648.0)return 0x80000000u;return (uint32_t)(int32_t)v;}
static inline uint32_t f2u(double v){if(isnan(v)||v<=0)return 0;if(v>=4294967295.0)return 0xffffffffu;return (uint32_t)v;}
void ind_call(CPU*c,uint32_t target);   /* lookup in functable */
void rt_unsupported(CPU*c,uint32_t addr,const char*why);
