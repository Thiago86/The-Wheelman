/* Mixer de audio proprio (sem OpenAL/bibliotecas externas) + emulacao de OpenAL e AudioQueue/AudioFile.
 * Saida: Windows (waveOut), Linux (ALSA via dlopen), Android (OpenSL ES, em audio_android.c).
 * Musica: arquivos .m4a sao decodificados para PCM 16-bit/44.1 kHz estereo (ffmpeg no PC, MediaCodec no Android)
 * e servidos ao jogo como se fossem PCM linear. */
#include "runtime.h"
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#include <time.h>
#endif

#define RATE 44100
static pthread_mutex_t amu = PTHREAD_MUTEX_INITIALIZER;
static int trace_a(void) { static int t = -1; if (t < 0) t = getenv("DRIVER_TRACE_AUDIO") != 0; return t; }

/* ---------------------------------------------------------------- estado do mixer */
typedef struct { int16_t *pcm; int frames, ch, freq; int used; } ABuf;           /* pcm intercalado, ch=1|2 */
#define MAXB 1024
static ABuf abuf[MAXB];
#define MAXS 128
#define MAXQ 32
typedef struct {
  int used, state;                 /* 0x1011 initial, 0x1012 playing, 0x1013 paused, 0x1014 stopped */
  int q[MAXQ], nq, cur, processed; /* fila de buffers; cur = indice do buffer em execucao */
  double pos;                      /* posicao (frames do buffer atual) */
  float gain, pitch; int loop;
  float px, py, pz; int rel;
} ASrc;
static ASrc asrc[MAXS];
static float lis_gain = 1.0f, lis_pos[3];

/* fila de musica (AudioQueue) */
typedef struct { int16_t *pcm; int frames, done; uint32_t gbuf; double pos; } QEnt;
typedef struct { int used, running; uint32_t cb, user, handle; int rate, ch; float vol; QEnt q[16]; int nq; } AQ;
#define MAXAQ 8
static AQ aqs[MAXAQ];

static int16_t sample(const ABuf *b, int i, int c) {
  if (i < 0 || i >= b->frames) return 0;
  return b->pcm[i * b->ch + (b->ch == 1 ? 0 : c)];
}
/* mistura 'frames' quadros estereo em out (soma saturada) */

void audio_start(void);
/* ---- trilha dos filmes (PCM s16 estereo 44100 inteiro em memoria) ---- */
static int16_t *mv_pcm; static long mv_frames, mv_pos; static volatile int mv_on;
void audio_movie_stop(void) { mv_on = 0; }
void audio_movie_start(const char *pcm_path) {
  audio_start();
  FILE *f = fopen(pcm_path, "rb"); if (!f) return;
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  int16_t *p = (int16_t *)malloc((size_t)n + 4); if (!p) { fclose(f); return; }
  size_t r = fread(p, 1, (size_t)n, f); fclose(f);
  pthread_mutex_lock(&amu); mv_on = 0; free(mv_pcm); mv_pcm = p; mv_frames = (long)(r / 4); mv_pos = 0; mv_on = 1; pthread_mutex_unlock(&amu);
}
void audio_mix(int16_t *out, int frames) {
  static int32_t acc[4096 * 2];
  if (frames > 4096) frames = 4096;
  memset(acc, 0, (size_t)frames * 8);
  pthread_mutex_lock(&amu);
  for (int s = 0; s < MAXS; s++) {
    ASrc *p = &asrc[s]; if (!p->used || p->state != 0x1012) continue;
    for (int f = 0; f < frames; f++) {
      if (p->cur >= p->nq) { p->state = 0x1014; break; }
      ABuf *b = &abuf[p->q[p->cur]];
      if (!b->pcm || b->frames <= 0) { p->cur++; p->processed++; continue; }
      int i0 = (int)p->pos; double fr = p->pos - i0;
      float g = p->gain * lis_gain; int l, r;
      for (int c = 0; c < 2; c++) {
        double v = sample(b, i0, c) * (1 - fr) + sample(b, i0 + 1, c) * fr;
        int o = (int)(v * g); if (c == 0) l = o; else r = o;
      }
      acc[f * 2] += l; acc[f * 2 + 1] += r;
      p->pos += (double)b->freq / RATE * p->pitch;
      if (p->pos >= b->frames) {
        p->pos -= b->frames;
        if (p->loop && p->nq == 1) { /* repete */ }
        else if (p->loop) { p->cur = (p->cur + 1) % p->nq; }
        else { p->cur++; p->processed++; }
      }
    }
  }
  if (mv_on && mv_pcm) for (int f = 0; f < frames; f++) { if (mv_pos >= mv_frames) { mv_on = 0; break; } acc[f * 2] += mv_pcm[mv_pos * 2]; acc[f * 2 + 1] += mv_pcm[mv_pos * 2 + 1]; mv_pos++; }
  for (int a = 0; a < MAXAQ; a++) {
    AQ *q = &aqs[a]; if (!q->used || !q->running) continue;
    for (int f = 0; f < frames; f++) {
      QEnt *e = 0; for (int i = 0; i < q->nq; i++) if (!q->q[i].done) { e = &q->q[i]; break; }
      if (!e) break;
      int i0 = (int)e->pos; double fr = e->pos - i0;
      for (int c = 0; c < 2; c++) {
        int cc = q->ch == 1 ? 0 : c; int n = q->ch;
        double v0 = i0 < e->frames ? e->pcm[i0 * n + cc] : 0, v1 = i0 + 1 < e->frames ? e->pcm[(i0 + 1) * n + cc] : v0;
        acc[f * 2 + c] += (int)((v0 * (1 - fr) + v1 * fr) * q->vol);
      }
      e->pos += (double)q->rate / RATE;
      if (e->pos >= e->frames) e->done = 1;
    }
  }
  pthread_mutex_unlock(&amu);
  for (int i = 0; i < frames * 2; i++) { int v = acc[i]; out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
}

/* ---------------------------------------------------------------- thread de callbacks do AudioQueue */
static pthread_cond_t acv = PTHREAD_COND_INITIALIZER;
static pthread_t cbthr; static int cb_started;
static void *cb_main(void *arg) {
  (void)arg;
  extern void rt_set_thread_stack(uint32_t);
  uint32_t ss = 0x80000, stk = gmalloc(ss); rt_set_thread_stack(stk + ss - 0x40);
  for (;;) {
    uint32_t cbfn = 0, user = 0, h = 0, gb = 0;
    pthread_mutex_lock(&amu);
    for (;;) {
      for (int a = 0; a < MAXAQ && !cbfn; a++) {
        AQ *q = &aqs[a]; if (!q->used) continue;
        for (int i = 0; i < q->nq; i++) if (q->q[i].done) {
          cbfn = q->cb; user = q->user; h = q->handle; gb = q->q[i].gbuf;
          free(q->q[i].pcm); memmove(&q->q[i], &q->q[i + 1], (size_t)(q->nq - i - 1) * sizeof(QEnt)); q->nq--; break;
        }
      }
      if (cbfn) break;
      struct timespec ts;
#ifdef _WIN32
      pthread_mutex_unlock(&amu); Sleep(5); pthread_mutex_lock(&amu); (void)ts;
#else
      clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 8000000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
      pthread_cond_timedwait(&acv, &amu, &ts);
#endif
    }
    pthread_mutex_unlock(&amu);
    if (cbfn) guest_call_args(cbfn, user, h, gb, 0);
  }
  return 0;
}

/* ---------------------------------------------------------------- saida (backend) */
static int started;
#ifdef _WIN32
#define NWB 4
#define WBF 1024
static void *out_main(void *arg) {
  (void)arg;
  HWAVEOUT ho; WAVEFORMATEX wf; memset(&wf, 0, sizeof wf);
  wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = RATE; wf.wBitsPerSample = 16;
  wf.nBlockAlign = 4; wf.nAvgBytesPerSec = RATE * 4;
  MMRESULT mr = waveOutOpen(&ho, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL);
  fprintf(stderr, "[audio] waveOutOpen -> %u (%u dispositivos)\n", (unsigned)mr, (unsigned)waveOutGetNumDevs());
  if (mr != MMSYSERR_NOERROR) return 0;
  static int16_t buf[NWB][WBF * 2]; WAVEHDR hdr[NWB]; memset(hdr, 0, sizeof hdr);
  for (int i = 0; i < NWB; i++) { hdr[i].lpData = (LPSTR)buf[i]; hdr[i].dwBufferLength = WBF * 4; audio_mix(buf[i], WBF); waveOutPrepareHeader(ho, &hdr[i], sizeof hdr[i]); waveOutWrite(ho, &hdr[i], sizeof hdr[i]); }
  for (;;) {
    for (int i = 0; i < NWB; i++) if (hdr[i].dwFlags & WHDR_DONE) { audio_mix(buf[i], WBF);
      { static unsigned n, pk; for (int j = 0; j < WBF * 2; j++) { unsigned v = buf[i][j] < 0 ? -buf[i][j] : buf[i][j]; if (v > pk) pk = v; }
        if (++n % 86 == 0) { if (trace_a()) fprintf(stderr, "[audio] pico recente=%u\n", pk); pk = 0; } } hdr[i].dwFlags &= ~WHDR_DONE; waveOutWrite(ho, &hdr[i], sizeof hdr[i]); }
    Sleep(4);
  }
  return 0;
}
#elif defined(RT_ANDROID)
extern int audio_android_start(void (*mix)(int16_t *, int));
static void *out_main(void *arg) { (void)arg; audio_android_start(audio_mix); return 0; }
#else
typedef int (*snd_open_t)(void **, const char *, int, int);
typedef int (*snd_params_t)(void *, int, int, unsigned, unsigned, int, unsigned);
typedef long (*snd_writei_t)(void *, const void *, unsigned long);
typedef int (*snd_recover_t)(void *, int, int);
static void *out_main(void *arg) {
  (void)arg;
  void *lib = dlopen("libasound.so.2", RTLD_NOW);
  const char *dump = getenv("DRIVER_AUDIO_DUMP"); FILE *df = dump ? fopen(dump, "wb") : 0;
  void *pcm = 0; snd_writei_t wr = 0; snd_recover_t rec = 0;
  if (lib && !df) {
    snd_open_t op = (snd_open_t)dlsym(lib, "snd_pcm_open"); snd_params_t sp = (snd_params_t)dlsym(lib, "snd_pcm_set_params");
    wr = (snd_writei_t)dlsym(lib, "snd_pcm_writei"); rec = (snd_recover_t)dlsym(lib, "snd_pcm_recover");
    if (!(op && sp && wr && op(&pcm, "default", 0, 0) == 0 && sp(pcm, 2 /*S16_LE*/, 3 /*RW_INTERLEAVED*/, 2, RATE, 1, 100000) == 0)) { pcm = 0; fprintf(stderr, "[audio] ALSA indisponivel; audio mudo\n"); }
  }
  static int16_t buf[1024 * 2];
  if (df) { /* cabecalho WAV provisorio (tamanho corrigido ao fechar nao e possivel; players toleram) */
    uint32_t h[11] = {0x46464952, 0x7fffffff, 0x45564157, 0x20746d66, 16, 0x00020001, RATE, RATE * 4, 0x00100004, 0x61746164, 0x7fffffff};
    fwrite(h, 4, 11, df);
  }
  for (;;) {
    audio_mix(buf, 1024);
    if (df) { fwrite(buf, 4, 1024, df); fflush(df); }
    if (pcm) { long r = wr(pcm, buf, 1024); if (r < 0 && rec) rec(pcm, (int)r, 1); }
    else { struct timespec ts = {0, 1024 * 1000000000L / RATE}; nanosleep(&ts, 0); }
  }
  return 0;
}
#endif
void audio_start(void) {
  if (started) return; started = 1;
  if (getenv("DRIVER_NOAUDIO")) { fprintf(stderr, "[audio] DESLIGADO (DRIVER_NOAUDIO)\n"); return; }
  pthread_t t; pthread_create(&t, 0, out_main, 0);
  { pthread_attr_t pa; pthread_attr_init(&pa); pthread_attr_setstacksize(&pa, (size_t)8 << 20); pthread_create(&cbthr, &pa, cb_main, 0); } cb_started = 1;
#ifdef RT_ANDROID
  { extern void audio_prewarm(void); audio_prewarm(); }
#endif
}

/* ---------------------------------------------------------------- OpenAL emulado */
static float AF(CPU *c, int i) { float f; uint32_t u = ARG(i); memcpy(&f, &u, 4); return f; }
SHIM(_alcOpenDevice) { audio_start(); RET(0xA1C0); }
SHIM(_alcCloseDevice) { RET(1); }
SHIM(_alcCreateContext) { RET(0xA1C1); }
SHIM(_alcDestroyContext) { }
SHIM(_alcMakeContextCurrent) { RET(1); }
SHIM(_alcProcessContext) { }
SHIM(_alcSuspendContext) { }
SHIM(_alcGetContextsDevice) { RET(0xA1C0); }
SHIM(_alBufferDataStaticProc);
SHIM(_alcGetProcAddress) { const char *n = GSTR(ARG(1)); if (trace_a()) fprintf(stderr, "[audio] alcGetProcAddress(%s)\n", n); if (!strcmp(n, "alBufferDataStatic")) RET(ld_register_func(S__alBufferDataStaticProc)); else RET(0); }
SHIM(_alGetError) { RET(0); }
SHIM(_alDistanceModel) { }
SHIM(_alDopplerFactor) { }
SHIM(_alSpeedOfSound) { }
SHIM(_alListenerf) { if (ARG(0) == 0x100A) lis_gain = AF(c, 1); }
SHIM(_alListener3f) { if (ARG(0) == 0x1004) { lis_pos[0] = AF(c, 1); lis_pos[1] = AF(c, 2); lis_pos[2] = AF(c, 3); } }
SHIM(_alListenerfv) { }
SHIM(_alGenSources) {
  audio_start(); pthread_mutex_lock(&amu);
  for (uint32_t i = 0; i < ARG(0); i++) {
    int k; for (k = 1; k < MAXS && asrc[k].used; k++) ;
    if (k == MAXS) { S32(ARG(1) + 4 * i, 0); continue; }
    memset(&asrc[k], 0, sizeof(ASrc)); asrc[k].used = 1; asrc[k].state = 0x1011; asrc[k].gain = 1; asrc[k].pitch = 1;
    S32(ARG(1) + 4 * i, (uint32_t)k);
  }
  pthread_mutex_unlock(&amu);
}
SHIM(_alGenBuffers) {
  pthread_mutex_lock(&amu);
  for (uint32_t i = 0; i < ARG(0); i++) {
    int k; for (k = 1; k < MAXB && abuf[k].used; k++) ;
    if (k == MAXB) { S32(ARG(1) + 4 * i, 0); continue; }
    memset(&abuf[k], 0, sizeof(ABuf)); abuf[k].used = 1; S32(ARG(1) + 4 * i, (uint32_t)k);
  }
  pthread_mutex_unlock(&amu);
}
SHIM(_alDeleteSources) {
  pthread_mutex_lock(&amu);
  for (uint32_t i = 0; i < ARG(0); i++) { uint32_t k = L32(ARG(1) + 4 * i); if (k && k < MAXS) asrc[k].used = 0; }
  pthread_mutex_unlock(&amu);
}
SHIM(_alDeleteBuffers) {
  pthread_mutex_lock(&amu);
  for (uint32_t i = 0; i < ARG(0); i++) { uint32_t k = L32(ARG(1) + 4 * i); if (k && k < MAXB) { free(abuf[k].pcm); memset(&abuf[k], 0, sizeof(ABuf)); } }
  pthread_mutex_unlock(&amu);
}
static ASrc *S_(uint32_t id) { return id && id < MAXS && asrc[id].used ? &asrc[id] : 0; }
SHIM(_alSourcef) {
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0));
  if (s) { if (ARG(1) == 0x100A) s->gain = AF(c, 2); else if (ARG(1) == 0x1003) s->pitch = AF(c, 2) > 0 ? AF(c, 2) : 1; }
  pthread_mutex_unlock(&amu);
}
SHIM(_alSource3f) {
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0));
  if (s && ARG(1) == 0x1004) { s->px = AF(c, 2); s->py = AF(c, 3); s->pz = AF(c, 4); }
  pthread_mutex_unlock(&amu);
}
SHIM(_alSourcei) {
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0));
  if (s) {
    if (ARG(1) == 0x1009) { s->nq = ARG(2) ? 1 : 0; s->q[0] = (int)ARG(2); s->cur = 0; s->pos = 0; s->processed = 0; }  /* AL_BUFFER */
    else if (ARG(1) == 0x1007) s->loop = (int)ARG(2);                                                              /* AL_LOOPING */
    else if (ARG(1) == 0x202) s->rel = (int)ARG(2);                                                                /* AL_SOURCE_RELATIVE */
  }
  pthread_mutex_unlock(&amu);
}
SHIM(_alSourcePlay) { if (trace_a()) fprintf(stderr, "[audio] alSourcePlay %u\n", ARG(0));
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0));
  if (s) { if (s->state == 0x1014 || s->state == 0x1011) { if (s->state == 0x1014 && s->cur >= s->nq && s->nq == 1) { s->cur = 0; s->pos = 0; s->processed = 0; } } s->state = 0x1012; }
  pthread_mutex_unlock(&amu);
}
SHIM(_alSourcePause) { pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0)); if (s && s->state == 0x1012) s->state = 0x1013; pthread_mutex_unlock(&amu); }
SHIM(_alSourceStop) { pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0)); if (s) { s->state = 0x1014; s->cur = 0; s->pos = 0; s->processed = s->nq; } pthread_mutex_unlock(&amu); }
SHIM(_alSourceQueueBuffers) {
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0));
  if (s) for (uint32_t i = 0; i < ARG(1) && s->nq < MAXQ; i++) s->q[s->nq++] = (int)L32(ARG(2) + 4 * i);
  pthread_mutex_unlock(&amu);
}
SHIM(_alSourceUnqueueBuffers) {
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0));
  if (s) for (uint32_t i = 0; i < ARG(1) && s->nq > 0; i++) {
    S32(ARG(2) + 4 * i, (uint32_t)s->q[0]); memmove(&s->q[0], &s->q[1], (size_t)(s->nq - 1) * sizeof(int)); s->nq--;
    if (s->cur > 0) s->cur--; if (s->processed > 0) s->processed--;
  }
  pthread_mutex_unlock(&amu);
}
SHIM(_alGetSourcei) {
  pthread_mutex_lock(&amu); ASrc *s = S_(ARG(0)); uint32_t v = 0;
  if (s) switch (ARG(1)) {
    case 0x1010: v = (uint32_t)s->state; break;      /* AL_SOURCE_STATE */
    case 0x1015: v = (uint32_t)s->nq; break;         /* AL_BUFFERS_QUEUED */
    case 0x1016: v = (uint32_t)s->processed; break;  /* AL_BUFFERS_PROCESSED */
    case 0x1009: v = s->nq ? (uint32_t)s->q[s->cur < s->nq ? s->cur : 0] : 0; break;
    case 0x1007: v = (uint32_t)s->loop; break;
    default: break;
  }
  pthread_mutex_unlock(&amu); S32(ARG(2), v);
}
/* alBufferDataStatic(buffer, format, data, size, freq) */
SHIM(_alBufferDataStaticProc) {
  uint32_t id = ARG(0), fmt = ARG(1), data = ARG(2), size = ARG(3), freq = ARG(4);
  int ch = (fmt == 0x1100 || fmt == 0x1101) ? 1 : 2, bits = (fmt == 0x1101 || fmt == 0x1103) ? 16 : 8;
  if (!id || id >= MAXB) return;
  int frames = (int)(size / (uint32_t)(ch * (bits / 8)));
  int16_t *p = (int16_t *)malloc((size_t)frames * ch * 2 + 4);
  if (bits == 16) memcpy(p, GP(data), (size_t)frames * ch * 2);
  else { const uint8_t *s8 = (const uint8_t *)GP(data); for (int i = 0; i < frames * ch; i++) p[i] = (int16_t)((s8[i] - 128) << 8); }
  pthread_mutex_lock(&amu); free(abuf[id].pcm); abuf[id].pcm = p; abuf[id].frames = frames; abuf[id].ch = ch; abuf[id].freq = (int)freq; abuf[id].used = 1;
  pthread_mutex_unlock(&amu);
  if (trace_a()) fprintf(stderr, "[audio] buffer %u fmt=%x frames=%d freq=%u\n", id, fmt, frames, freq);
}
SHIM(_alGetProcAddress) {
  const char *n = GSTR(ARG(0)); if (trace_a()) fprintf(stderr, "[audio] alGetProcAddress(%s)\n", n);
  if (!strcmp(n, "alBufferDataStatic")) RET(ld_register_func(S__alBufferDataStaticProc)); else RET(0);
}

/* ---------------------------------------------------------------- AudioSession / AudioQueue / AudioFile */
SHIM(_AudioSessionInitialize) { RET(0); }
SHIM(_AudioSessionSetActive) { RET(0); }
SHIM(_AudioSessionSetProperty) { RET(0); }
SHIM(_AudioSessionGetProperty) { if (ARG(2)) S32(ARG(2), 0); RET(0); }
static AQ *AQ_(uint32_t h) { return h >= 1 && h <= MAXAQ && aqs[h - 1].used ? &aqs[h - 1] : 0; }
SHIM(_AudioQueueNewOutput) { /* fmt*, cb, user, runloop, mode, flags, outAQ(stack0) */
  audio_start(); uint32_t fmt = ARG(0), out = ARG(6); int k;
  pthread_mutex_lock(&amu);
  for (k = 0; k < MAXAQ && aqs[k].used; k++) ;
  if (k == MAXAQ) { pthread_mutex_unlock(&amu); RET(-1); return; }
  memset(&aqs[k], 0, sizeof(AQ)); AQ *q = &aqs[k]; q->used = 1; q->cb = ARG(1); q->user = ARG(2); q->handle = (uint32_t)(k + 1); q->vol = 1;
  double sr; memcpy(&sr, G + fmt, 8); q->rate = sr > 1 ? (int)sr : RATE; q->ch = (int)L32(fmt + 28); if (q->ch < 1 || q->ch > 2) q->ch = 2;
  pthread_mutex_unlock(&amu);
  if (trace_a()) fprintf(stderr, "[audio] AudioQueueNewOutput rate=%d ch=%d fmtid=%x\n", q->rate, q->ch, L32(fmt + 8));
  if (out) S32(out, q->handle); RET(0);
}
SHIM(_AudioQueueAllocateBuffer) { /* aq, size, outBuf */
  uint32_t sz = ARG(1), out = ARG(2);
  uint32_t b = gmalloc(32), d = gmalloc(sz ? sz : 16);
  S32(b, sz); S32(b + 4, d); S32(b + 8, 0); S32(b + 12, 0);
  if (out) S32(out, b); RET(0);
}
SHIM(_AudioQueueFreeBuffer) { RET(0); }
SHIM(_AudioQueueEnqueueBuffer) { /* aq, buf, nDescs, descs */
  if (trace_a()) fprintf(stderr, "[audio] Enqueue bytes=%u\n", L32(ARG(1) + 8));
  pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0)); uint32_t b = ARG(1);
  if (q && q->nq < 16) {
    uint32_t bytes = L32(b + 8), data = L32(b + 4); int fsz = 2 * q->ch;
    QEnt *e = &q->q[q->nq++]; e->frames = (int)(bytes / (uint32_t)fsz); e->pcm = (int16_t *)malloc(bytes + 4); memcpy(e->pcm, GP(data), bytes);
    e->done = 0; e->gbuf = b; e->pos = 0;
    if (e->frames <= 0) e->done = 1;
  }
  pthread_mutex_unlock(&amu); RET(0);
}
SHIM(_AudioQueuePrime) { RET(0); }
SHIM(_AudioQueueStart) { if (trace_a()) fprintf(stderr, "[audio] AudioQueueStart\n"); pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0)); if (q) q->running = 1; pthread_mutex_unlock(&amu); RET(0); }
SHIM(_AudioQueueStop) {
  pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0));
  if (q) { q->running = 0; for (int i = 0; i < q->nq; i++) q->q[i].done = 1; pthread_cond_signal(&acv); }
  pthread_mutex_unlock(&amu); RET(0);
}
SHIM(_AudioQueueDispose) {
  pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0));
  if (q) { for (int i = 0; i < q->nq; i++) free(q->q[i].pcm); q->nq = 0; q->used = 0; }
  pthread_mutex_unlock(&amu); RET(0);
}
SHIM(_AudioQueueSetParameter) { pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0)); if (q && ARG(1) == 1) q->vol = AF(c, 2); pthread_mutex_unlock(&amu); RET(0); }
SHIM(_AudioQueueSetProperty) { RET(0); }
SHIM(_AudioQueueGetProperty) { /* aq, propID, outData, &size */
  pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0)); uint32_t id = ARG(1);
  uint32_t v = (id == 0x6171726e /* 'aqrn' IsRunning */ && q) ? (uint32_t)(q->running && q->nq > 0) : 0;
  pthread_mutex_unlock(&amu);
  if (trace_a()) fprintf(stderr, "[audio] AudioQueueGetProperty %c%c%c%c -> %u\n", id >> 24, id >> 16, id >> 8, id, v);
  if (ARG(2)) S32(ARG(2), v);
  if (ARG(3) && L32(ARG(3)) == 0) S32(ARG(3), 4);
  RET(0);
}
SHIM(_AudioQueuePause) { pthread_mutex_lock(&amu); AQ *q = AQ_(ARG(0)); if (q) q->running = 0; pthread_mutex_unlock(&amu); RET(0); }
SHIM(_AudioQueueAddPropertyListener) { RET(0); }

/* arquivos de musica: o .m4a e decodificado para PCM bruto (cache) e servido como PCM linear */
typedef struct { int used; FILE *f; long frames; } AFile;
static AFile afile[16];
static pthread_mutex_t dmu = PTHREAD_MUTEX_INITIALIZER;   /* protege a tabela de decodificacoes em andamento */
static pthread_cond_t dcv = PTHREAD_COND_INITIALIZER;
static char dbusy[8][512];                                   /* arquivos sendo decodificados agora (cada um por uma thread so) */
volatile int rt_dec_want;          /* pedidos de decodificacao do jogo em andamento (o pre-aquecimento cede a vez) */
__thread int rt_dec_bg, rt_dec_aborted;
static pthread_mutex_t codec_mu = PTHREAD_MUTEX_INITIALIZER;   /* um codec de audio por vez: varios ao mesmo tempo travam o MediaCodec em alguns aparelhos */
static int decode_music_impl(const char *src, char *pcm_out, size_t cap);
static int decode_music(const char *src, char *pcm_out, size_t cap) {
  int bg = rt_dec_bg; if (!bg) __sync_fetch_and_add(&rt_dec_want, 1);
  int r = decode_music_impl(src, pcm_out, cap);
  if (!bg) __sync_fetch_and_sub(&rt_dec_want, 1);
  return r;
}
static int decode_music_impl(const char *src, char *pcm_out, size_t cap) {
  /* destino: <dir>/../Documents/audio_cache/<nome>.pcm */
  const char *base = strrchr(src, '/'); base = base ? base + 1 : src;
  char name[256]; snprintf(name, sizeof name, "%s", base); char *dot = strrchr(name, '.'); if (dot) *dot = 0;
  snprintf(pcm_out, cap, "../Documents/audio_cache/%s.pcm", name);
  /* arquivos DIFERENTES decodificam em paralelo (o jogo nunca espera o pre-aquecimento de outra faixa);
     o MESMO arquivo e decodificado por uma thread so, as outras esperam o resultado */
  pthread_mutex_lock(&dmu);
  for (int again = 1; again;) {
    again = 0;
    for (int i = 0; i < 8; i++) if (!strcmp(dbusy[i], pcm_out)) { pthread_cond_wait(&dcv, &dmu); again = 1; break; }
  }
  FILE *t = fopen(pcm_out, "rb");
  if (t) { fseek(t, 0, SEEK_END); long sz = ftell(t); fclose(t); if (sz > 4096) { pthread_mutex_unlock(&dmu); return 1; } remove(pcm_out); }   /* cache vazio/parcial: decodifica de novo */
  int slot = -1; for (int i = 0; i < 8; i++) if (!dbusy[i][0]) { slot = i; break; }
  if (slot >= 0) snprintf(dbusy[slot], sizeof dbusy[slot], "%s", pcm_out);
  pthread_mutex_unlock(&dmu);
  extern int audio_decode_file(const char *src, const char *dst_pcm);
  char tmp[560]; snprintf(tmp, sizeof tmp, "%s.tmp", pcm_out);   /* grava num temporario e renomeia: ninguem le arquivo pela metade */
  if (rt_dec_bg) while (rt_dec_want > 0) usleep(20000);      /* o jogo tem prioridade */
  pthread_mutex_lock(&codec_mu);
  rt_dec_aborted = 0;
  int r = audio_decode_file(src, tmp);
  pthread_mutex_unlock(&codec_mu);
  if (r) rename(tmp, pcm_out); else remove(tmp);
  pthread_mutex_lock(&dmu); if (slot >= 0) dbusy[slot][0] = 0; pthread_cond_broadcast(&dcv); pthread_mutex_unlock(&dmu);
  return r;
}
#ifdef RT_ANDROID
/* decodifica as musicas do radio em segundo plano logo no inicio: assim a troca de faixa nao trava esperando a decodificacao */
#include <dirent.h>
#include <sys/resource.h>
static void *prewarm_main(void *a) {
  (void)a; setpriority(PRIO_PROCESS, 0, 10); rt_dec_bg = 1;
  const char *dirs[] = {"audio/radio"};
  for (unsigned d = 0; d < sizeof dirs / sizeof *dirs; d++) {
    DIR *dp = opendir(dirs[d]); if (!dp) { fprintf(stderr, "[audio] pre-aquecimento: pasta %s nao encontrada\n", dirs[d]); continue; }
    char names[64][128]; int n = 0; struct dirent *e;
    while ((e = readdir(dp)) && n < 64) { size_t l = strlen(e->d_name); if (l > 4 && !strcmp(e->d_name + l - 4, ".m4a") && l < 100) snprintf(names[n++], sizeof names[0], "%s", e->d_name); }
    closedir(dp);
    for (int i = 0; i < n; i++) { char src[256], pcm[512]; snprintf(src, sizeof src, "%s/%s", dirs[d], names[i]);
      for (int tries = 0; tries < 200; tries++) { rt_dec_aborted = 0; decode_music(src, pcm, sizeof pcm); if (!rt_dec_aborted) break; usleep(100000); } }
  }
  fprintf(stderr, "[audio] pre-aquecimento das musicas concluido\n");
  return 0;
}

/* ---- preparo do audio ANTES do jogo (Android): converte todas as musicas/videos de uma vez, com barra de progresso.
   Evita o jogo ficar parado esperando uma faixa e (em alguns aparelhos) fechar logo depois. ---- */
volatile int rt_prep_done, rt_prep_total, rt_prep_finished;
static int prep_list(char names[][256], int max) {
  const char *dirs[] = {"audio/radio", "videos"}; const char *exts[] = {".m4a", ".m4v"}; int n = 0;
  for (int d = 0; d < 2; d++) {
    DIR *dp = opendir(dirs[d]); if (!dp) continue; struct dirent *e;
    while ((e = readdir(dp)) && n < max) { size_t l = strlen(e->d_name); if (l > 4 && l < 120 && !strcmp(e->d_name + l - 4, exts[d])) snprintf(names[n++], 256, "%s/%s", dirs[d], e->d_name); }
    closedir(dp);
  }
  return n;
}
static int prep_cached(const char *src) {
  const char *base = strrchr(src, '/'); base = base ? base + 1 : src;
  char name[256], pcm[512]; snprintf(name, sizeof name, "%s", base); char *dot = strrchr(name, '.'); if (dot) *dot = 0;
  snprintf(pcm, sizeof pcm, "../Documents/audio_cache/%s.pcm", name);
  struct stat st; return stat(pcm, &st) == 0 && st.st_size > 4096;
}
int audio_prep_count_missing(void) {
  mkdir("../Documents", 0777); mkdir("../Documents/audio_cache", 0777);
  static char names[64][256]; int n = prep_list(names, 64), miss = 0;
  for (int i = 0; i < n; i++) if (!prep_cached(names[i])) miss++;
  rt_prep_total = miss; rt_prep_done = 0; rt_prep_finished = 0;
  return miss;
}
static void *prep_main(void *a) {
  (void)a; static char names[64][256]; int n = prep_list(names, 64);
  for (int i = 0; i < n; i++) {
    if (prep_cached(names[i])) continue;
    char pcm[512]; for (int t = 0; t < 3; t++) { rt_dec_aborted = 0; if (decode_music(names[i], pcm, sizeof pcm)) break; }
    rt_prep_done++;
  }
  fprintf(stderr, "[audio] preparo do audio concluido (%d arquivos)\n", rt_prep_done);
  rt_prep_finished = 1; return 0;
}
void audio_prep_start(void) { pthread_t t; if (pthread_create(&t, 0, prep_main, 0) == 0) pthread_detach(t); else rt_prep_finished = 1; }
void audio_prewarm(void) { pthread_t t; if (pthread_create(&t, 0, prewarm_main, 0) == 0) pthread_detach(t); }
#endif
SHIM(_AudioFileOpenURL) { /* url, perm, hint, outFile */
  const char *path = GSTR(L32(ARG(0) + 4)); char pcm[512];
  if (trace_a()) fprintf(stderr, "[audio] AudioFileOpenURL(%s)\n", path);
  if (!decode_music(path, pcm, sizeof pcm)) { RET((uint32_t)-43); return; }
  int k; for (k = 1; k < 16 && afile[k].used; k++) ;
  if (k == 16) { RET((uint32_t)-1); return; }
  FILE *f = fopen(pcm, "rb"); if (!f) { RET((uint32_t)-43); return; }
  fseek(f, 0, SEEK_END); afile[k].frames = ftell(f) / 4; fseek(f, 0, SEEK_SET); afile[k].f = f; afile[k].used = 1;
  fprintf(stderr, "[audio] musica pronta: %s (%ld quadros = %.1f s)\n", pcm, afile[k].frames, afile[k].frames / 44100.0);
  S32(ARG(3), (uint32_t)k); RET(0);
}
SHIM(_AudioFileClose) { uint32_t k = ARG(0); if (k && k < 16 && afile[k].used) { fclose(afile[k].f); afile[k].used = 0; } RET(0); }
static uint32_t fourcc(uint32_t v) { return v; }
SHIM(_AudioFileGetProperty) { /* file, propID, &size, outData */
  uint32_t k = ARG(0), id = fourcc(ARG(1)), psz = ARG(2), out = ARG(3);
  if (trace_a()) fprintf(stderr, "[audio] AudioFileGetProperty id=%c%c%c%c size=%u\n", id >> 24, id >> 16, id >> 8, id, psz ? L32(psz) : 0);
  if (!(k && k < 16 && afile[k].used)) { RET((uint32_t)-1); return; }
  if (id == 0x64666d74) { /* 'dfmt' AudioStreamBasicDescription (40 bytes) */
    double sr = RATE; memcpy(G + out, &sr, 8); S32(out + 8, 0x6c70636d /* 'lpcm' */); S32(out + 12, 0xC /* signed, packed */);
    S32(out + 16, 4); S32(out + 20, 1); S32(out + 24, 4); S32(out + 28, 2); S32(out + 32, 16); S32(out + 36, 0); S32(psz, 40); RET(0); return;
  }
  if (id == 0x70636e74 /* 'pcnt' */ || id == 0x62636e74 /* 'bcnt' */) {
    uint64_t v = id == 0x70636e74 ? (uint64_t)afile[k].frames : (uint64_t)afile[k].frames * 4; memcpy(G + out, &v, 8); S32(psz, 8); RET(0); return;
  }
  if (id == 0x636d6170 /* 'cmap' AudioChannelLayout: estereo */) { S32(out, 0x650002); S32(out + 4, 0); S32(out + 8, 0); S32(psz, 12); RET(0); return; }
  if (id == 0x706b7562 /* 'pkub' */ || id == 0x6d617870 /* 'maxp' */) { S32(out, 4); S32(psz, 4); RET(0); return; }
  if (id == 0x6272 /* 'br' */ || id == 0x62726174 /* 'brat' */) { S32(out, 1411200); S32(psz, 4); RET(0); return; }
  if (id == 0x64757261 /* 'dura' */) { double d = (double)afile[k].frames / RATE; memcpy(G + out, &d, 8); S32(psz, 8); RET(0); return; }
  RET((uint32_t)-1);
}
SHIM(_AudioFileGetPropertyInfo) { /* file, propID, &size, &writable */
  uint32_t id = ARG(1);
  if (ARG(2)) S32(ARG(2), id == 0x636d6170 ? 12 : id == 0x64666d74 ? 40 : id == 0x70636e74 || id == 0x62636e74 || id == 0x64757261 ? 8 : 4);
  if (ARG(3)) S32(ARG(3), 0);
  RET(id == 0x6d676963 /* 'mgic' */ ? (uint32_t)-1 : 0);
}
SHIM(_AudioFileReadPackets) { /* file, useCache, &numBytes, descs, startLo, startHi, &numPackets, buffer */
  if (trace_a()) fprintf(stderr, "[audio] ReadPackets start=%u n=%u bytes=%u\n", ARG(4), L32(ARG(6)), L32(ARG(2)));
  uint32_t k = ARG(0), pb = ARG(2), descs = ARG(3), pn = ARG(6), buf = ARG(7);
  uint64_t start = ((uint64_t)ARG(5) << 32) | ARG(4);
  if (!(k && k < 16 && afile[k].used)) { RET((uint32_t)-1); return; }
  uint32_t want = L32(pn); if (want > 65536) want = 65536;   /* ioNumBytes de entrada e lixo no jogo: vale so a contagem de pacotes */
  long avail = afile[k].frames - (long)start; if (avail < 0) avail = 0; if ((long)want > avail) want = (uint32_t)avail;
  fseek(afile[k].f, (long)start * 4, SEEK_SET);
  size_t r = fread(GP(buf), 4, want, afile[k].f);
  if (descs) for (size_t i = 0; i < r; i++) { uint64_t off = (uint64_t)i * 4; memcpy(G + descs + 16 * i, &off, 8); S32(descs + 16 * i + 8, 0); S32(descs + 16 * i + 12, 4); }
  S32(pb, (uint32_t)(r * 4)); S32(pn, (uint32_t)r); RET(0);
}

/* ---------------------------------------------------------------- decodificacao de musica (PC) */
#ifndef RT_ANDROID
static void mkdirs(const char *dir) {   /* cria cada nivel do caminho (sem usar o cmd) */
  char t[600]; snprintf(t, sizeof t, "%s", dir);
  for (char *p = t + 1; ; p++) {
    if (*p == '/' || *p == '\\' || !*p) { char c = *p; *p = 0;
#ifdef _WIN32
      _mkdir(t);
#else
      mkdir(t, 0755);
#endif
      if (!c) break; *p = c; }
  }
}
int audio_decode_file(const char *src, const char *dst) {
  char dir[512]; snprintf(dir, sizeof dir, "%s", dst); char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; mkdirs(dir); }
  char cmd[1400];
#ifdef _WIN32
  snprintf(cmd, sizeof cmd, "\"\"%s\" -nostdin -loglevel error -y -i \"%s\" -f s16le -acodec pcm_s16le -ar 44100 -ac 2 \"%s.tmp\"\"", getenv("DRIVER_FFMPEG") ? getenv("DRIVER_FFMPEG") : "ffmpeg", src, dst);
#else
  snprintf(cmd, sizeof cmd, "ffmpeg -nostdin -loglevel error -y -i '%s' -f s16le -acodec pcm_s16le -ar 44100 -ac 2 '%s.tmp'", src, dst);
#endif
  int rc = system(cmd);
  if (rc != 0) { fprintf(stderr, "[audio] ffmpeg falhou (codigo %d) para %s\n[audio] comando: %s\n", rc, src, cmd); return 0; }
  char tmp[600]; snprintf(tmp, sizeof tmp, "%s.tmp", dst); remove(dst); return rename(tmp, dst) == 0;
}
#endif
