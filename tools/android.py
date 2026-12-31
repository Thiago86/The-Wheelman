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

    static final int REQ_EXPORT = 43, REQ_IMPORT = 44;
    static final int YEL = Color.rgb(249, 180, 20), BLU = Color.rgb(111, 184, 230);
    private TextView status;
    private ProgressBar bar;
    private LinearLayout sbox;
    private TextView pick, play, screenVal, resVal, screenLbl, resLbl, expBtn, impBtn, logBtn, carVal, carLbl;
    private final TextView[] langBtn = new TextView[3];
    private int upi, mode, cari, L;   /* L: 0 = EN, 1 = BR (portugues), 2 = ES */
    private static final int[] UPS = {1, 2, 3, 4, 6, 8};
    private static final String[] UPV = {"1x (original)", "2x", "3x", "4x", "6x", "8x (~4K)"};
    private static final String[][] MODEN = {{"Original 3:2", "Original 3:2", "Original 3:2"}, {"Widescreen 16:9", "Widescreen 16:9", "Panorámica 16:9"}, {"Esticar", "Stretch", "Estirar"}};
    private static final int[] CARID = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17};   /* o 15 (Jaguar) nao tem modelo no jogo: fica invisivel */
    private static final String[] CARN = {"Buick Skylark", "Dodge Ram", "Buick Regal", "Ford Fairlane", "Charger", "Gran Torino", "Chevy Nova", "Cadillac (marrom)", "Pontiac LeMans", "Chevy Chevelle", "St. Regis (policia)", "Grand Prix", "Camaro 1974", "Monarch (taxi)", "Cadillac (preto)", "Ferrari 250 GT", "Thunderbird"};
    private String carName() { return cari == 0 ? t("Original do jogo", "Game default", "Original del juego") : CARID[cari - 1] + " - " + CARN[cari - 1]; }
    private File carFile() { return new File(getExternalFilesDir(null), "car.txt"); }
    private void loadCar() {
        cari = 0;
        try { java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(carFile())); int m = Integer.parseInt(r.readLine().trim()); r.close(); for (int k = 0; k < CARID.length; k++) if (CARID[k] == m) cari = k + 1; }
        catch (Exception e) { cari = 0; }
    }
    private void saveCar() {
        try { FileOutputStream o = new FileOutputStream(carFile()); o.write(String.valueOf(cari == 0 ? -1 : CARID[cari - 1]).getBytes()); o.close(); } catch (Exception e) { /* ignora */ }
    }
    private String t(String pt, String e) { return t(pt, e, e); }
    private String t(String pt, String e, String es) { return L == 1 ? pt : L == 2 ? es : e; }
    private String modeName(int i) { return t(MODEN[i][0], MODEN[i][1], MODEN[i][2]); }
    private File langFile() { return new File(getExternalFilesDir(null), "lang.txt"); }
    private void loadLang() {
        try { java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(langFile())); String s = r.readLine().trim(); r.close(); L = "pt".equals(s) ? 1 : "es".equals(s) ? 2 : 0; }
        catch (Exception e) { String lg = java.util.Locale.getDefault().getLanguage(); L = lg.equals("pt") ? 1 : lg.equals("es") ? 2 : 0; }
    }
    private void saveLang() {
        try { FileOutputStream o = new FileOutputStream(langFile()); o.write((L == 1 ? "pt" : L == 2 ? "es" : "en").getBytes()); o.close(); } catch (Exception e) { /* ignora */ }
    }
    private void applyLang() {
        for (int i = 0; i < 3; i++) langBtn[i].setTextColor(i == L ? YEL : Color.WHITE);
        play.setText(t("JOGAR", "PLAY", "JUGAR"));
        pick.setText(t("Escolher IPA do Driver", "Choose Driver IPA", "Elegir IPA de Driver"));
        screenLbl.setText(t("TELA", "SCREEN", "PANTALLA"));
        screenVal.setText(modeName(mode));
        resLbl.setText(t("RESOLUÇÃO", "RESOLUTION", "RESOLUCIÓN"));
        resVal.setText(UPV[upi]);
        carLbl.setText(t("CARRO (TAKE A RIDE)", "CAR (TAKE A RIDE)", "COCHE (TAKE A RIDE)"));
        carVal.setText(carName());
        expBtn.setText(t("Exportar save", "Export save", "Exportar partida"));
        impBtn.setText(t("Importar save", "Import save", "Importar partida"));
        logBtn.setText(t("Compartilhar log", "Share log", "Compartir registro"));
        refresh();
    }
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

    private String tail(File f, long max) throws IOException {
        java.io.RandomAccessFile r = new java.io.RandomAccessFile(f, "r");
        long n = Math.min(r.length(), max);
        byte[] b = new byte[(int) n];
        r.seek(r.length() - n);
        r.readFully(b);
        r.close();
        return new String(b, "UTF-8");
    }

    private void shareLog() {
        File f = new File(getExternalFilesDir(null), "driver_log.txt");
        if (!f.exists()) { android.widget.Toast.makeText(this, t("Ainda não há log: abra o jogo primeiro.", "No log yet: run the game first.", "Aún no hay registro: abre el juego primero."), android.widget.Toast.LENGTH_LONG).show(); return; }
        try {
            StringBuilder sb = new StringBuilder();
            File pf = new File(getExternalFilesDir(null), "driver_log_prev.txt");
            if (pf.exists()) { sb.append("===== PREVIOUS RUN =====\n").append(tail(pf, 60000L)).append("\n===== LAST RUN =====\n"); }
            sb.append(tail(f, pf.exists() ? 60000L : 120000L));
            Intent i = new Intent(Intent.ACTION_SEND);
            i.setType("text/plain");
            i.putExtra(Intent.EXTRA_SUBJECT, "The Wheelman log");
            i.putExtra(Intent.EXTRA_TEXT, sb.toString());
            startActivity(Intent.createChooser(i, t("Compartilhar log", "Share log", "Compartir registro")));
        } catch (Exception e) {
            android.widget.Toast.makeText(this, "Erro/Error: " + e, android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private int dp(int v) { return (int) (v * getResources().getDisplayMetrics().density + 0.5f); }

    /** texto com contorno escuro sutil: a sombra sem deslocamento e desenhada 3x, formando um halo fino ao redor das letras */
    static class HaloTextView extends TextView {
        HaloTextView(android.content.Context c) { super(c); }
        @Override protected void onDraw(android.graphics.Canvas cv) { super.onDraw(cv); super.onDraw(cv); super.onDraw(cv); }
    }

    private TextView tv(float sp, int color, boolean bold) {
        TextView v = new HaloTextView(this);
        v.setTextSize(sp);
        v.setTextColor(color);
        v.setTypeface(android.graphics.Typeface.create("sans-serif-condensed", bold ? android.graphics.Typeface.BOLD : android.graphics.Typeface.NORMAL));
        v.setShadowLayer(dp(2), 0, 0, Color.BLACK);
        v.setGravity(Gravity.CENTER_VERTICAL | Gravity.END);
        return v;
    }

    private TextView action(float sp, int color, boolean bold, View.OnClickListener l) {
        TextView v = tv(sp, color, bold);
        v.setMinHeight(dp(48));
        v.setPadding(dp(10), 0, dp(10), 0);
        v.setClickable(true);
        v.setOnClickListener(l);
        return v;
    }

    private LinearLayout selector(TextView lbl, TextView val, View.OnClickListener prev, View.OnClickListener next) {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL | Gravity.END);
        r.addView(lbl);
        TextView a = action(24, YEL, true, prev);
        a.setText("\u25C4");
        a.setGravity(Gravity.CENTER);
        a.setMinWidth(dp(44));
        r.addView(a);
        val.setGravity(Gravity.CENTER);
        r.addView(val, new LinearLayout.LayoutParams(dp(210), LinearLayout.LayoutParams.WRAP_CONTENT));
        TextView c = action(24, YEL, true, next);
        c.setText("\u25BA");
        c.setGravity(Gravity.CENTER);
        c.setMinWidth(dp(44));
        r.addView(c);
        return r;
    }

    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }
    @Override public void onWindowFocusChanged(boolean f) { super.onWindowFocusChanged(f); if (f) hideBars(); }

    /* parallax: o fundo desliza com a inclinacao do celular (mais uma deriva lenta mesmo parado) e o menu desliza ao contrario, em menor escala */
    private android.widget.ImageView bgView;
    private View fgView, langView;
    private android.hardware.SensorManager sm;
    private float tgx, tgy, cx, cy, nx0, ny0; private boolean haveNeutral, running;
    private final android.hardware.SensorEventListener tiltL = new android.hardware.SensorEventListener() {
        public void onAccuracyChanged(android.hardware.Sensor s, int a) { }
        public void onSensorChanged(android.hardware.SensorEvent e) {
            float ax = e.values[0], ay = e.values[1], sx, sy;
            int r = getWindowManager().getDefaultDisplay().getRotation();
            if (r == android.view.Surface.ROTATION_90) { sx = ay; sy = -ax; }
            else if (r == android.view.Surface.ROTATION_270) { sx = -ay; sy = ax; }
            else if (r == android.view.Surface.ROTATION_180) { sx = -ax; sy = -ay; }
            else { sx = ax; sy = ay; }
            if (!haveNeutral) { nx0 = sx; ny0 = sy; haveNeutral = true; }
            nx0 += (sx - nx0) * 0.008f; ny0 += (sy - ny0) * 0.008f;   /* o ponto neutro acompanha devagar como voce segura o celular */
            tgx = Math.max(-1f, Math.min(1f, (sx - nx0) / 4.2f));
            tgy = Math.max(-1f, Math.min(1f, (sy - ny0) / 4.2f));
        }
    };
    private final android.view.Choreographer.FrameCallback frameCb = new android.view.Choreographer.FrameCallback() {
        public void doFrame(long ns) {
            if (!running) return;
            cx += (tgx - cx) * 0.16f; cy += (tgy - cy) * 0.16f;
            double t = ns / 1e9, w = 2 * Math.PI / 9.0;
            float ox = Math.max(-1.15f, Math.min(1.15f, cx + (float) Math.sin(t * w) * 0.14f));
            float oy = Math.max(-1.15f, Math.min(1.15f, cy + (float) Math.cos(t * w * 0.85) * 0.10f));
            applyParallax(ox, oy);
            android.view.Choreographer.getInstance().postFrameCallback(this);
        }
    };
    private void applyParallax(float ox, float oy) {
        float d = getResources().getDisplayMetrics().density;
        float axp = 34 * d, ayp = 20 * d;
        android.widget.ImageView b = bgView;
        if (b != null && b.getDrawable() != null && b.getWidth() > 0 && b.getHeight() > 0) {
            int vw = b.getWidth(), vh = b.getHeight(), iw = b.getDrawable().getIntrinsicWidth(), ih = b.getDrawable().getIntrinsicHeight();
            if (iw > 0 && ih > 0) {
                /* a arte (1784x848) tem o logo e o carro no centro (x ~890, y ~465): enquadra ~700 px de altura em volta deles,
                 * entao nada importante e cortado; as bordas sobram para o parallax */
                float sc = Math.max(vh / 700f, Math.max(vw / 1700f, Math.max(vh / (float) ih, vw / (float) iw)));
                float tx0 = vw / 2f - 890f * sc * iw / 1784f, ty0 = vh / 2f - 465f * sc * ih / 848f;
                float tx = Math.max(vw - iw * sc, Math.min(0f, tx0 + ox * axp));
                float ty = Math.max(vh - ih * sc, Math.min(0f, ty0 + oy * ayp));
                android.graphics.Matrix m = new android.graphics.Matrix();
                m.setScale(sc, sc);
                m.postTranslate(tx, ty);
                b.setImageMatrix(m);
            }
        }
        if (fgView != null) { fgView.setTranslationX(-ox * 9 * d); fgView.setTranslationY(-oy * 5 * d); }
        if (langView != null) { langView.setTranslationX(-ox * 9 * d); langView.setTranslationY(-oy * 5 * d); }
    }
    @Override protected void onResume() {
        super.onResume();
        hideBars();
        try {
            sm = (android.hardware.SensorManager) getSystemService(SENSOR_SERVICE);
            android.hardware.Sensor a = sm.getDefaultSensor(android.hardware.Sensor.TYPE_ACCELEROMETER);
            if (a != null) { haveNeutral = false; sm.registerListener(tiltL, a, android.hardware.SensorManager.SENSOR_DELAY_GAME); }
        } catch (Exception e) { /* sem sensor: so a deriva lenta */ }
        running = true; android.view.Choreographer.getInstance().postFrameCallback(frameCb);
    }
    @Override protected void onPause() {
        super.onPause(); running = false;
        try { if (sm != null) sm.unregisterListener(tiltL); } catch (Exception e) { /* ignora */ }
    }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        loadLang();
        loadMode();
        loadUp();
        loadCar();
        android.widget.FrameLayout root = new android.widget.FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        android.widget.ImageView bg = new android.widget.ImageView(this);
        bg.setScaleType(android.widget.ImageView.ScaleType.MATRIX);
        bgView = bg;
        bg.setImageResource(R.drawable.cover);
        root.addView(bg, new android.widget.FrameLayout.LayoutParams(-1, -1));
        View shade = new View(this);
        shade.setBackground(new android.graphics.drawable.GradientDrawable(android.graphics.drawable.GradientDrawable.Orientation.LEFT_RIGHT, new int[]{0x00000000, 0x00000000, 0xB0000000}));
        root.addView(shade, new android.widget.FrameLayout.LayoutParams(-1, -1));

        android.widget.ScrollView sv = new android.widget.ScrollView(this);
        sv.setFillViewport(true);
        sv.setVerticalScrollBarEnabled(false);
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.END | Gravity.BOTTOM);
        col.setPadding(dp(16), dp(64), dp(28), dp(14));

        play = action(44, YEL, true, new View.OnClickListener() { public void onClick(View v) { startGame(); } });
        play.setLetterSpacing(0.08f);
        play.setMinHeight(dp(64));
        col.addView(play);
        pick = action(22, YEL, true, new View.OnClickListener() { public void onClick(View v) { pickIpa(); } });
        col.addView(pick);

        screenLbl = tv(14, BLU, true);
        screenVal = tv(22, Color.WHITE, true);
        col.addView(selector(screenLbl, screenVal,
            new View.OnClickListener() { public void onClick(View v) { mode = (mode + 2) % 3; saveMode(); screenVal.setText(modeName(mode)); } },
            new View.OnClickListener() { public void onClick(View v) { mode = (mode + 1) % 3; saveMode(); screenVal.setText(modeName(mode)); } }));
        resLbl = tv(14, BLU, true);
        resVal = tv(22, Color.WHITE, true);
        col.addView(selector(resLbl, resVal,
            new View.OnClickListener() { public void onClick(View v) { upi = (upi + UPS.length - 1) % UPS.length; saveUp(); resVal.setText(UPV[upi]); } },
            new View.OnClickListener() { public void onClick(View v) { upi = (upi + 1) % UPS.length; saveUp(); resVal.setText(UPV[upi]); } }));

        carLbl = tv(14, BLU, true);
        carVal = tv(22, Color.WHITE, true);
        col.addView(selector(carLbl, carVal,
            new View.OnClickListener() { public void onClick(View v) { cari = (cari + CARN.length) % (CARN.length + 1); saveCar(); carVal.setText(carName()); } },
            new View.OnClickListener() { public void onClick(View v) { cari = (cari + 1) % (CARN.length + 1); saveCar(); carVal.setText(carName()); } }));

        LinearLayout sv2 = new LinearLayout(this);
        sv2.setOrientation(LinearLayout.HORIZONTAL);
        sv2.setGravity(Gravity.END);
        expBtn = action(19, Color.WHITE, true, new View.OnClickListener() { public void onClick(View v) { exportSave(); } });
        impBtn = action(19, Color.WHITE, true, new View.OnClickListener() { public void onClick(View v) { importSave(); } });
        sv2.addView(expBtn);
        sv2.addView(impBtn);
        col.addView(sv2);
        logBtn = action(17, Color.rgb(212, 216, 224), false, new View.OnClickListener() { public void onClick(View v) { shareLog(); } });
        col.addView(logBtn);
        sv.addView(col, new android.widget.FrameLayout.LayoutParams(-1, -2));
        root.addView(sv, new android.widget.FrameLayout.LayoutParams(-1, -1));
        fgView = col;

        LinearLayout langs = new LinearLayout(this);
        langs.setOrientation(LinearLayout.HORIZONTAL);
        String[] codes = {"EN", "BR", "ES"};
        for (int i = 0; i < 3; i++) {
            final int k = i;
            langBtn[i] = action(22, Color.WHITE, true, new View.OnClickListener() { public void onClick(View v) { L = k; saveLang(); applyLang(); } });
            langBtn[i].setText(codes[i]);
            langBtn[i].setGravity(Gravity.CENTER);
            langBtn[i].setMinWidth(dp(52));
            langs.addView(langBtn[i]);
        }
        android.widget.FrameLayout.LayoutParams lp = new android.widget.FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.START);
        lp.setMargins(dp(16), dp(10), 0, 0);
        root.addView(langs, lp);
        langView = langs;

        sbox = new LinearLayout(this);
        sbox.setOrientation(LinearLayout.VERTICAL);
        status = tv(15, Color.WHITE, false);
        status.setGravity(Gravity.START);
        sbox.addView(status);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setVisibility(View.GONE);
        sbox.addView(bar, new LinearLayout.LayoutParams(-1, -2));
        android.widget.FrameLayout.LayoutParams sp = new android.widget.FrameLayout.LayoutParams(dp(340), -2, Gravity.BOTTOM | Gravity.START);
        sp.setMargins(dp(20), 0, 0, dp(16));
        root.addView(sbox, sp);

        if (android.os.Build.VERSION.SDK_INT >= 28) {
            android.view.WindowManager.LayoutParams wl = getWindow().getAttributes();
            wl.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(wl);
            final android.widget.ScrollView fsv = sv; final LinearLayout flangs = langs; final android.widget.FrameLayout.LayoutParams flp = lp;
            root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
                public android.view.WindowInsets onApplyWindowInsets(View v, android.view.WindowInsets ins) {
                    android.view.DisplayCutout dc = ins.getDisplayCutout();
                    if (dc != null) {
                        fsv.setPadding(dc.getSafeInsetLeft(), dc.getSafeInsetTop(), dc.getSafeInsetRight(), dc.getSafeInsetBottom());
                        flp.setMargins(dp(16) + dc.getSafeInsetLeft(), dp(10) + dc.getSafeInsetTop(), 0, 0);
                        flangs.setLayoutParams(flp);
                    }
                    return ins;
                }
            });
        }
        hideBars();
        getWindow().getDecorView().setOnSystemUiVisibilityChangeListener(new View.OnSystemUiVisibilityChangeListener() { public void onSystemUiVisibilityChange(int v) { hideBars(); } });
        setContentView(root);
        applyLang();
    }

    private void refresh() {
        boolean r = ready();
        play.setEnabled(r && !busy);
        play.setAlpha(r && !busy ? 1f : 0.4f);
        pick.setEnabled(!busy);
        pick.setAlpha(busy ? 0.4f : 1f);
        if (!busy) {
            status.setText(t("Selecione o Driver.ipa (iOS) para instalar os dados do jogo.\nA descompactação é automática (~600 MB).",
                             "Select the Driver.ipa (iOS) file to install the game data.\nExtraction is automatic (~600 MB).",
                             "Elige el Driver.ipa (iOS) para instalar los datos del juego.\nLa descompresión es automática (~600 MB)."));
            sbox.setVisibility(r ? View.GONE : View.VISIBLE);
            bar.setVisibility(View.GONE);
        }
    }

    private void toast(final String m) {
        runOnUiThread(new Runnable() { public void run() { android.widget.Toast.makeText(LauncherActivity.this, m, android.widget.Toast.LENGTH_LONG).show(); } });
    }

    private File docsDir() { return new File(getExternalFilesDir(null), "Documents"); }

    private void exportSave() {
        File d = docsDir();
        if (!d.isDirectory() || d.list() == null || d.list().length == 0) { toast(t("Ainda não há save: jogue primeiro.", "No save yet: play first.", "Aún no hay partida: juega primero.")); return; }
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("application/zip");
        i.putExtra(Intent.EXTRA_TITLE, "TheWheelman-save-" + new java.text.SimpleDateFormat("yyyyMMdd-HHmm", java.util.Locale.US).format(new java.util.Date()) + ".zip");
        startActivityForResult(i, REQ_EXPORT);
    }

    private void importSave() {
        new android.app.AlertDialog.Builder(this)
            .setMessage(t("Importar substitui os saves atuais do jogo. Continuar?", "Importing replaces the current game saves. Continue?", "Importar reemplaza las partidas actuales del juego. ¿Continuar?"))
            .setPositiveButton(android.R.string.ok, new android.content.DialogInterface.OnClickListener() { public void onClick(android.content.DialogInterface d, int w) {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                startActivityForResult(i, REQ_IMPORT);
            } })
            .setNegativeButton(android.R.string.cancel, null).show();
    }

    private int addTree(java.util.zip.ZipOutputStream z, File f, String name) throws IOException {
        if (f.getName().equals("audio_cache") || f.getName().endsWith(".tmp")) return 0;
        if (f.isDirectory()) {
            int n = 0;
            File[] k = f.listFiles();
            if (k != null) for (File x : k) n += addTree(z, x, name + "/" + x.getName());
            return n;
        }
        z.putNextEntry(new java.util.zip.ZipEntry(name));
        java.io.FileInputStream in = new java.io.FileInputStream(f);
        byte[] buf = new byte[65536];
        int r;
        while ((r = in.read(buf)) > 0) z.write(buf, 0, r);
        in.close();
        z.closeEntry();
        return 1;
    }

    private void doExport(final Uri u) {
        new Thread(new Runnable() { public void run() {
            try {
                java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(new java.io.BufferedOutputStream(getContentResolver().openOutputStream(u)));
                int n = addTree(z, docsDir(), "Documents");
                z.close();
                toast(t("Save exportado (", "Save exported (", "Partida exportada (") + n + t(" arquivos).", " files).", " archivos)."));
            } catch (Throwable e) { toast(t("Erro ao exportar: ", "Export error: ", "Error al exportar: ") + e); }
        } }).start();
    }

    private void doImport(final Uri u) {
        new Thread(new Runnable() { public void run() {
            try {
                File base = getExternalFilesDir(null);
                String root = base.getCanonicalPath() + "/Documents/";
                ZipInputStream z = new ZipInputStream(new BufferedInputStream(getContentResolver().openInputStream(u)));
                java.util.zip.ZipEntry e;
                int n = 0;
                byte[] buf = new byte[65536];
                while ((e = z.getNextEntry()) != null) {
                    String nm = e.getName();
                    if (e.isDirectory() || !nm.startsWith("Documents/") || nm.contains("audio_cache")) continue;
                    File out = new File(base, nm);
                    if (!out.getCanonicalPath().startsWith(root)) continue;
                    out.getParentFile().mkdirs();
                    FileOutputStream fo = new FileOutputStream(out);
                    int r;
                    while ((r = z.read(buf)) > 0) fo.write(buf, 0, r);
                    fo.close();
                    n++;
                }
                z.close();
                if (n == 0) toast(t("Esse arquivo não parece um save do The Wheelman.", "That file does not look like a The Wheelman save.", "Ese archivo no parece una partida de The Wheelman."));
                else toast(t("Save importado (", "Save imported (", "Partida importada (") + n + t(" arquivos).", " files).", " archivos)."));
            } catch (Throwable e) { toast(t("Erro ao importar: ", "Import error: ", "Error al importar: ") + e); }
        } }).start();
    }

    private void pickIpa() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        startActivityForResult(i, REQ_PICK);
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req == REQ_EXPORT && res == RESULT_OK && data != null && data.getData() != null) { doExport(data.getData()); return; }
        if (req == REQ_IMPORT && res == RESULT_OK && data != null && data.getData() != null) { doImport(data.getData()); return; }
        if (req == REQ_PICK && res == RESULT_OK && data != null && data.getData() != null) {
            final Uri u = data.getData();
            busy = true;
            sbox.setVisibility(View.VISIBLE);
            bar.setVisibility(View.VISIBLE);
            bar.setProgress(0);
            pick.setEnabled(false);
            play.setEnabled(false);
            status.setText(t("Descompactando...", "Extracting...", "Descomprimiendo..."));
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
                            ui(t("Descompactando... ", "Extracting... ", "Descomprimiendo... ") + files + t(" arquivos", " files", " archivos"), total > 0 ? (int) (1000L * cnt.count / total) : -1);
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
                if (fe != null) { sbox.setVisibility(View.VISIBLE); status.setText(t("Erro: ", "Error: ", "Error: ") + fe); }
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
    cov = os.path.join(out, 'app', 'src', 'main', 'res', 'drawable-nodpi')
    os.makedirs(cov, exist_ok=True)
    shutil.copyfile(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'launcher_cover.jpg'), os.path.join(cov, 'cover.jpg'))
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
