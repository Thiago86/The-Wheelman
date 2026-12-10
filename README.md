# The Wheelman — Driver (iOS) → Android

## 🇬🇧 English

Static recompilation of the iOS game **Driver** (v1.1.1 / 2.2.1, ARMv6 Mach-O) into native C, with a runtime that lets it run on Windows/Linux (for testing) and as a native **Android** app (arm64-v8a). The lifter translates the ARM/VFP code to C; the runtime emulates the iOS pieces the game needs (Objective-C runtime, UIKit basics, OpenGL ES 1.x, OpenAL, AudioQueue, GameSwf menus).

> **No game code or assets are included.** You need your own legitimate copy of the game (`Driver.ipa`). The C code is generated from your IPA.

## Features (Android)
- Launcher with **IPA picker**: select your `Driver.ipa` and the app extracts the game data by itself (~600 MB). No adb needed.
- **Screen mode**: Original 3:2 (bars), Widescreen 16:9, Stretch (fill everything).
- **Internal resolution**: Original (480x320) up to 8x (3840x2560, ~4K).
- **Multitouch** (accelerate and steer at the same time), tilt steering via accelerometer.
- Immersive mode (navigation bars hidden), game icon as app icon.
- Background music pre-decoding (no stutter when changing radio tracks).
- Launcher language: **Português / English**.

## Device compatibility

**Tested:** one Samsung phone with Snapdragon/**Adreno 830** GPU (recent Android). Nothing else has been tested yet, so the minimum below is an **estimate**, not a guarantee.

| | Requirement |
|---|---|
| **Minimum (estimated, untested)** | 64-bit ARM phone (`arm64-v8a`), Android 7.0+ (API 24, the app's declared minimum), OpenGL ES 1.1 support, ~3 GB RAM, ~2 GB free storage (≈600 MB game data + up to ≈800 MB music cache). Use resolution **Original or 2x**. |
| **Recommended** | Snapdragon 7-series / Dimensity 7000+ class or better, 4+ GB RAM. Resolution up to **4x**. |
| **Maximum** | No upper limit known. Flagship devices (like the tested Adreno 830) handle up to **8x (~4K)**; new Android versions should work, but report any problem. |

Not supported: 32-bit-only devices (ARMv7), x86 phones/tablets, and Android versions below 7.0. The game is a 2009 iPhone title, so the CPU load is low; the GPU is what limits the internal resolution setting. If you test on another device, please open an issue with the model and result.

## Quick start
1. **Step 1 – lift the game (Windows):** double-click `build_windows.bat` (or drag your `Driver.ipa` onto it). It installs Python, LLVM and MinGW through `winget`, extracts the IPA, runs the lifter and compiles the generated C. On Linux/macOS: `./build.sh Driver.ipa -o saida`.
2. **Step 2 – build the APK:** install Android Studio (SDK + NDK + CMake 3.22) and JDK 17, then:
   ```
   build_android.bat build --abi arm64-v8a
   ```
   The APK is produced in `saida\android\...\app-debug.apk`.
3. Install the APK on your phone, open it, tap **Select Driver.ipa** (the same IPA used in step 1), then **PLAY**.

Logs: `adb logcat -s driver`. To enable traces create `env.txt` in `/sdcard/Android/data/com.driver.recomp/files/` with `KEY=VALUE` lines (e.g. `DRIVER_TRACE_IO=1`).

## Repository layout
- `tools/` – ARM→C lifter (`lift.py`), loader data generator, build scripts, Android project generator (`android.py`).
- `runtime/` – guest memory, Mach-O loader, ObjC runtime, libc/C++/GL/audio/video shims, desktop and Android display backends.
- `test/` – lifter report and differential test harness.

## Status
Playable on Android: intro videos, menus, races, sound and music work. Known open items: car-unlock cheat, steering axis tuning, some physics oddities. Android code could not be tested in the author's sandbox, so fixes are validated on real devices.

## Legal
Use only with your own legitimate copy of the game. This project is not affiliated with, or endorsed by, the original developers or publishers.

---

## 🇧🇷 Português

Recompilação estática do jogo **Driver** para iOS (v1.1.1 / 2.2.1, Mach-O ARMv6) para C nativo, com um runtime que roda no Windows/Linux (testes) e como app **Android** nativo (arm64-v8a).

> **Nenhum código ou arquivo do jogo está incluído.** É preciso ter a sua cópia legítima do jogo (`Driver.ipa`).

### Recursos (Android)
- Inicializador com **seletor de IPA**: instala os dados do jogo sozinho (~600 MB), sem adb.
- **Modo de tela**: Original 3:2 (barras), Widescreen 16:9, Esticar (preencher tudo).
- **Resolução interna**: de Original (480x320) até 8x (3840x2560, ~4K).
- **Multitouch** (acelerar e virar ao mesmo tempo) e direção por inclinação.
- Modo imersivo (barras de navegação recolhidas) e ícone do jogo como ícone do app.
- Músicas do rádio pré-decodificadas (sem travadas na troca de faixa).
- Menu em **Português / English**.

### Compatibilidade de aparelhos

**Testado:** um celular Samsung com GPU **Adreno 830** (Android recente). Nada além disso foi testado, então o mínimo abaixo é uma **estimativa**, não uma garantia.

| | Requisito |
|---|---|
| **Mínimo (estimado, não testado)** | Celular ARM de 64 bits (`arm64-v8a`), Android 7.0+ (API 24, o mínimo declarado no app), suporte a OpenGL ES 1.1, ~3 GB de RAM, ~2 GB livres (≈600 MB de dados do jogo + até ≈800 MB de cache de músicas). Use resolução **Original ou 2x**. |
| **Recomendado** | Classe Snapdragon série 7 / Dimensity 7000 ou melhor, 4+ GB de RAM. Resolução até **4x**. |
| **Máximo** | Sem limite superior conhecido. Aparelhos topo de linha (como o Adreno 830 testado) aguentam até **8x (~4K)**; versões novas do Android devem funcionar, mas avise se houver problema. |

Não suportado: aparelhos só de 32 bits (ARMv7), celulares/tablets x86 e Android abaixo da 7.0. O jogo é um título de iPhone de 2009, então a CPU não pesa; quem limita a resolução interna é a GPU. Se testar em outro aparelho, abra uma issue com o modelo e o resultado.

### Como usar
1. **Fase 1 (Windows):** dê duplo clique em `build_windows.bat` (ou arraste o `Driver.ipa` sobre ele). Linux/macOS: `./build.sh Driver.ipa -o saida`.
2. **Gerar o APK:** instale Android Studio (SDK + NDK + CMake 3.22) e JDK 17 e rode `build_android.bat build --abi arm64-v8a`.
3. Instale o APK, abra o app, toque em **Selecionar Driver.ipa** (o mesmo da fase 1) e depois **JOGAR**.

Veja a documentação técnica detalhada mais abaixo.

---

## Documentação técnica detalhada (Português)

Estado: **fase 1 concluída (lifter ARM→C validado)**. Ainda não há APK.

## Uso (fase 1 automatizada)
```
./build.sh Driver.ipa -o saida
./build.sh parte.001 parte.002 -o saida      # zip dividido também funciona
```
Requisitos: python3, llvm-objdump (LLVM; no macOS `objdump` já é o LLVM), clang ou gcc.
O script junta as partes, extrai o IPA, confere que o binário está decriptado, gera o disassembly,
roda o lifter, compila todo o C em paralelo e executa o teste diferencial. O C gerado fica em `saida/lift/`.
Testado aqui em ~38 s com os arquivos enviados (41/41 arquivos compilados, teste 2000/2000).

### Windows (tudo automático)
Dê duplo clique em `build_windows.bat` (ou arraste o `.ipa`/`.001` sobre ele). Ele usa o `winget` para instalar o que faltar
(Python 3, LLVM e MinGW-gcc/WinLibs), procura o jogo em Downloads/Desktop/pasta atual (ou use `.\setup_windows.ps1 "C:\caminho\Driver.ipa"`)
e roda a fase 1. Resultado em `saida\lift`. A parte Python/C foi testada aqui com gcc; os scripts `.bat/.ps1` **não foram testados em Windows real**.

## O que é o binário
- Gameloft "Driver" para iOS, Mach-O **ARMv6**, já decriptado (`cryptid 0`), **com símbolos** (~5.900 funções, nomes como `CopState_PURSUIT`, `CarCarCollision3`, `BuildCarnageTable`, `ControlCops`).
- Código: ~480 mil instruções ARM + **~29 mil de VFP (float/double)**. Só **12 funções são Thumb** (4.405 instr.), todas do zlib (`inflate*`, `crc32`, `adler32`) -> viram shim para o zlib do Android.
- Dependências iOS: OpenGL ES 1.x (pipeline fixo: `glMatrixMode`, `glFog`, `glDrawElements`…), OpenAL, AudioQueue/AudioFile (m4a), CoreFoundation, UIKit (3 classes ObjC: `AppController`, `EAGLView`, `DialogViewController`, `HeadBandClass`), pthreads, libstdc++ do GCC 4.2 (ABI antigo de `std::string`/`list`/`map`), exceções SjLj, menus em Flash via **GameSwf** (já está linkado no binário, então é recompilado junto).
- Dados (~600 MB): `levels/*.lev` (+`.pvs`, `.rgn`, `.cos`, `.d3d`), `data/*.bin`, `*.dss` (banks de áudio), `audio/*.m4a`, `videos/*.m4v` (123 cutscenes), `*.swf`, `*.pvr` (PowerVR), `texts.bar`.

## Fase 2 (em andamento): loader + runtime no host
`runtime/` (C puro, compila no host e depois no NDK):
- `mem.c` memória guest (bloco 4 GB) + alocador; `loader.c` loader Mach-O (segmentos, 1.142 binds, 1.188 relocações, imports -> shims, `ind_call`);
- `objc.c` runtime Objective-C (classes locais do Mach-O + classes nativas, `objc_msgSend*`, mensagens desconhecidas viram `nil` e são logadas);
- `shims_objc.c` NSObject/NSString/NSTimer/NSNotificationCenter/MPMoviePlayer(simulado)/`UIApplicationMain`;
- `shims_sys.c` libc (stdio, strings, tempo, pthread real, CoreFoundation mínimo); `shims_cxx.c` C++ do GCC 4.2 (std::string COW, list, rb-tree, SjLj);
- `shims_gl.c` OpenGL ES 1.x e `shims_al.c` OpenAL (modo "headless" no host; `-DRT_REAL_GL` / `-DRT_REAL_AL` no Android).
`tools/gen_loader.py` gera os dados do loader e os shims ainda não implementados (abortam com o nome do shim).

**Estado:** o jogo executa `main` -> `UIApplicationMain` -> `AppController applicationDidFinishLaunching:` (cria EAGLView, inicializa GL e OpenAL,
cria o contexto/timer) e o timer `targetMethod:` passa a rodar a cada 0,5 s. Ainda **não há imagem**: o fluxo de splash/vídeo
(`targetMethod:` -> `Accelerometer`/`HeadBandClass`) não avança, provavelmente por mensagens UIKit ainda devolvendo `nil`.

Depuração: `DRIVER_TRACE_OBJC=1` (mensagens ObjC), `DRIVER_TRACE_IO=1` (fopen/sprintf), `DRIVER_SAMPLE=1` (última função guest), `--frames N`.
Para implementar um shim: `SHIM(_nome) { ... }` em `runtime/*.c` (args `ARG(i)`, doubles `ARGD`, retorno `RET(v)`).

**Próximos passos:** seguir o fluxo de `targetMethod:` (UIScreen/UIWindow/UIImage/EAGLView reais, `Accelerometer`), shims de NSString/NSDictionary/NSNumber,
decodificar PVRTC, vídeo `.m4v` real, e então o projeto Android (Activity + EGL + toque + acelerômetro).

## Resultado do lifter (tools/lift.py)
- 5.879 funções ARM; **5.435 (92,4%) 100% traduzidas**; 479.301 de 480.034 instruções (99,85%).
- O restante é quase todo **dados no meio do código** decodificados como instrução (`ldrhteq`, `svc`, `cdp`…), não instruções reais.
- Os 41 arquivos C gerados (~33 MB) compilam com clang sem erros.
- **Teste diferencial:** o `adler32` em modo ARM, traduzido e executado sobre a imagem real do binário, bate com a referência em 2.000/2.000 buffers aleatórios (test/harness.c).
- Alvos: o C é portável (memória do jogo = bloco base `G`, acesso por macros). Compila para arm64-v8a (principal) e x86_64 (emulador/testes). ARMv7/x86-32 exigem trocar a reserva de 4 GB.

## O que ainda falta (ordem sugerida)
1. **Loader**: mapear segmentos Mach-O em `G`, resolver ponteiros preguiçosos/não-preguiçosos para os shims, rodar inicializadores (`__mod_init_func`), tabela `functable` para `ind_call` (vtables, ponteiros de função).
2. **Runtime Objective-C mínimo**: ler classes/métodos do Mach-O e implementar `objc_msgSend*` -> `ind_call`. Substituir `UIApplicationMain` por um loop Android que chama `AppController`.
3. **Shims (305 imports, ver test/shims_required.h)**: ABI softfp (args em r0–r3 + pilha); ponteiros guest -> `G+addr`.
   - GLES1: usar GLES 1.1 nativo onde existir, senão camada sobre GLES2/3 (ex.: gl4es).
   - OpenAL -> OpenAL Soft; AudioQueue/AudioFile -> decodificação AAC (MediaCodec/FFmpeg).
   - libstdc++ antiga (`_ZNSs*`, `_List_node_base`, `_Rb_tree_*`): reimplementar **com o layout do GCC 4.2** na memória guest.
   - Exceções SjLj, `___divsi3` & cia, libc/pthread com ponteiros guest.
4. **Shell Android**: Activity + GL context, toque -> `STouchEvent`, acelerômetro (direção), vídeo `.m4v` via MediaPlayer, assets lidos da cópia do usuário.
5. **Verificação**: diferencial contra emulador ARM (ex.: Unicorn) em funções de física/colisão, principalmente as com VFP, que ainda não foram validadas.

## Riscos conhecidos
- Nomes de função duplicados (ex.: dois `_adler32`) tornam ambíguos alguns alvos simbólicos do objdump; usar endereços.
- Entradas no meio de função e `LOCAL_DISPATCH` (tabelas de salto) estão implementados de forma simples.
- Compilar ~33 MB de C é lento: usar -O1 e dividir em mais arquivos.

## Plano B (opção 2, reescrita estilo REDRIVER2)
Acionar se a camada de shims (principalmente libstdc++ antiga + runtime ObjC) ficar mais cara que reescrever o motor com os símbolos como guia.

## Aviso
Use somente com a sua cópia legítima do jogo. Este pacote não contém código nem assets do jogo; o C é regerado por `python3 -I tools/lift.py <dis.txt> <out>` a partir de `llvm-objdump --macho -d --triple=armv6 --mattr=+vfp2 Driver`.

## Status da fase 2 (atualizado)

O jogo agora **roda a thread principal do jogo no host** (Linux/Windows) em modo sem tela:
inicializa o sistema de desenho Glide-sobre-GLES, carrega configuracao, perfis, HUD, logo
(.pvr), textos e lista de radio, toca a sequencia de videos (simulada) e emite chamadas
`glDraw*` (≈2700 em 1500 quadros) e uploads de textura.

Correcoes importantes do tradutor nesta rodada (por isso rode `build` de novo):
* chamadas indiretas `mov lr,pc ; ldr pc,[x]` / `bx rN` eram tratadas como salto final e
  faziam o chamador retornar cedo; agora o fluxo continua apos a chamada;
* `b`/`bl` para funcoes com nome repetido (ex.: `__static_initialization_and_destruction_0ii`,
  uma por unidade de traducao) apontavam para a funcao errada; o alvo agora vem dos bytes
  da instrucao.

### Variaveis de depuracao
* `DRIVER_TRACE_IO=1` – fopen/sprintf/threads; `DRIVER_TRACE_RING=1` – ultimas 60 funcoes ao fim da thread;
  `DRIVER_TRACE_OBJC=1` – mensagens ObjC.
* Execucao: `driver_host <Payload/Driver.app/Driver> --main --frames N` (N quadros de ~16 ms).
  Ao final imprime contadores de GL.

### Proximos passos
1. Decodificar PVRTC (.pvr) e ligar `-DRT_REAL_GL` (GLES 1.x) + `-DRT_REAL_AL`;
2. Implementar zlib (inflate), `setjmp/longjmp` e musica (AudioQueue) – hoje stubs silenciosos;
3. Projeto Android (Activity + EGL + toque + acelerometro) para voce compilar no PC.

## Status da fase 3 (janela jogavel no desktop)

`build_windows.bat` agora tambem gera `saida\driver_play` e `jogar.bat` (Linux: `jogar.sh`).
Abre uma janela 480x320 com OpenGL (GLX/WGL), decodifica PVRTC por software, converte
mouse em toques (touchesBegan/Moved/Ended) e roda o jogo recompilado ate o menu principal.

- Verificado (Linux/Mesa): logos -> tela de titulo -> toque -> menu principal -> "Take a Ride" -> selecao de cidade.
- Correcoes que destravaram a entrada: `-UIView initWithFrame:` retorna self (o EAGLView do jogo
  so se registra se o init nao for nil), `performSelectorOnMainThread:` nativo (chama SyncPoint, que
  move os toques para a fila do jogo), `-UIEvent touchesForView:`.
- Teste automatizado de toques: `DRIVER_TAPS="tick:x:y;tick:x:y"` (x,y em pixels da janela).
- Pendente: audio real, video das intros (.m4v), zlib (funcoes Thumb), acelerometro, projeto Android (EGL/GLES + toque).

### Atualizacao: cena 3D da partida
Causas da tela preta na partida (corrigidas): `open/lseek/read/mmap` eram stubs (o jogo mapeia o `.lev.pvs`),
bug no emulador de `std::map` (`_Rb_tree_insert_and_rebalance` perdia a raiz ao inserir na arvore vazia, entao os
modelos 3D nunca eram achados), decodificador PVRTC lia errado o bit de opacidade da cor B, e `zlib` (inflate/adler32/crc32,
em `runtime/zlib_shim.c`, portatil, sem libz). Verificado no Linux/Mesa: partida em Miami com carro, cenario e HUD.
Debug: `DRIVER_DRAWLOG=<n>` lista os desenhos do frame n; `DRIVER_TRACE_IO` mostra `open`/`mmap`.

## Status da fase 4 (som, controles, Android)

### Verificado no Linux (Mesa/Xvfb)
- **Som**: efeitos (OpenAL emulado) e radio (AudioQueue/AudioFile com `.m4a` decodificado para PCM em `Documents/audio_cache`).
  Na partida a musica toca continuamente (dump de audio com energia constante). No PC a decodificacao usa **ffmpeg**
  (precisa estar no PATH; sem ele o jogo roda mudo). No Android usa MediaCodec (nada a instalar).
- **Toque nos botoes da tela**: setas de direcao, freio de mao, acelerador (canto inferior direito) e freio respondem
  (o pedal acende e o carro anda). Teste: `DRIVER_TAPS="tick:x:y:duracao;..."`.
- **Saves**: perfil, config e recordes persistem em `Documents/` (ao lado de `Driver.app`).
- **Correcoes**: `free()` de ponteiro invalido nao derruba mais (travava em `CSoundManager::PauseMusic`); `AudioQueueGetProperty`
  (IsRunning) e `AudioQueuePause` implementados; stubs de UIScreen/NSNumber/NSDictionary/UIColor/UIFont/UIImage/NSUserDefaults/UIApplication.
- Compilacao padrao agora `-O1` (era `-O0`); use `--opt O2` na fase 1 para mais velocidade.
- A tela inicial branca com a silhueta e o desenho original do jogo (nao e erro).
- **Filmes (.m4v)**: reproduzidos de verdade (`runtime/video.c`): video por ffmpeg no PC / MediaCodec no Android, audio pelo mixer,
  tocar na tela pula o filme. Verificado no Linux (quadros na tela, audio, pular).
- **ffmpeg no Windows**: `build_windows.bat` instala o ffmpeg (winget `Gyan.FFmpeg`) e o `jogar.bat` aponta para ele (`DRIVER_FFMPEG`).
  Sem ffmpeg = sem musica e sem filmes. Ao final do setup ele pergunta se quer gerar o APK.

### NAO verificado (precisa do seu PC/aparelho)
O sandbox nao tem Android SDK/NDK: o codigo Android foi apenas checado por sintaxe contra cabecalhos de teste.
Espere corrigir erros de compilacao/execucao na primeira tentativa (me envie o log).
- Direcao por inclinacao do aparelho (acelerometro: `display_android.c`, eixos convertidos de Android para iOS; o lado da
  paisagem e detectado automaticamente). No PC: teclas A/D/W/S ou setas.
- Audio OpenSL ES, EGL/GLES1, FBO retrato 320x480 girado com barras pretas (`shims_gl.c`, caminho `RT_ANDROID`).

### Como gerar o APK (Windows)
1. Fase 1 (`build_windows.bat`) ja feita; a pasta `saida\` precisa ter `lift\` e `ipa\Payload\Driver.app`.
2. Instale **Android Studio** (SDK + NDK + CMake 3.22 pelo SDK Manager) e JDK 17 (vem no Studio).
3. `build_android.bat build --abi arm64-v8a` (gera `saida\android\`, roda Gradle e produz `app-debug.apk`).
   Sem Gradle no PATH: abra `saida\android` no Android Studio e use *Build > Build APK*.
4. Com o celular em modo desenvolvedor (depuracao USB): `build_android.bat install` instala o APK e copia
   `Driver.app` (~600 MB) para `/sdcard/Android/data/com.driver.recomp/files/Driver.app`.
   Sem adb: copie a pasta `Driver.app` do IPA para esse caminho por qualquer meio e abra o app.
5. Logs: `adb logcat -s driver`. Tela vermelha = `Driver.app` nao encontrado.

### Compilacao incremental
`build_windows.bat` guarda cache: se o binario e o `lift.py` nao mudaram, pula o disassembly e o lifter; so recompila os `.c`
que mudaram (runtime ou C gerado). Segunda execucao: ~5 s em vez de ~100 s. Mudou `--opt` ou o compilador: recompila tudo.
O build Android (Gradle/CMake) tambem e incremental; so a primeira vez e demorada. Para forcar tudo do zero, apague `saida\obj`, `saida\rt`, `saida\rt_play`.

### App Android com tela inicial
Ao abrir o app aparece o inicializador: **Selecionar Driver.ipa** (seletor de arquivos do Android) -> descompacta sozinho
`Payload/Driver.app` para a pasta do app (barra de progresso, ~600 MB; precisa ser o MESMO IPA da fase 1, o app confere o
tamanho do binario) -> botao **JOGAR**. Nao precisa de adb nem de copiar pastas. Saves ficam em `Android/data/com.driver.recomp/files/Documents`.

## Tela e icone

- No launcher do app ha um botao que alterna o modo de tela: **Original 3:2 (barras)**, **Widescreen 16:9** e **Esticar (preencher tudo)**. A escolha e salva em `screen_mode.txt` (0/1/2) na pasta de dados do app e vale na proxima vez que apertar JOGAR. O toque acompanha o modo escolhido.
- O icone do app e o icone do jogo: `tools/android.py gen` usa `ipa/iTunesArtwork` (512x512) ou, se faltar, converte o `icon.png` (formato CgBI da Apple) do IPA.

## Diagnostico no Android

- O jogo roda em processo proprio (`:game`) e, ao terminar, o processo e encerrado, entao cada JOGAR comeca limpo.
- O log (`adb logcat -s driver`) mostra a cada 2 s `[hb] ... presents= draws= tex= pvr=` e, ao criar a superficie, o `GL_VENDOR/RENDERER/VERSION` e o status do FBO.
- Para ligar traces, crie `env.txt` em `/sdcard/Android/data/com.driver.recomp/files/` com linhas `CHAVE=VALOR` (ex.: `DRIVER_TRACE_IO=1`, `DRIVER_TRACE_GL=1`).
