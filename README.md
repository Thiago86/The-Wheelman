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


---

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
