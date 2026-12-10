# The Wheelman — Driver (iOS) static recompilation for Android

🇧🇷 Português: [README.md](README.md)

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
