/* Reproducao dos filmes de abertura/cutscenes (.m4v, H.264+AAC) para o MPMoviePlayerController emulado.
   Video: PC = ffmpeg (pipe de RGBA), Android = AMediaCodec. Audio: decodificado para PCM e tocado pelo mixer (audio.c).
   Os quadros sao desenhados pelo backend GL (shims_gl.c) sobre a janela, em video_frame(). */
#include "runtime.h"
#include <pthread.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#include <unistd.h>
#endif
#ifdef RT_ANDROID
#include <fcntl.h>
#include <sys/stat.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#endif

extern int audio_decode_file(const char *src, const char *dst);
extern void audio_movie_start(const char *pcm_path);
extern void audio_movie_stop(void);

#define VMAXW 1920
#define VMAXH 1088
static pthread_mutex_t vmu = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *vbuf; static int vw, vh; static volatile unsigned vserial;
static volatile int v_playing, v_done, v_stop; static pthread_t vthr; static int vthr_valid;
static char vpath[1024]; static double vt0;

static double now_s(void) {
#ifdef _WIN32
  return GetTickCount64() / 1000.0;
#else
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9;
#endif
}
static void msleep(int ms) {
#ifdef _WIN32
  Sleep(ms);
#else
  usleep(ms * 1000);
#endif
}
/* publica um quadro RGBA (w*h*4) com tempo de apresentacao pts (s). Bloqueia ate la. Retorna 1 se foi pedido parar. */
static int push_frame(const uint8_t *rgba, int w, int h, double pts) {
  while (!v_stop) { double d = vt0 + pts - now_s(); if (d <= 0.002) break; msleep(d > 0.02 ? 10 : 1); }
  if (v_stop) return 1;
  pthread_mutex_lock(&vmu);
  if (w > VMAXW) w = VMAXW; if (h > VMAXH) h = VMAXH;
  memcpy(vbuf, rgba, (size_t)w * h * 4); vw = w; vh = h; vserial++;
  pthread_mutex_unlock(&vmu);
  return 0;
}

#ifndef RT_ANDROID
static void decode_loop(const char *path) {
  char cmd[1500];
#ifdef _WIN32
  snprintf(cmd, sizeof cmd, "\"\"%s\" -nostdin -loglevel error -i \"%s\" -an -f rawvideo -pix_fmt rgba -s 480x320 -\"", getenv("DRIVER_FFMPEG") ? getenv("DRIVER_FFMPEG") : "ffmpeg", path);
  FILE *p = _popen(cmd, "rb");
#else
  snprintf(cmd, sizeof cmd, "ffmpeg -nostdin -loglevel error -i '%s' -an -f rawvideo -pix_fmt rgba -s 480x320 -", path);
  FILE *p = popen(cmd, "r");
#endif
  if (!p) return;
  size_t fsz = 480 * 320 * 4; uint8_t *fr = (uint8_t *)malloc(fsz); int n = 0;
  while (!v_stop && fread(fr, 1, fsz, p) == fsz) { if (push_frame(fr, 480, 320, n * 1001.0 / 30000.0)) break; n++; }
  free(fr);
#ifdef _WIN32
  _pclose(p);
#else
  pclose(p);
#endif
  if (n == 0) fprintf(stderr, "[video] ffmpeg indisponivel ou falhou: %s (filme pulado)\n", path);
}
#else
static uint8_t clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }
static void decode_loop(const char *path) {
  int fd = open(path, O_RDONLY); if (fd < 0) return;
  off_t len = lseek(fd, 0, SEEK_END); lseek(fd, 0, SEEK_SET);
  AMediaExtractor *ex = AMediaExtractor_new();
  if (AMediaExtractor_setDataSourceFd(ex, fd, 0, len) != AMEDIA_OK) { close(fd); AMediaExtractor_delete(ex); return; }
  int tr = -1; AMediaFormat *fmt = 0; const char *mime = 0; size_t nt = AMediaExtractor_getTrackCount(ex);
  for (size_t i = 0; i < nt; i++) { AMediaFormat *f = AMediaExtractor_getTrackFormat(ex, i); const char *m = 0;
    if (AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &m) && m && !strncmp(m, "video/", 6)) { tr = (int)i; fmt = f; mime = m; break; } AMediaFormat_delete(f); }
  if (tr < 0) { close(fd); AMediaExtractor_delete(ex); return; }
  AMediaExtractor_selectTrack(ex, tr);
  AMediaFormat_setInt32(fmt, "color-format", 0x7F420888);   /* YUV420 flexible */
  AMediaCodec *codec = AMediaCodec_createDecoderByType(mime);
  if (!codec) { fprintf(stderr, "[video] sem decoder para %s\n", mime); close(fd); AMediaExtractor_delete(ex); return; }
  { int cs = (int)AMediaCodec_configure(codec, fmt, 0, 0, 0); int ss = (int)AMediaCodec_start(codec); fprintf(stderr, "[video] decoder %s configure=%d start=%d\n", mime, (int)cs, (int)ss); }
  long nframes = 0, nout = 0;
  uint8_t *rgba = (uint8_t *)malloc((size_t)VMAXW * VMAXH * 4);
  int in_done = 0, out_done = 0, W = 480, H = 320, stride = 480, sliceh = 320, cf = 21, crop_l = 0, crop_t = 0; int64_t guard = 0;
  while (!out_done && !v_stop && guard++ < 50000000) {
    if (!in_done) { ssize_t ib = AMediaCodec_dequeueInputBuffer(codec, 2000);
      if (ib >= 0) { size_t cap; uint8_t *p = AMediaCodec_getInputBuffer(codec, ib, &cap); ssize_t n = AMediaExtractor_readSampleData(ex, p, cap);
        if (n < 0) { AMediaCodec_queueInputBuffer(codec, ib, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM); in_done = 1; }
        else { AMediaCodec_queueInputBuffer(codec, ib, 0, n, AMediaExtractor_getSampleTime(ex), 0); AMediaExtractor_advance(ex); } } }
    AMediaCodecBufferInfo info; ssize_t ob = AMediaCodec_dequeueOutputBuffer(codec, &info, 2000);
    if (ob >= 0) { nout++;
      if (nout <= 3) fprintf(stderr, "[video] saida #%ld size=%d W=%d H=%d stride=%d slice=%d cf=%d\n", nout, (int)info.size, W, H, stride, sliceh, cf);
      if (info.size > 0) { nframes++;
        size_t cap; uint8_t *p = AMediaCodec_getOutputBuffer(codec, ob, &cap); const uint8_t *Y = p + info.offset;
        const uint8_t *U, *V; int ustep, urow;
        if (cf == 21) { U = Y + stride * sliceh; V = U + 1; ustep = 2; urow = stride; }           /* NV12 */
        else { U = Y + stride * sliceh; V = U + (stride / 2) * (sliceh / 2); ustep = 1; urow = stride / 2; }  /* I420 */
        int ow = W < VMAXW ? W : VMAXW, oh = H < VMAXH ? H : VMAXH;
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
          int yy = Y[(y + crop_t) * stride + x + crop_l] - 16, u = U[((y + crop_t) / 2) * urow + ((x + crop_l) / 2) * ustep] - 128, v = V[((y + crop_t) / 2) * urow + ((x + crop_l) / 2) * ustep] - 128;
          int c = 298 * yy; uint8_t *o = rgba + ((size_t)y * ow + x) * 4;
          o[0] = clamp8((c + 409 * v + 128) >> 8); o[1] = clamp8((c - 100 * u - 208 * v + 128) >> 8); o[2] = clamp8((c + 516 * u + 128) >> 8); o[3] = 255;
        }
        if (push_frame(rgba, ow, oh, info.presentationTimeUs / 1e6)) { AMediaCodec_releaseOutputBuffer(codec, ob, 0); break; }
      }
      if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) out_done = 1;
      AMediaCodec_releaseOutputBuffer(codec, ob, 0);
    } else if (ob == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
      AMediaFormat *of = AMediaCodec_getOutputFormat(codec); int32_t v, l = 0, r = 0, t = 0, b = 0;
      if (AMediaFormat_getInt32(of, "width", &v)) W = v; if (AMediaFormat_getInt32(of, "height", &v)) H = v;
      stride = W; sliceh = H; if (AMediaFormat_getInt32(of, "stride", &v)) stride = v; if (AMediaFormat_getInt32(of, "slice-height", &v)) sliceh = v;
      { int32_t cfv = -1; AMediaFormat_getInt32(of, "color-format", &cfv); fprintf(stderr, "[video] formato de saida: %dx%d stride=%d slice=%d color-format=0x%x\n", W, H, stride, sliceh, cfv); }
      if (AMediaFormat_getInt32(of, "color-format", &v)) cf = (v == 19 || v == 0x15) ? v : 21; if (cf != 19) cf = 21;
      if (AMediaFormat_getInt32(of, "crop-left", &l) && AMediaFormat_getInt32(of, "crop-right", &r) && AMediaFormat_getInt32(of, "crop-top", &t) && AMediaFormat_getInt32(of, "crop-bottom", &b)) { crop_l = l; crop_t = t; W = r - l + 1; H = b - t + 1; }
      AMediaFormat_delete(of);
    }
  }
  fprintf(stderr, "[video] fim da decodificacao: %ld quadros\n", nframes);
  free(rgba); AMediaCodec_stop(codec); AMediaCodec_delete(codec); AMediaFormat_delete(fmt); AMediaExtractor_delete(ex); close(fd);
}
#endif

static void *vmain(void *a) {
  (void)a;
  decode_loop(vpath);
  audio_movie_stop();
  v_playing = 0; v_done = 1;
  return 0;
}
int video_start(const char *path) {
  if (v_playing) return 1;
  if (!vbuf) vbuf = (uint8_t *)malloc((size_t)VMAXW * VMAXH * 4);
  if (vthr_valid) { pthread_join(vthr, 0); vthr_valid = 0; }
  snprintf(vpath, sizeof vpath, "%s", path);
  FILE *f = fopen(vpath, "rb"); if (!f) { fprintf(stderr, "[video] arquivo nao encontrado: %s\n", vpath); return 0; } fclose(f);
  char pcm[1100]; const char *base = strrchr(vpath, '/'); base = base ? base + 1 : vpath;
  snprintf(pcm, sizeof pcm, "../Documents/audio_cache/%s.pcm", base);
  { FILE *t = fopen(pcm, "rb"); if (t) fclose(t); else audio_decode_file(vpath, pcm); }
  v_stop = 0; v_done = 0; v_playing = 1; vw = vh = 0; vserial = 0;
  audio_movie_start(pcm);
  vt0 = now_s();
  if (pthread_create(&vthr, 0, vmain, 0)) { v_playing = 0; audio_movie_stop(); return 0; }
  vthr_valid = 1;
  { extern unsigned long rt_gl_presents; fprintf(stderr, "[video] tocando %s (present=%lu)\n", vpath, rt_gl_presents); }
  return 1;
}
void video_stop(void) { v_stop = 1; audio_movie_stop(); }
unsigned video_serial(void) { return vserial; }
int video_playing(void) { return v_playing; }
int video_poll_done(void) { if (v_done && !v_playing) { v_done = 0; return 1; } return 0; }
/* copia o quadro mais recente se for novo; retorna 1 e preenche w/h/serial */
int video_frame(uint8_t **out, int *w, int *h, unsigned *serial) {
  if (!vbuf || !v_playing || vw <= 0) return 0;
  pthread_mutex_lock(&vmu); *out = vbuf; *w = vw; *h = vh; *serial = vserial; return 1;   /* chamador deve chamar video_frame_done() */
}
void video_frame_done(void) { pthread_mutex_unlock(&vmu); }
