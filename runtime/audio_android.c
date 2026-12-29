/* Android: saida de audio (OpenSL ES, PCM 16-bit estereo 44100 Hz) e decodificacao de .m4a (AMediaExtractor/AMediaCodec). */
#ifdef RT_ANDROID
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <android/log.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#define RATE 44100
#define FR 1024
#define NB 4
static void (*g_mix)(int16_t *, int);
static int16_t bufs[NB][FR * 2]; static int nxt;
static SLObjectItf eng_o, mix_o, pl_o; static SLAndroidSimpleBufferQueueItf bq; static SLPlayItf play;

static void bq_cb(SLAndroidSimpleBufferQueueItf q, void *ctx) {
  (void)ctx; int16_t *b = bufs[nxt]; nxt = (nxt + 1) % NB;
  g_mix(b, FR); (*q)->Enqueue(q, b, FR * 4);
}
int audio_android_start(void (*mix)(int16_t *, int)) {
  g_mix = mix;
  if (slCreateEngine(&eng_o, 0, 0, 0, 0, 0) != SL_RESULT_SUCCESS) return -1;
  (*eng_o)->Realize(eng_o, SL_BOOLEAN_FALSE);
  SLEngineItf eng; (*eng_o)->GetInterface(eng_o, SL_IID_ENGINE, &eng);
  (*eng)->CreateOutputMix(eng, &mix_o, 0, 0, 0); (*mix_o)->Realize(mix_o, SL_BOOLEAN_FALSE);
  SLDataLocator_AndroidSimpleBufferQueue lq = {SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, NB};
  SLDataFormat_PCM fmt = {SL_DATAFORMAT_PCM, 2, SL_SAMPLINGRATE_44_1, SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
                          SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT, SL_BYTEORDER_LITTLEENDIAN};
  SLDataSource src = {&lq, &fmt}; SLDataLocator_OutputMix lm = {SL_DATALOCATOR_OUTPUTMIX, mix_o}; SLDataSink snk = {&lm, 0};
  const SLInterfaceID ids[1] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE}; const SLboolean req[1] = {SL_BOOLEAN_TRUE};
  if ((*eng)->CreateAudioPlayer(eng, &pl_o, &src, &snk, 1, ids, req) != SL_RESULT_SUCCESS) { __android_log_print(ANDROID_LOG_ERROR, "driver", "OpenSL: CreateAudioPlayer falhou"); return -2; }
  (*pl_o)->Realize(pl_o, SL_BOOLEAN_FALSE);
  (*pl_o)->GetInterface(pl_o, SL_IID_PLAY, &play); (*pl_o)->GetInterface(pl_o, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &bq);
  (*bq)->RegisterCallback(bq, bq_cb, 0);
  for (int i = 0; i < NB; i++) { g_mix(bufs[i], FR); (*bq)->Enqueue(bq, bufs[i], FR * 4); }
  (*play)->SetPlayState(play, SL_PLAYSTATE_PLAYING);
  return 0;   /* o OpenSL chama bq_cb em thread propria; esta thread pode terminar */
}

/* .m4a (AAC) -> PCM s16le 44100 estereo cru, no arquivo dst. Retorna 1 se OK. */
extern volatile int rt_dec_want; extern __thread int rt_dec_bg, rt_dec_aborted;
int audio_decode_file(const char *src, const char *dst) {
  char dir[600]; snprintf(dir, sizeof dir, "%s", dst); char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; mkdir(dir, 0755); }
  int fd = open(src, O_RDONLY); if (fd < 0) return 0;
  off_t len = lseek(fd, 0, SEEK_END); lseek(fd, 0, SEEK_SET);
  AMediaExtractor *ex = AMediaExtractor_new();
  if (AMediaExtractor_setDataSourceFd(ex, fd, 0, len) != AMEDIA_OK) { close(fd); AMediaExtractor_delete(ex); return 0; }
  int ntr = (int)AMediaExtractor_getTrackCount(ex), tr = -1; AMediaFormat *fmt = 0; const char *mime = 0;
  for (int i = 0; i < ntr; i++) { AMediaFormat *f = AMediaExtractor_getTrackFormat(ex, i); const char *m = 0;
    if (AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &m) && m && !strncmp(m, "audio/", 6)) { tr = i; fmt = f; mime = m; break; } AMediaFormat_delete(f); }
  if (tr < 0) { close(fd); AMediaExtractor_delete(ex); return 0; }
  AMediaExtractor_selectTrack(ex, tr);
  AMediaCodec *codec = AMediaCodec_createDecoderByType(mime);
  if (!codec) { AMediaFormat_delete(fmt); close(fd); AMediaExtractor_delete(ex); return 0; }
  AMediaCodec_configure(codec, fmt, 0, 0, 0); AMediaCodec_start(codec);
  char tmp[640]; snprintf(tmp, sizeof tmp, "%s.tmp", dst); FILE *out = fopen(tmp, "wb");
  int srate = RATE, chans = 2, in_done = 0, out_done = 0; double pos = 0;
  int64_t guard = 0; int idle = 0; long nout = 0;
  fprintf(stderr, "[audio] decodificando %s (%s)\n", src, mime);
  while (!out_done && out && guard++ < 20000000) {
    if (rt_dec_bg && rt_dec_want > 0) { rt_dec_aborted = 1; break; }   /* o jogo precisa do codec agora: cede e refaz depois */
    if (idle > 600) { fprintf(stderr, "[audio] decodificador sem progresso, abortando: %s\n", src); break; }
    int progressed = 0;
    /* enche todos os buffers de entrada livres de uma vez (pipeline): bem mais rapido que 1 entrada por volta */
    while (!in_done) {
      ssize_t ib = AMediaCodec_dequeueInputBuffer(codec, 0); if (ib < 0) break;
      size_t cap; uint8_t *p = AMediaCodec_getInputBuffer(codec, ib, &cap);
      ssize_t n = AMediaExtractor_readSampleData(ex, p, cap);
      if (n < 0) { AMediaCodec_queueInputBuffer(codec, ib, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM); in_done = 1; }
      else { AMediaCodec_queueInputBuffer(codec, ib, 0, n, AMediaExtractor_getSampleTime(ex), 0); AMediaExtractor_advance(ex); }
      progressed = 1;
    }
    /* esvazia todas as saidas prontas; so a primeira espera */
    for (int first = 1; !out_done; first = 0) {
      AMediaCodecBufferInfo info; ssize_t ob = AMediaCodec_dequeueOutputBuffer(codec, &info, first ? 4000 : 0);
      if (ob >= 0) { progressed = 1; nout++;
        size_t cap; uint8_t *p = AMediaCodec_getOutputBuffer(codec, ob, &cap); const int16_t *s = (const int16_t *)(p + info.offset);
        int nfr = info.size / (2 * chans);
        double step = (double)srate / RATE;     /* reamostragem linear para 44100 e mono -> estereo */
        while (pos < nfr) {
          int idx = (int)pos; double fr = pos - idx; int j2 = idx + 1 < nfr ? idx + 1 : idx;
          int16_t o2[2]; for (int c = 0; c < 2; c++) { int cc = c < chans ? c : 0; o2[c] = (int16_t)(s[idx * chans + cc] * (1 - fr) + s[j2 * chans + cc] * fr); }
          fwrite(o2, 2, 2, out);
          pos += step;
        }
        pos -= nfr;
        if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) out_done = 1;
        AMediaCodec_releaseOutputBuffer(codec, ob, 0);
      } else if (ob == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) { progressed = 1;
        AMediaFormat *of = AMediaCodec_getOutputFormat(codec); int32_t v;
        if (AMediaFormat_getInt32(of, AMEDIAFORMAT_KEY_SAMPLE_RATE, &v)) srate = v;
        if (AMediaFormat_getInt32(of, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &v)) chans = v;
        AMediaFormat_delete(of);
      } else break;
    }
    if (progressed) idle = 0; else idle++;
  }
  if (!rt_dec_aborted) fprintf(stderr, "[audio] decodificado %s: %ld blocos, fim=%d\n", src, nout, out_done);
  AMediaCodec_stop(codec); AMediaCodec_delete(codec); AMediaFormat_delete(fmt); AMediaExtractor_delete(ex); close(fd);
  if (!out) return 0; fclose(out); if (rt_dec_aborted) { remove(tmp); return 0; } remove(dst); return rename(tmp, dst) == 0;
}
#endif
