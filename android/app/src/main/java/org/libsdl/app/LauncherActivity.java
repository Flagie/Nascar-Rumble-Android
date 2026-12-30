package org.libsdl.app;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/** Menu awal: pilih disc, bahasa, lalu MAIN. */
public class LauncherActivity extends Activity {
    private static final int PICK = 1;
    private boolean importing, settings;
    private int tab;
    private static final int SAVE_OUT = 2, SAVE_IN = 3, LOG_OUT = 4, DBGLOG_OUT = 5;

    private static boolean hasGamepad() {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && (d.getSources() & android.view.InputDevice.SOURCE_GAMEPAD)
                    == android.view.InputDevice.SOURCE_GAMEPAD) return true;
        }
        return false;
    }

    /** Gamepad disambung atau dicabut: gambar ulang tab Kontrol. */
    private final android.hardware.input.InputManager.InputDeviceListener padListener =
            new android.hardware.input.InputManager.InputDeviceListener() {
                @Override public void onInputDeviceAdded(int id) { padChanged(); }
                @Override public void onInputDeviceRemoved(int id) { padChanged(); }
                @Override public void onInputDeviceChanged(int id) { }
            };

    private void padChanged() {
        if (settings && tab == 2) build();
    }

    @Override
    protected void onDestroy() {
        ((android.hardware.input.InputManager) getSystemService(INPUT_SERVICE))
                .unregisterInputDeviceListener(padListener);
        super.onDestroy();
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        ((android.hardware.input.InputManager) getSystemService(INPUT_SERVICE))
                .registerInputDeviceListener(padListener, null);
        android.view.WindowManager.LayoutParams lp = getWindow().getAttributes(); // pakai area kamera juga
        lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(lp);
        build();
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus && android.os.Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        if (focus) getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    private File discDir() {
        return new File(getFilesDir(), "disc");
    }

    private boolean hasDisc() {
        return new File(discDir(), "game.bin").length() > 0
                && new File(discDir(), "game.cue").exists();
    }

    private String t(String en, String id) {
        return RumbleUi.t(this, en, id);
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private static final int BG = Color.rgb(18, 18, 18), PANEL = Color.rgb(30, 30, 34);

    private TextView label(String s, float size, int color) {
        TextView v = new TextView(this);
        v.setText(s);
        v.setTextSize(size);
        v.setTextColor(color);
        return v;
    }

    private LinearLayout column() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        return c;
    }

    private LinearLayout.LayoutParams stacked(int width, int bottom) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(width, -2);
        p.bottomMargin = dp(bottom);
        return p;
    }

    private Button button(String s, boolean primary, Runnable action) {
        Button b = new Button(this);
        b.setText(s);
        RumbleUi.slant(b, primary);
        b.setEnabled(!importing);
        b.setOnClickListener(v -> action.run());
        return b;
    }

    private void menu(LinearLayout page, String s, boolean primary, Runnable action) {
        Button b = button(s, primary, action);
        b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        if (primary) b.setTextSize(24);
        page.addView(b, stacked(dp(320), 10));
    }

    private View checker() {
        return new View(this) {
            private final android.graphics.Paint p = new android.graphics.Paint();
            @Override
            protected void onDraw(android.graphics.Canvas c) {
                int s = Math.max(1, getHeight() / 2);
                for (int y = 0; y < 2; y++)
                    for (int x = 0; x * s < getWidth(); x++) {
                        p.setColor((x + y) % 2 == 0 ? Color.WHITE : Color.BLACK);
                        c.drawRect(x * s, y * s, (x + 1) * s, (y + 1) * s, p);
                    }
            }
        };
    }

    private void show(View body) {
        LinearLayout page = column();
        page.setBackgroundColor(BG);
        page.addView(checker(), new LinearLayout.LayoutParams(-1, dp(12)));
        page.addView(body, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(page);
    }

    private android.widget.ScrollView scroll(View child) {
        android.widget.ScrollView v = new android.widget.ScrollView(this);
        v.setFillViewport(true);
        v.addView(child);
        return v;
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "?";
        }
    }

    /** Satu baris membulat: nama di kiri, kontrol di kanan. */
    private LinearLayout row(LinearLayout rows, String name) {
        LinearLayout r = new LinearLayout(this);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setMinimumHeight(dp(52));
        r.setPadding(dp(18), dp(2), dp(8), dp(2));
        android.graphics.drawable.GradientDrawable shape = new android.graphics.drawable.GradientDrawable();
        shape.setColor(PANEL);
        shape.setCornerRadius(dp(8));
        r.setBackground(shape);
        r.addView(label(name, 16, Color.WHITE), new LinearLayout.LayoutParams(0, -2, 1));
        rows.addView(r, stacked(-1, 6));
        return r;
    }

    private void action(LinearLayout rows, String name, String text, Runnable run) {
        row(rows, name).addView(button(text, false, run), new LinearLayout.LayoutParams(dp(216), -2));
    }

    private Button arrow(String symbol, Runnable run) {
        Button b = new Button(this);
        b.setText(symbol);
        b.setTextSize(26);
        b.setTextColor(RumbleUi.ACCENT);
        b.setBackgroundColor(Color.TRANSPARENT);
        b.setPadding(0, 0, 0, 0);
        b.setOnClickListener(v -> run.run());
        return b;
    }

    private void option(LinearLayout rows, String name, String key, int def, String... values) {
        android.content.SharedPreferences p = getSharedPreferences("gfx", MODE_PRIVATE);
        int now = p.getInt(key, def);
        LinearLayout r = row(rows, name);
        r.addView(arrow("‹", () -> {
            p.edit().putInt(key, (now + values.length - 1) % values.length).commit();
            build();
        }), new LinearLayout.LayoutParams(dp(48), dp(48)));
        TextView v = label(values[now], 16, Color.WHITE);
        v.setGravity(Gravity.CENTER);
        r.addView(v, new LinearLayout.LayoutParams(dp(120), -2));
        r.addView(arrow("›", () -> {
            p.edit().putInt(key, (now + 1) % values.length).commit();
            build();
        }), new LinearLayout.LayoutParams(dp(48), dp(48)));
    }

    private void buildSettings() {
        LinearLayout page = column();
        page.setPadding(dp(48), dp(10), dp(48), dp(10));
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = label(t("SETTINGS", "PENGATURAN"), 22, RumbleUi.ACCENT);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD_ITALIC);
        header.addView(title, new LinearLayout.LayoutParams(0, -2, 1));
        header.addView(button(t("‹ Back", "‹ Kembali"), false, () -> { settings = false; build(); }));
        page.addView(header, stacked(-1, 8));

        LinearLayout tabs = column(), rows = column();
        String[] names = { t("Display", "Tampilan"), t("Graphics", "Grafis"), t("Controls", "Kontrol"),
                t("Mods", "Modifikasi"), "Data" };
        for (int i = 0; i < names.length; i++) {
            final int n = i;
            Button b = button(names[i], tab == i, () -> { tab = n; build(); });
            b.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            tabs.addView(b, stacked(-1, 6));
        }
        String off = t("Off", "Mati"), on = t("On", "Nyala");
        if (tab == 0) {
            action(rows, t("Language", "Bahasa"), t("English", "Indonesia"), () -> {
                RumbleUi.setIndonesian(this, !RumbleUi.indonesian(this));
                build();
            });
            option(rows, t("Resolution", "Resolusi"), "res", 2, "1x", "2x", "3x", "4x", "5x", "6x");
            option(rows, t("Aspect ratio", "Rasio layar"), "aspect", 1, "4:3", "16:9", "20:9", "21:9");
            option(rows, t("Stretch to screen", "Stretch penuh"), "stretch", 1, off, on);
            option(rows, t("Smooth scaling", "Gambar halus"), "smooth", 1, off, on);
            option(rows, t("FPS limit", "Batas FPS"), "fps", 1, "60 FPS", "30 FPS");
            option(rows, t("FPS", "FPS"), "info", 1, off, on);
        } else if (tab == 1) {
            option(rows, "Renderer", "gpu", 1, "CPU", "GPU (beta)");
            // Display API (Vulkan) hidden until a native Vulkan backend exists; OpenGL ES 3.2 is locked at 60 FPS.
            option(rows, t("Texture filter", "Filter tekstur"), "filter", 0, off, "1", "2");
            option(rows, "Anti-aliasing", "aa", 0, off, "2x", "4x");
            option(rows, "PGXP", "pgxp", 2, off, t("Full", "Penuh"), t("Light", "Ringan"));
            option(rows, t("PGXP range", "Jangkauan PGXP"), "pgxpfar", 3, t("All", "Semua"),
                    t("Far", "Jauh"), t("Medium", "Sedang"), t("Near", "Dekat"));
            option(rows, "True color", "color", 0, off, on);
            option(rows, "Dithering", "dither", 1, off, on);
        } else if (tab == 2) {
            if (hasGamepad()) { // hanya muncul kalau gamepad tersambung
                action(rows, t("Gamepad mapping", "Mapping gamepad"), t("Set", "Atur"),
                        () -> RumbleGamepadMapping.show(this));
                option(rows, t("Vibrate on gamepad press", "Getar saat tekan gamepad"), "padvibe", 0, off, on);
                option(rows, t("Gamepad analog sensitivity", "Sensitivitas analog gamepad"), "sens", 2,
                        t("Low", "Rendah"), t("Medium", "Sedang"), t("High", "Tinggi"), t("Max", "Maksimal"));
                option(rows, t("Swap A/B and X/Y", "Tukar A/B dan X/Y"), "swap", 0, off, on);
            }
            option(rows, t("Touch stick sensitivity", "Sensitivitas stik sentuh"), "tsens", 1,
                    t("Low", "Rendah"), t("Medium", "Sedang"), t("High", "Tinggi"), t("Max", "Maksimal"));
            String[] levels = { off, t("Light", "Ringan"), t("Medium", "Sedang"), t("Strong", "Kuat") };
            int now = RumbleTouchOverlay.hapticLevel(this);
            action(rows, t("Button vibration", "Getar tombol"), levels[now], () -> {
                RumbleTouchOverlay.setHapticLevel(this, (now + 1) % levels.length);
                RumbleTouchOverlay.buzz(this);
                build();
            });
        } else if (tab == 3) {
            option(rows, t("Widescreen race HUD", "HUD balapan widescreen"), "widehud", 1, off, on);
        } else {
            action(rows, "Save game", t("Export", "Ekspor"), () -> create(SAVE_OUT, "memcard1.mcd"));
            action(rows, "Save game", t("Import", "Impor"), this::confirmImport);
            action(rows, "Disc image", t("Replace", "Ganti"), this::pick);
            boolean logOn = getSharedPreferences("rumble", MODE_PRIVATE).getInt("debug_log", 0) != 0;
            action(rows, t("Debug log", "Log debug"), logOn ? on : off, () -> {
                getSharedPreferences("rumble", MODE_PRIVATE).edit().putInt("debug_log", logOn ? 0 : 1).apply();
                build();
            });
            if (logOn) {
                action(rows, t("Save log", "Simpan log"), t("Save", "Simpan"), () -> create(LOG_OUT, "nrengine.log"));
                action(rows, t("Save DebugKit log", "Simpan log DebugKit"), t("Save", "Simpan"), () -> create(DBGLOG_OUT, "debugkit.log"));
            }
        }
        LinearLayout body = new LinearLayout(this);
        body.addView(scroll(tabs), new LinearLayout.LayoutParams(dp(170), -1));
        LinearLayout.LayoutParams content = new LinearLayout.LayoutParams(0, -1, 1);
        content.leftMargin = dp(16);
        body.addView(scroll(rows), content);
        page.addView(body, new LinearLayout.LayoutParams(-1, 0, 1));
        show(page);
    }

    private void create(int request, String name) {
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("application/octet-stream");
        i.putExtra(Intent.EXTRA_TITLE, name);
        startActivityForResult(i, request);
    }

    private void confirmImport() {
        new android.app.AlertDialog.Builder(this)
                .setMessage(t("Import a save? The current save is replaced.", "Impor save? Save sekarang akan diganti."))
                .setPositiveButton(t("Import", "Impor"), (d, w) -> {
                    Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    i.addCategory(Intent.CATEGORY_OPENABLE);
                    i.setType("*/*");
                    startActivityForResult(i, SAVE_IN);
                })
                .setNegativeButton(t("Cancel", "Batal"), null)
                .show();
    }

    private static File find(File dir, String name) {
        File[] list = dir.listFiles();
        if (list == null) return null;
        for (File f : list) {
            File hit = f.isDirectory() ? find(f, name) : f.getName().equals(name) ? f : null;
            if (hit != null) return hit;
        }
        return null;
    }

    private void transfer(int request, Uri uri) {
        String targetName = request == LOG_OUT ? "nrengine.log"
                : request == DBGLOG_OUT ? "debugkit.log" : "memcard1.mcd";
        File f = find(getFilesDir(), targetName);
        if (f == null) {
            toast(t("No file yet. Play once first.", "Belum ada file. Main dulu sekali."));
            return;
        }
        try {
            if (request == SAVE_IN) {
                byte[] card = new byte[131072];
                try (java.io.DataInputStream in = new java.io.DataInputStream(getContentResolver().openInputStream(uri))) {
                    in.readFully(card);
                    if (in.read() != -1 || card[0] != 'M' || card[1] != 'C') throw new java.io.IOException();
                }
                try (OutputStream out = new FileOutputStream(f)) {
                    out.write(card);
                }
            } else {
                try (InputStream in = new java.io.FileInputStream(f);
                     OutputStream out = getContentResolver().openOutputStream(uri)) {
                    byte[] buf = new byte[65536];
                    for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
                }
            }
            toast(t("Done.", "Selesai."));
        } catch (Exception e) {
            toast(t("Failed.", "Gagal."));
        }
    }

    private void toast(String s) {
        Toast.makeText(this, s, Toast.LENGTH_LONG).show();
    }

    @Override
    public void onBackPressed() {
        if (settings) { settings = false; build(); } else super.onBackPressed();
    }

    /** Badge emas dengan kilau yang bergerak halus. */
    private View goldBadge(String text) {
        TextView badge = new TextView(this) {
            private final android.graphics.Paint fill = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            private final android.graphics.Paint shine = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            private final android.graphics.Matrix move = new android.graphics.Matrix();
            private final android.graphics.RectF box = new android.graphics.RectF();
            private android.graphics.LinearGradient band;
            private android.animation.ValueAnimator anim;
            private float phase;

            @Override
            protected void onSizeChanged(int w, int h, int oldW, int oldH) {
                super.onSizeChanged(w, h, oldW, oldH);
                box.set(0, 0, w, h);
                fill.setShader(new android.graphics.LinearGradient(0, 0, 0, h,
                        new int[] { 0xFFFFE9A0, 0xFFF2B632, 0xFFB9770E }, null,
                        android.graphics.Shader.TileMode.CLAMP));
                band = new android.graphics.LinearGradient(0, 0, w * 0.3f, h * 0.6f,
                        new int[] { 0x00FFFFFF, 0xD0FFFFFF, 0x00FFFFFF }, null,
                        android.graphics.Shader.TileMode.CLAMP);
                shine.setShader(band);
            }

            @Override
            protected void onDraw(android.graphics.Canvas c) {
                c.drawRoundRect(box, dp(6), dp(6), fill);
                // kilau lewat dari kiri ke kanan, lalu jeda sebentar
                move.setTranslate(-getWidth() * 0.4f + phase * getWidth() * 2.2f, 0);
                band.setLocalMatrix(move);
                c.drawRoundRect(box, dp(6), dp(6), shine);
                super.onDraw(c);
            }

            @Override
            protected void onAttachedToWindow() {
                super.onAttachedToWindow();
                anim = android.animation.ValueAnimator.ofFloat(0f, 1f);
                anim.setDuration(2400);
                anim.setRepeatCount(android.animation.ValueAnimator.INFINITE);
                anim.setInterpolator(new android.view.animation.LinearInterpolator());
                anim.addUpdateListener(a -> {
                    phase = (float) a.getAnimatedValue();
                    invalidate();
                });
                anim.start();
            }

            @Override
            protected void onDetachedFromWindow() {
                if (anim != null) anim.cancel();
                super.onDetachedFromWindow();
            }
        };
        badge.setText(text);
        badge.setTextSize(14);
        badge.setTextColor(0xFF2A1A00);
        badge.setTypeface(Typeface.DEFAULT, Typeface.BOLD_ITALIC);
        badge.setLetterSpacing(0.08f);
        badge.setPadding(dp(14), dp(5), dp(16), dp(5));
        return badge;
    }

    private void build() {
        if (settings) { buildSettings(); return; }
        LinearLayout left = column();
        left.setGravity(Gravity.CENTER_VERTICAL);
        left.setPadding(dp(56), dp(16), dp(24), dp(16));
        TextView title = label("NASCAR RUMBLE", 34, RumbleUi.ACCENT);
        title.setTypeface(Typeface.DEFAULT, Typeface.BOLD_ITALIC);
        left.addView(title, stacked(-1, 2));
        left.addView(goldBadge("PORT FROM FLAGIE"), stacked(-2, 18));
        if (hasDisc()) menu(left, t("PLAY", "MAIN"), true, () -> startActivity(new Intent(this, GameActivity.class)));
        menu(left, t("Settings", "Pengaturan"), false, () -> { settings = true; build(); });
        menu(left, t("Edit touch buttons", "Atur posisi tombol sentuh"), false,
                () -> RumbleTouchOverlay.showEditor(this));
        left.addView(label(t("Original source: ", "Sumber asli: ")
                + "NR Engine, ChromusMaster (MIT)\ngithub.com/ChromusMaster/Nascar-Rumble-PC\n"
                + t("Android port: ", "Port Android: ") + "Flagie", 12, Color.GRAY));

        LinearLayout right = column();
        right.setGravity(Gravity.BOTTOM);
        right.setPadding(0, dp(16), dp(48), dp(16));
        if (importing || !hasDisc()) {
            LinearLayout disc = column();
            disc.setBackgroundColor(PANEL);
            disc.setPadding(dp(16), dp(14), dp(16), dp(14));
            disc.addView(label(importing ? t("Importing disc image…", "Mengimpor disc image…")
                    : t("No disc image yet (.bin / .iso, SLUS-01068)", "Belum ada disc image (.bin / .iso, SLUS-01068)"),
                    14, Color.WHITE));
            if (!hasDisc()) disc.addView(button(t("Select disc", "Pilih disc"), true, this::pick));
            right.addView(disc, stacked(-1, 10));
        }
        TextView ver = label(t("Version ", "Versi ") + version(), 12, Color.GRAY);
        ver.setGravity(Gravity.END);
        right.addView(ver, stacked(-1, 0));

        LinearLayout columns = new LinearLayout(this);
        columns.addView(scroll(left), new LinearLayout.LayoutParams(0, -1, 1.2f));
        columns.addView(right, new LinearLayout.LayoutParams(0, -1, 1));
        // latar penuh; bagian kiri digelapkan supaya tulisan tetap terbaca
        android.widget.FrameLayout home = new android.widget.FrameLayout(this);
        android.widget.ImageView cover = new android.widget.ImageView(this);
        cover.setImageResource(getResources().getIdentifier("launcher_bg", "drawable", getPackageName()));
        cover.setScaleType(android.widget.ImageView.ScaleType.CENTER_CROP);
        home.addView(cover, new android.widget.FrameLayout.LayoutParams(-1, -1));
        View shade = new View(this);
        shade.setBackground(new android.graphics.drawable.GradientDrawable(
                android.graphics.drawable.GradientDrawable.Orientation.LEFT_RIGHT,
                new int[] { 0xF0121212, 0xA0121212, 0x10121212 }));
        home.addView(shade, new android.widget.FrameLayout.LayoutParams(-1, -1));
        home.addView(columns, new android.widget.FrameLayout.LayoutParams(-1, -1));
        show(home);
    }

    private void pick() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        startActivityForResult(i, PICK);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result != RESULT_OK || data == null) return;
        if (request != PICK) { transfer(request, data.getData()); return; }
        final Uri uri = data.getData();
        importing = true;
        build();
        new Thread(() -> {
            final boolean ok = copy(uri);
            runOnUiThread(() -> {
                importing = false;
                build();
                if (!ok) Toast.makeText(this, t("Not a valid .bin or .iso image", "Bukan file .bin atau .iso yang valid"),
                        Toast.LENGTH_LONG).show();
            });
        }).start();
    }

    private boolean copy(Uri uri) {
        File dir = discDir(), tmp = new File(dir, "game.tmp");
        dir.mkdirs();
        try {
            long total = 0;
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = new FileOutputStream(tmp)) {
                byte[] buf = new byte[1 << 20];
                for (int n; (n = in.read(buf)) > 0; total += n) out.write(buf, 0, n);
            }
            // terima sektor mentah PS1 (2352 byte) atau ISO standar (2048 byte)
            String trackMode;
            if (total > 0 && total % 2352 == 0) trackMode = "MODE2/2352";
            else if (total > 0 && total % 2048 == 0) trackMode = "MODE1/2048";
            else return false;
            if (!tmp.renameTo(new File(dir, "game.bin"))) return false;
            try (OutputStream cue = new FileOutputStream(new File(dir, "game.cue"))) {
                cue.write(("FILE \"game.bin\" BINARY\n  TRACK 01 " + trackMode + "\n    INDEX 01 00:00:00\n")
                        .getBytes(StandardCharsets.US_ASCII));
            }
            return true;
        } catch (Exception e) {
            return false;
        } finally {
            tmp.delete();
        }
    }
}
