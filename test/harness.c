#include "armrt.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
uint8_t *G;
volatile uint32_t rt_cur, rt_ri;
uint32_t rt_ring[1024];
void FUNC(CPU*);
void ind_call(CPU*c,uint32_t t){fprintf(stderr,"ind_call %x\n",t);exit(2);}
void rt_unsupported(CPU*c,uint32_t a,const char*w){fprintf(stderr,"unsupported %x %s\n",a,w);exit(3);}
static uint32_t ref_adler(uint32_t a,const uint8_t*p,size_t n){uint32_t s1=a&0xffff,s2=a>>16;for(size_t i=0;i<n;i++){s1=(s1+p[i])%65521;s2=(s2+s1)%65521;}return (s2<<16)|s1;}
int main(int argc,char**argv){
#ifdef _WIN32
  /* reserva 4 GB e confirma (commit) so as faixas que o teste usa */
  G=(uint8_t*)VirtualAlloc(NULL,1ull<<32,MEM_RESERVE,PAGE_READWRITE);
  if(!G||!VirtualAlloc(G,0x1000000,MEM_COMMIT,PAGE_READWRITE)||
     !VirtualAlloc(G+0x10000000,0x100000,MEM_COMMIT,PAGE_READWRITE)||
     !VirtualAlloc(G+0x7ff00000,0x100000,MEM_COMMIT,PAGE_READWRITE)){fprintf(stderr,"VirtualAlloc falhou\n");return 4;}
#else
  G=mmap(NULL,1ull<<32,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE,-1,0);
#endif
  /* usage: h <binary> <fileoff filesize vmaddr>... (Mach-O segments) */
  FILE*f=fopen(argv[1],"rb"); if(!f){perror("open");return 4;}
  for(int i=2;i+2<argc;i+=3){unsigned long off=strtoul(argv[i],0,0),sz=strtoul(argv[i+1],0,0),va=strtoul(argv[i+2],0,0);
    fseek(f,off,SEEK_SET); if(fread(G+va,1,sz,f)!=sz){fprintf(stderr,"short read\n");return 4;}}
  fclose(f);
  srand(1);int bad=0;
  for(int t=0;t<2000;t++){
    int n=rand()%5000; uint32_t buf=0x10000000; for(int i=0;i<n;i++)G[buf+i]=rand();
    uint32_t init=(t%3==0)?1:(uint32_t)rand();
    CPU c;memset(&c,0,sizeof c);c.r[0]=init;c.r[1]=buf;c.r[2]=n;c.r[13]=0x7fff0000;c.r[14]=0xdead0000;
    FUNC(&c);
    uint32_t want=ref_adler(init,G+buf,n);
    if(c.r[0]!=want){if(bad++<5)printf("MISMATCH n=%d init=%08x got=%08x want=%08x\n",n,init,c.r[0],want);}
  }
  printf("done, mismatches=%d/2000\n",bad);return bad!=0;}
