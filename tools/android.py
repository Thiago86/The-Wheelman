#!/usr/bin/env python3
"""Fase Android: gera o projeto Gradle/CMake (NativeActivity) a partir do C gerado pela fase 1 e, opcionalmente, compila o APK.

uso:
  android.py gen   [-w SAIDA] [-o android]          gera o projeto (nao precisa de SDK/NDK)
  android.py build [-w SAIDA] [-o android]          gera + roda gradle assembleDebug (precisa de Android SDK + NDK + JDK 17)
  android.py install [-w SAIDA] [-o android]        adb install do APK + copia Driver.app para o aparelho (adb push)
SAIDA e a pasta que a fase 1 criou (contem lift/ e ipa/). Pacote: com.driver.recomp
"""
import argparse, glob, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
RT = os.path.abspath(os.path.join(HERE, '..', 'runtime'))
PKG = 'com.driver.recomp'


def say(m):
    print('[android] ' + m, flush=True)


def die(m):
    print('[android] ERRO: ' + m, file=sys.stderr)
    sys.exit(1)


def fwd(p):
    return os.path.abspath(p).replace('\\', '/')


def sdk_dir():
    for k in ('ANDROID_SDK_ROOT', 'ANDROID_HOME'):
        if os.environ.get(k) and os.path.isdir(os.environ[k]):
            return os.environ[k]
    for p in (os.path.expandvars(r'%LOCALAPPDATA%\Android\Sdk'), os.path.expanduser('~/Android/Sdk'), os.path.expanduser('~/Library/Android/sdk')):
        if os.path.isdir(p):
            return p
    return None


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', newline='\n') as f:
        f.write(text)


GAME_SRC = '''package com.driver.recomp;

import android.app.NativeActivity;
import android.os.Bundle;
import android.view.View;

/** NativeActivity com barras de navegacao/status recolhidas (modo imersivo). */
public class GameActivity extends NativeActivity {
    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        hideBars();
        getWindow().getDecorView().setOnSystemUiVisibilityChangeListener(new View.OnSystemUiVisibilityChangeListener() { public void onSystemUiVisibilityChange(int v) { hideBars(); } });
    }
    @Override public void onWindowFocusChanged(boolean f) { super.onWindowFocusChanged(f); if (f) hideBars(); }
}
'''

JAVA_SRC = r'''package com.driver.recomp;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** Tela inicial: escolhe o Driver.ipa, descompacta Payload/*.app para a pasta do app e inicia o jogo (NativeActivity). */
public class LauncherActivity extends Activity {
    static final long EXPECTED = __EXPECTED__L;   /* tamanho do binario "Driver" usado na recompilacao (0 = nao verificar) */
    static final int REQ_PICK = 42;

    private TextView status, title;
    private ProgressBar bar;
    private Button pick, play, screen, res, resetBtn, logBtn;
    private int upi;
    private static final int[] UPS = {1, 2, 3, 4, 6, 8};
    private static final String[] UPN = {"Resolução: Original (480x320)", "Resolução: 2x (960x640)", "Resolução: 3x (1440x960)", "Resolução: 4x (1920x1280)", "Resolução: 6x (2880x1920)", "Resolução: 8x (3840x2560 ~4K)"};
    private static final String[] UPN_EN = {"Resolution: Original (480x320)", "Resolution: 2x (960x640)", "Resolution: 3x (1440x960)", "Resolution: 4x (1920x1280)", "Resolution: 6x (2880x1920)", "Resolution: 8x (3840x2560 ~4K)"};
    private static final String[] MODES_EN = {"Screen: Original 3:2 (bars)", "Screen: Widescreen 16:9", "Screen: Stretch (fill all)"};
    private boolean en;
    private Button lang;
    private String t(String pt, String e) { return en ? e : pt; }
    private String upn(int i) { return en ? UPN_EN[i] : UPN[i]; }
    private String modeName(int i) { return en ? MODES_EN[i] : MODES[i]; }
    private File langFile() { return new File(getExternalFilesDir(null), "lang.txt"); }
    private void loadLang() {
        try { java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(langFile())); en = "en".equals(r.readLine().trim()); r.close(); }
        catch (Exception e) { en = java.util.Locale.getDefault().getLanguage().equals("en"); }
    }
    private void saveLang() {
        try { FileOutputStream o = new FileOutputStream(langFile()); o.write((en ? "en" : "pt").getBytes()); o.close(); } catch (Exception e) { /* ignora */ }
    }
    private void applyLang() {
        title.setText(t("DRIVER (recompilado)", "DRIVER (recompiled)"));
        play.setText(t("JOGAR", "PLAY"));
        screen.setText(modeName(mode));
        res.setText(upn(upi));
        lang.setText(t("Idioma: Português (toque p/ English)", "Language: English (tap for Português)"));
        resetBtn.setText(t("Redefinir opções do jogo (idioma)", "Reset game options (language)"));
        logBtn.setText(t("Compartilhar log do jogo", "Share game log"));
        refresh();
    }
    private int mode;
    private static final String[] MODES = {"Tela: Original 3:2 (barras)", "Tela: Widescreen 16:9", "Tela: Esticar (preencher tudo)"};
    private volatile boolean busy;

    private File appDir() { return new File(getExternalFilesDir(null), "Driver.app"); }

    private boolean ready() {
        File b = new File(appDir(), "Driver");
        return b.isFile() && (EXPECTED == 0 || b.length() == EXPECTED);
    }

    private File modeFile() { return new File(getExternalFilesDir(null), "screen_mode.txt"); }

    private void loadMode() {
        try {
            java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(modeFile()));
            String l = r.readLine();
            r.close();
            int m = Integer.parseInt(l.trim());
            if (m >= 0 && m <= 2) mode = m;
        } catch (Exception e) { mode = 0; }
    }

    private void saveMode() {
        try {
            FileOutputStream o = new FileOutputStream(modeFile());
            o.write(String.valueOf(mode).getBytes());
            o.close();
        } catch (Exception e) { /* ignora */ }
    }

    private File upFile() { return new File(getExternalFilesDir(null), "upscale.txt"); }

    private void loadUp() {
        upi = 0;
        try {
            java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(upFile()));
            int m = Integer.parseInt(r.readLine().trim());
            r.close();
            for (int i = 0; i < UPS.length; i++) if (UPS[i] == m) upi = i;
        } catch (Exception e) { upi = 0; }
    }

    private void saveUp() {
        try {
            FileOutputStream o = new FileOutputStream(upFile());
            o.write(String.valueOf(UPS[upi]).getBytes());
            o.close();
        } catch (Exception e) { /* ignora */ }
    }

    private void shareLog() {
        File f = new File(getExternalFilesDir(null), "driver_log.txt");
        if (!f.exists()) { android.widget.Toast.makeText(this, t("Ainda não há log: abra o jogo primeiro.", "No log yet: run the game first."), android.widget.Toast.LENGTH_LONG).show(); return; }
        try {
            java.io.RandomAccessFile r = new java.io.RandomAccessFile(f, "r");
            long n = Math.min(r.length(), 120000L);
            byte[] b = new byte[(int) n];
            r.seek(r.length() - n);
            r.readFully(b);
            r.close();
            Intent i = new Intent(Intent.ACTION_SEND);
            i.setType("text/plain");
            i.putExtra(Intent.EXTRA_SUBJECT, "The Wheelman log");
            i.putExtra(Intent.EXTRA_TEXT, new String(b, "UTF-8"));
            startActivity(Intent.createChooser(i, t("Compartilhar log", "Share log")));
        } catch (Exception e) {
            android.widget.Toast.makeText(this, "Erro/Error: " + e, android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private int dp(int v) { return (int) (v * getResources().getDisplayMetrics().density + 0.5f); }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setBackgroundColor(Color.rgb(18, 18, 18));
        root.setPadding(dp(24), dp(16), dp(24), dp(16));

        loadLang();
        title = new TextView(this);
        title.setText(t("DRIVER (recompilado)", "DRIVER (recompiled)"));
        title.setTextColor(Color.rgb(255, 190, 40));
        title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        root.addView(title);

        status = new TextView(this);
        status.setTextColor(Color.WHITE);
        status.setTextSize(15);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, dp(12), 0, dp(12));
        root.addView(status);

        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setVisibility(View.GONE);
        root.addView(bar, new LinearLayout.LayoutParams(dp(360), LinearLayout.LayoutParams.WRAP_CONTENT));

        pick = new Button(this);
        pick.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { pickIpa(); } });
        root.addView(pick, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        screen = new Button(this);
        loadMode();
        screen.setText(modeName(mode));
        screen.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { mode = (mode + 1) % 3; saveMode(); screen.setText(modeName(mode)); } });
        root.addView(screen, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        res = new Button(this);
        loadUp();
        res.setText(upn(upi));
        res.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { upi = (upi + 1) % UPS.length; saveUp(); res.setText(upn(upi)); } });
        root.addView(res, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        resetBtn = new Button(this);
        resetBtn.setText(t("Redefinir opções do jogo (idioma)", "Reset game options (language)"));
        resetBtn.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            File c = new File(new File(getExternalFilesDir(null), "Documents"), "config.dat");
            boolean ok = !c.exists() || c.delete();
            android.widget.Toast.makeText(LauncherActivity.this, ok ? t("Pronto: o jogo vai perguntar o idioma na próxima vez.", "Done: the game will ask for the language next time.") : t("Não foi possível apagar.", "Could not delete."), android.widget.Toast.LENGTH_LONG).show();
        } });
        root.addView(resetBtn, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        logBtn = new Button(this);
        logBtn.setText(t("Compartilhar log do jogo", "Share game log"));
        logBtn.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { shareLog(); } });
        root.addView(logBtn, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        lang = new Button(this);
        lang.setText(t("Idioma: Português (toque p/ English)", "Language: English (tap for Português)"));
        lang.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { en = !en; saveLang(); applyLang(); } });
        root.addView(lang, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        play = new Button(this);
        play.setText(t("JOGAR", "PLAY"));
        play.setTextSize(20);
        play.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { startGame(); } });
        root.addView(play, new LinearLayout.LayoutParams(dp(300), LinearLayout.LayoutParams.WRAP_CONTENT));

        android.widget.ScrollView sv = new android.widget.ScrollView(this);
        sv.setFillViewport(true);
        sv.setBackgroundColor(Color.rgb(18, 18, 18));
        sv.addView(root, new android.widget.FrameLayout.LayoutParams(android.widget.FrameLayout.LayoutParams.MATCH_PARENT, android.widget.FrameLayout.LayoutParams.WRAP_CONTENT));
        setContentView(sv);
        refresh();
    }

    private void refresh() {
        boolean r = ready();
        pick.setText(r ? t("Escolher outro Driver.ipa", "Choose another Driver.ipa") : t("Selecionar Driver.ipa", "Select Driver.ipa"));
        pick.setEnabled(!busy);
        play.setEnabled(r && !busy);
        if (!busy) {
            status.setText(r ? t("Pronto! Toque em JOGAR.\n(Para trocar os dados, selecione o IPA de novo.)", "Ready! Tap PLAY.\n(To replace the data, select the IPA again.)")
                             : t("Selecione o arquivo Driver.ipa (iOS) para instalar os dados do jogo.\nA descompactacao e automatica (~600 MB).", "Select the Driver.ipa (iOS) file to install the game data.\nExtraction is automatic (~600 MB)."));
            bar.setVisibility(View.GONE);
        }
    }

    private void pickIpa() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        startActivityForResult(i, REQ_PICK);
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req == REQ_PICK && res == RESULT_OK && data != null && data.getData() != null) {
            final Uri u = data.getData();
            busy = true;
            bar.setVisibility(View.VISIBLE);
            bar.setProgress(0);
            pick.setEnabled(false);
            play.setEnabled(false);
            status.setText(t("Descompactando...", "Extracting..."));
            new Thread(new Runnable() { public void run() { extract(u); } }).start();
        }
    }

    private void startGame() {
        if (!ready()) { refresh(); return; }
        startActivity(new Intent(this, GameActivity.class));
    }

    private long sizeOf(Uri u) {
        Cursor c = null;
        try {
            c = getContentResolver().query(u, null, null, null, null);
            if (c != null && c.moveToFirst()) {
                int ix = c.getColumnIndex(OpenableColumns.SIZE);
                if (ix >= 0 && !c.isNull(ix)) return c.getLong(ix);
            }
        } catch (Exception e) { /* ignora */ } finally { if (c != null) c.close(); }
        return 0;
    }

    private static class Counting extends FilterInputStream {
        long count;
        Counting(InputStream in) { super(in); }
        @Override public int read() throws IOException { int r = super.read(); if (r >= 0) count++; return r; }
        @Override public int read(byte[] b, int o, int l) throws IOException { int r = super.read(b, o, l); if (r > 0) count += r; return r; }
    }

    private static void deleteTree(File f) {
        File[] k = f.listFiles();
        if (k != null) for (File x : k) deleteTree(x);
        f.delete();
    }

    private void ui(final String msg, final int prog) {
        runOnUiThread(new Runnable() { public void run() { if (msg != null) status.setText(msg); if (prog >= 0) bar.setProgress(prog); } });
    }

    private void extract(Uri uri) {
        String err = null;
        try {
            long total = sizeOf(uri);
            File base = getExternalFilesDir(null);
            File tmp = new File(base, "Driver.app.tmp");
            deleteTree(tmp);
            tmp.mkdirs();
            String tmpCanon = tmp.getCanonicalPath() + File.separator;
            InputStream raw = getContentResolver().openInputStream(uri);
            if (raw == null) throw new IOException("nao foi possivel abrir o arquivo");
            Counting cnt = new Counting(new BufferedInputStream(raw, 1 << 16));
            ZipInputStream zin = new ZipInputStream(cnt);
            byte[] buf = new byte[1 << 16];
            int files = 0;
            long last = 0;
            ZipEntry e;
            while ((e = zin.getNextEntry()) != null) {
                String n = e.getName();
                if (!n.startsWith("Payload/")) continue;
                int s = n.indexOf(".app/");
                if (s < 0) continue;
                String rel = n.substring(s + 5);
                if (rel.length() == 0) continue;
                File out = new File(tmp, rel);
                if (!out.getCanonicalPath().startsWith(tmpCanon)) continue;   /* protecao contra caminhos maliciosos */
                if (e.isDirectory()) { out.mkdirs(); continue; }
                File par = out.getParentFile();
                if (par != null) par.mkdirs();
                FileOutputStream fo = new FileOutputStream(out);
                try {
                    int r;
                    while ((r = zin.read(buf)) > 0) {
                        fo.write(buf, 0, r);
                        long now = System.currentTimeMillis();
                        if (now - last > 300) {
                            last = now;
                            ui(t("Descompactando... ", "Extracting... ") + files + t(" arquivos", " files"), total > 0 ? (int) (1000L * cnt.count / total) : -1);
                        }
                    }
                } finally { fo.close(); }
                files++;
            }
            zin.close();
            File bin = new File(tmp, "Driver");
            if (!bin.isFile()) throw new IOException("Esse arquivo nao parece um IPA do Driver (sem Payload/*.app/Driver).");
            if (EXPECTED != 0 && bin.length() != EXPECTED)
                throw new IOException("Binario diferente do usado na recompilacao (" + bin.length() + " bytes, esperado " + EXPECTED + "). Use o mesmo IPA da fase 1.");
            File dst = appDir();
            deleteTree(dst);
            if (!tmp.renameTo(dst)) throw new IOException("nao foi possivel mover os arquivos para " + dst);
        } catch (Throwable t) {
            err = String.valueOf(t.getMessage() != null ? t.getMessage() : t.toString());
        }
        final String fe = err;
        runOnUiThread(new Runnable() {
            public void run() {
                busy = false;
                refresh();
                if (fe != null) status.setText(t("Erro: ", "Error: ") + fe);
            }
        });
    }
}
'''


def gen(work, out, abis=('arm64-v8a', 'x86_64')):
    lift = os.path.join(work, 'lift')
    if not os.path.isfile(os.path.join(lift, 'loader_data.c')) or not glob.glob(os.path.join(lift, 'gen_*.c')):
        die('nao achei %s/gen_*.c e loader_data.c. Rode a fase 1 (build_windows.bat) primeiro.' % lift)
    out = os.path.abspath(out)
    cm = os.path.join(out, 'app', 'src', 'main', 'cpp', 'CMakeLists.txt')
    write(cm, '''cmake_minimum_required(VERSION 3.18)
project(driver C)
set(CMAKE_C_STANDARD 11)
set(RT "%s")
set(LIFT "%s")
file(GLOB GEN_SRC "${LIFT}/*.c")
set(RT_SRC
  ${RT}/loader.c ${RT}/main_host.c ${RT}/mem.c ${RT}/objc.c ${RT}/pvrtc.c ${RT}/shims_cxx.c ${RT}/shims_gl.c
  ${RT}/shims_libc.c ${RT}/shims_objc.c ${RT}/shims_sys.c ${RT}/zlib_shim.c ${RT}/audio.c ${RT}/video.c
  ${RT}/audio_android.c ${RT}/display_android.c ${RT}/android_main.c)
set(GLUE "${CMAKE_ANDROID_NDK}/sources/android/native_app_glue")
add_library(driver SHARED ${GEN_SRC} ${RT_SRC} ${GLUE}/android_native_app_glue.c)
target_include_directories(driver PRIVATE ${LIFT} ${RT} ${GLUE})
target_compile_definitions(driver PRIVATE RT_ANDROID RT_DISPLAY RT_REAL_GL _GNU_SOURCE)
target_compile_options(driver PRIVATE -O2 -w -fno-strict-aliasing -fno-delete-null-pointer-checks)
target_link_libraries(driver android log EGL GLESv1_CM OpenSLES mediandk m)
# o glue precisa exportar ANativeActivity_onCreate
set_target_properties(driver PROPERTIES LINK_FLAGS "-Wl,-u,ANativeActivity_onCreate -Wl,--no-undefined")
''' % (fwd(RT), fwd(lift)))
    write(os.path.join(out, 'settings.gradle'), "pluginManagement { repositories { google(); mavenCentral(); gradlePluginPortal() } }\n"
          "dependencyResolutionManagement { repositories { google(); mavenCentral() } }\nrootProject.name = 'DriverRecomp'\ninclude ':app'\n")
    write(os.path.join(out, 'build.gradle'), "plugins { id 'com.android.application' version '8.5.2' apply false }\n")
    write(os.path.join(out, 'gradle.properties'), "org.gradle.jvmargs=-Xmx3g\nandroid.useAndroidX=false\nandroid.nonTransitiveRClass=true\n")
    write(os.path.join(out, 'gradle', 'wrapper', 'gradle-wrapper.properties'),
          "distributionBase=GRADLE_USER_HOME\ndistributionPath=wrapper/dists\n"
          "distributionUrl=https\\://services.gradle.org/distributions/gradle-8.7-bin.zip\nzipStoreBase=GRADLE_USER_HOME\nzipStorePath=wrapper/dists\n")
    write(os.path.join(out, 'app', 'build.gradle'), '''plugins { id 'com.android.application' }
android {
    namespace '%s'
    compileSdk 34
    defaultConfig {
        applicationId '%s'
        minSdk 24
        targetSdk 34
        versionCode 1
        versionName '1.0'
        ndk { abiFilters %s }
        externalNativeBuild { cmake { arguments '-DANDROID_STL=none' } }
    }
    externalNativeBuild { cmake { path 'src/main/cpp/CMakeLists.txt'; version '3.22.1' } }
    buildTypes { release { minifyEnabled false; signingConfig signingConfigs.debug } }
    packagingOptions { jniLibs { useLegacyPackaging true } }
}
''' % (PKG, PKG, ', '.join("'%s'" % x for x in abis)))
    expected = 0
    for c in (os.path.join(work, 'ipa', 'Payload', 'Driver.app', 'Driver'), os.path.join(work, 'Payload', 'Driver.app', 'Driver')):
        if os.path.isfile(c):
            expected = os.path.getsize(c)
            break
    write(os.path.join(out, 'app', 'src', 'main', 'java', 'com', 'driver', 'recomp', 'LauncherActivity.java'),
          JAVA_SRC.replace('__EXPECTED__', str(expected)))
    write(os.path.join(out, 'app', 'src', 'main', 'java', 'com', 'driver', 'recomp', 'GameActivity.java'), GAME_SRC)
    icon_attr = ' android:icon="@mipmap/ic_launcher"' if make_icon(work, out) else ''
    write(os.path.join(out, 'app', 'src', 'main', 'AndroidManifest.xml'), '''<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android">
    <uses-feature android:glEsVersion="0x00010001" android:required="true" />
    <application android:label="Driver (recompilado)" android:hasCode="true" android:allowBackup="false" android:largeHeap="true"%s>
        <activity android:name=".LauncherActivity" android:exported="true"
            android:configChanges="orientation|keyboardHidden|screenSize|screenLayout|smallestScreenSize|uiMode"
            android:screenOrientation="sensorLandscape"
            android:theme="@android:style/Theme.DeviceDefault.NoActionBar">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
        <activity android:name=".GameActivity" android:process=":game" android:exported="false"
            android:configChanges="orientation|keyboardHidden|keyboard|screenSize|screenLayout|smallestScreenSize|uiMode|navigation"
            android:screenOrientation="sensorLandscape" android:launchMode="singleTask"
            android:theme="@android:style/Theme.NoTitleBar.Fullscreen">
            <meta-data android:name="android.app.lib_name" android:value="driver" />
        </activity>
    </application>
</manifest>
''' % icon_attr)
    sdk = sdk_dir()
    if sdk:
        write(os.path.join(out, 'local.properties'), 'sdk.dir=%s\n' % sdk.replace('\\', '/').replace(':', '\\:'))
    say('projeto gerado em ' + out)
    return out


def cgbi_to_png(data):
    """Converte PNG "crushed" da Apple (CgBI: BGRA, alfa pre-multiplicado, deflate cru) em PNG normal. Retorna bytes ou None."""
    import struct, zlib
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        return None
    pos, chunks, ihdr, idat, cg = 8, [], None, b'', False
    while pos + 8 <= len(data):
        ln, ty = struct.unpack('>I4s', data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
        if ty == b'CgBI':
            cg = True
        elif ty == b'IHDR':
            ihdr = body
        elif ty == b'IDAT':
            idat += body
        elif ty == b'IEND':
            break
    if not cg or not ihdr:
        return data
    w, h, bd, ct = struct.unpack('>IIBB', ihdr[:10])
    if bd != 8 or ct != 6:
        return None
    raw = zlib.decompressobj(-15).decompress(idat)
    bpp, stride = 4, w * 4
    out, prev = bytearray(), bytearray(stride)
    p = 0
    for _ in range(h):
        f = raw[p]; line = bytearray(raw[p + 1:p + 1 + stride]); p += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        prev = line
        row = bytearray(stride)
        for x in range(w):
            B, G, R, A = line[x * 4:x * 4 + 4]
            if A and A != 255:
                R, G, B = min(255, R * 255 // A), min(255, G * 255 // A), min(255, B * 255 // A)
            row[x * 4:x * 4 + 4] = bytes((R, G, B, A))
        out += b'\x00' + row

    def chunk(t, b):
        return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', ihdr) + chunk(b'IDAT', zlib.compress(bytes(out), 9)) + chunk(b'IEND', b'')


def make_icon(work, out):
    """Usa o icone do jogo (iTunesArtwork 512px ou icon.png) como icone do app. Retorna True se criou."""
    res = os.path.join(out, 'app', 'src', 'main', 'res', 'mipmap-nodpi')
    for old in glob.glob(os.path.join(res, 'ic_launcher.*')):
        os.remove(old)
    os.makedirs(res, exist_ok=True)
    for c in (os.path.join(work, 'ipa', 'iTunesArtwork'), os.path.join(work, 'iTunesArtwork')):
        if os.path.isfile(c):
            d = open(c, 'rb').read()
            ext = 'png' if d[:4] == b'\x89PNG' else 'jpg'
            if ext == 'png':
                d = cgbi_to_png(d) or d
            open(os.path.join(res, 'ic_launcher.' + ext), 'wb').write(d)
            return True
    for c in (os.path.join(work, 'ipa', 'Payload', 'Driver.app', 'icon.png'), os.path.join(work, 'Payload', 'Driver.app', 'icon.png')):
        if os.path.isfile(c):
            try:
                d = cgbi_to_png(open(c, 'rb').read())
            except Exception:
                d = None
            if d:
                open(os.path.join(res, 'ic_launcher.png'), 'wb').write(d)
                return True
    return False


GRADLE_VER = '8.7'


def ensure_gradle():
    """gradle do PATH, ou baixa o Gradle %s para tools/.cache (so precisa de internet)."""
    g = shutil.which('gradle')
    if g:
        return g
    cache = os.path.join(HERE, '.cache')
    exe = os.path.join(cache, 'gradle-' + GRADLE_VER, 'bin', 'gradle.bat' if os.name == 'nt' else 'gradle')
    if os.path.isfile(exe):
        return exe
    import urllib.request, zipfile
    os.makedirs(cache, exist_ok=True)
    z = os.path.join(cache, 'gradle.zip')
    say('baixando Gradle %s (~130 MB, so na primeira vez)' % GRADLE_VER)
    urllib.request.urlretrieve('https://services.gradle.org/distributions/gradle-%s-bin.zip' % GRADLE_VER, z)
    with zipfile.ZipFile(z) as zf:
        zf.extractall(cache)
    os.remove(z)
    if os.name != 'nt':
        os.chmod(exe, 0o755)
    return exe


def find_java():
    if os.environ.get('JAVA_HOME') and os.path.isdir(os.environ['JAVA_HOME']):
        return os.environ['JAVA_HOME']
    for p in (r'C:\Program Files\Android\Android Studio\jbr', r'C:\Program Files\Android\Android Studio1\jbr',
              os.path.expandvars(r'%LOCALAPPDATA%\Programs\Android Studio\jbr'), '/Applications/Android Studio.app/Contents/jbr/Contents/Home',
              '/opt/android-studio/jbr'):
        if os.path.isdir(p):
            return p
    return None


def accept_licenses():
    sdk = sdk_dir()
    if not sdk:
        return
    for sm in glob.glob(os.path.join(sdk, 'cmdline-tools', '*', 'bin', 'sdkmanager.bat' if os.name == 'nt' else 'sdkmanager')):
        say('aceitando licencas do Android SDK')
        try:
            subprocess.run([sm, '--licenses'], input='y\n' * 60, text=True, capture_output=True, shell=os.name == 'nt',
                           env=dict(os.environ, **({'JAVA_HOME': find_java()} if find_java() else {})))
        except Exception as e:
            say('aviso: licencas: %s' % e)
        return
    say('aviso: cmdline-tools do SDK nao encontrado; se o Gradle reclamar de licencas, instale "Android SDK Command-line Tools" no SDK Manager.')


def gradle_cmd(out):
    bat = os.name == 'nt'
    w = os.path.join(out, 'gradlew.bat' if bat else 'gradlew')
    if os.path.isfile(w):
        return [w]
    try:
        return [ensure_gradle()]
    except Exception as e:
        say('nao consegui baixar o Gradle: %s' % e)
        return None


def build(out):
    cmd = gradle_cmd(out)
    if not cmd:
        die('sem Gradle. Abra %s no Android Studio e use Build > Build APK.' % out)
    env = dict(os.environ)
    jh = find_java()
    if jh:
        env['JAVA_HOME'] = jh
        env['PATH'] = os.path.join(jh, 'bin') + os.pathsep + env.get('PATH', '')
    else:
        say('aviso: JDK nao encontrado (instale o Android Studio ou o JDK 17).')
    accept_licenses()
    logp = os.path.join(out, 'build_log.txt')
    lines = []
    p = subprocess.Popen(cmd + ['assembleDebug', '--no-daemon', '--console=plain'], cwd=out, shell=os.name == 'nt', env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    with open(logp, 'w', encoding='utf-8') as lf:
        for ln in p.stdout:
            lf.write(ln); lines.append(ln.rstrip('\n'))
            if len(lines) % 20 == 0 or 'error' in ln.lower() or 'FAIL' in ln:
                print(ln.rstrip('\n'), flush=True)
    p.wait()
    if p.returncode:
        import re
        key = re.compile(r'error|undefined|What went wrong|Execution failed|FAILED|not found|licen', re.I)
        hits = [l for l in lines if key.search(l)]
        print('\n===== RESUMO DOS ERROS (cole isto para mim) =====')
        print('\n'.join(hits[:60]))
        print('===== log completo: %s =====' % logp)
        die('gradle falhou.')
    apk = os.path.join(out, 'app', 'build', 'outputs', 'apk', 'debug', 'app-debug.apk')
    say('APK: ' + apk)
    return apk


def adb():
    p = shutil.which('adb')
    if p:
        return p
    sdk = sdk_dir()
    if sdk:
        q = os.path.join(sdk, 'platform-tools', 'adb.exe' if os.name == 'nt' else 'adb')
        if os.path.isfile(q):
            return q
    die('adb nao encontrado (instale platform-tools do Android SDK).')


def install(work, out):
    apk = os.path.join(out, 'app', 'build', 'outputs', 'apk', 'debug', 'app-debug.apk')
    if not os.path.isfile(apk):
        die('APK nao existe; rode "build" antes.')
    a = adb()
    subprocess.run([a, 'install', '-r', apk], check=True)
    app = None
    for c in (os.path.join(work, 'ipa', 'Payload', 'Driver.app'), os.path.join(work, 'Payload', 'Driver.app')):
        if os.path.isdir(c):
            app = c
            break
    if not app:
        die('nao achei Driver.app em %s' % work)
    dst = '/sdcard/Android/data/%s/files/' % PKG
    subprocess.run([a, 'shell', 'mkdir', '-p', dst], check=True)
    say('copiando Driver.app (~600 MB) para o aparelho; pode levar alguns minutos')
    subprocess.run([a, 'push', app, dst], check=True)
    say('pronto: abra "Driver (recompilado)" no aparelho. Logs: adb logcat -s driver')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('cmd', choices=['gen', 'build', 'install'])
    ap.add_argument('-w', '--work', default=os.path.join(HERE, '..', 'saida'))
    ap.add_argument('-o', '--out', default=None)
    ap.add_argument('--abi', default='arm64-v8a,x86_64', help='ABIs separadas por virgula (so arm64-v8a compila mais rapido)')
    a = ap.parse_args()
    work = os.path.abspath(a.work)
    out = os.path.abspath(a.out or os.path.join(work, 'android'))
    abis = tuple(x.strip() for x in a.abi.split(',') if x.strip())
    if a.cmd == 'gen':
        gen(work, out, abis)
    elif a.cmd == 'build':
        gen(work, out, abis)
        build(out)
    else:
        install(work, out)


if __name__ == '__main__':
    main()
