package org.libsdl.app;

import android.view.InputDevice;
import android.view.KeyEvent;

/** Game berjalan di proses sendiri; tombol Back memunculkan popup keluar. */
public class GameActivity extends SDLActivity {
    private android.app.Dialog exitDialog;

    static native void nativeTouchInput(int mask, int stickX, int stickY);

    private RumbleTouchOverlay touch;
    private final android.os.Handler poll = new android.os.Handler(android.os.Looper.getMainLooper());
    private final Runnable watchPad = new Runnable() {
        @Override
        public void run() {
            boolean pad = false;
            for (int id : InputDevice.getDeviceIds()) {
                InputDevice d = InputDevice.getDevice(id);
                pad |= d != null && !d.isVirtual()
                        && (d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD;
            }
            touch.setMenuOnly(pad); // ada gamepad: tombol sentuh disembunyikan
            poll.postDelayed(this, 1500);
        }
    };

    @Override
    protected void onCreate(android.os.Bundle state) {
        super.onCreate(state);
        android.view.WindowManager.LayoutParams lp = getWindow().getAttributes(); // isi area notch
        lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(lp);
        if (android.os.Build.VERSION.SDK_INT >= 24) getWindow().setSustainedPerformanceMode(true);
        // sembunyikan bar sistem langsung, jangan tunggu SDL (mencegah layar melar belakangan)
        getWindow().getDecorView().setSystemUiVisibility(android.view.View.SYSTEM_UI_FLAG_FULLSCREEN
                | android.view.View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | android.view.View.SYSTEM_UI_FLAG_LAYOUT_STABLE | android.view.View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | android.view.View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        touch = new RumbleTouchOverlay(this);
        addContentView(touch, new android.view.ViewGroup.LayoutParams(-1, -1));
        poll.post(watchPad);
    }

    /** Pilihan di Settings dikirim ke SDL_main sebagai argumen. */
    @Override
    protected String[] getArguments() {
        android.content.SharedPreferences p = getSharedPreferences("gfx", MODE_PRIVATE);
        java.util.List<String> a = new java.util.ArrayList<>();
        int aspect = p.getInt("aspect", 1); // 0 = 4:3, 1 = 16:9, 2 = 20:9, 3 = 21:9
        if (aspect > 0) {
            a.add("--widescreen");
            a.add("--wide-aspect");
            a.add(new String[] { "16", "20", "21" }[aspect - 1]);
        }
        if (p.getInt("stretch", 1) == 1) a.add("--stretch");
        if (p.getInt("widehud", 1) == 1) a.add("--wide-hud");
        a.add("--stick=" + stickDead());
        a.add("--internal-res");
        a.add(String.valueOf(p.getInt("res", 2) + 1));
        a.add("--filter");
        a.add(String.valueOf(p.getInt("filter", 0)));
        if (p.getInt("aa", 0) > 0) { a.add("--aa"); a.add(p.getInt("aa", 0) == 1 ? "2" : "4"); }
        if (p.getInt("pgxp", 2) > 0) a.add("--pgxp");
        if (p.getInt("pgxp", 2) == 2) a.add("--pgxp-light");
        int[] far = { 0, 8000, 4000, 2000 }; // Semua, Jauh, Sedang, Dekat
        a.add("--pgxp-far=" + far[p.getInt("pgxpfar", 3)]);
        if (p.getInt("info", 1) == 1) a.add("--info");
        if (p.getInt("fps", 1) == 1) a.add("--fps=30");
        if (p.getInt("color", 0) == 1) a.add("--true-color");
        if (p.getInt("dither", 1) == 0) a.add("--no-dither");
        if (p.getInt("smooth", 1) == 0) a.add("--sharp");
        int api = p.getInt("api", 0); // 0 = otomatis, 1 = OpenGL ES, 2 = Vulkan
        if (api > 0) { a.add("--present"); a.add(api == 1 ? "opengles2" : "vulkan"); }
        if (p.getInt("gpu", 1) == 1) a.add("--gpu");
        if (getSharedPreferences("rumble", MODE_PRIVATE).getInt("debug_log", 0) == 1) a.add("--log");
        return a.toArray(new String[0]);
    }

    private static final int SAVE_LOG = 4001;

    private void pickLogTarget() {
        startActivityForResult(new android.content.Intent(android.content.Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(android.content.Intent.CATEGORY_OPENABLE)
                .setType("application/octet-stream")
                .putExtra(android.content.Intent.EXTRA_TITLE, "nrengine.log"), SAVE_LOG);
    }

    @Override
    protected void onActivityResult(int request, int result, android.content.Intent data) {
        if (request != SAVE_LOG) {
            super.onActivityResult(request, result, data);
            return;
        }
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        String message = RumbleUi.t(this, "Log saved", "Log tersimpan");
        java.io.File log = find(getFilesDir(), "nrengine.log");
        if (log == null) {
            message = RumbleUi.t(this, "No log yet", "Belum ada log");
        } else {
            try (java.io.InputStream in = new java.io.FileInputStream(log);
                    java.io.OutputStream out = getContentResolver().openOutputStream(data.getData())) {
                byte[] buf = new byte[8192];
                for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            } catch (Exception e) {
                message = RumbleUi.t(this, "Failed to save log", "Gagal menyimpan log");
            }
        }
        android.widget.Toast.makeText(this, message, android.widget.Toast.LENGTH_LONG).show();
    }

    private static java.io.File find(java.io.File dir, String name) {
        java.io.File[] list = dir.listFiles();
        if (list == null) return null;
        for (java.io.File f : list) {
            java.io.File hit = f.isDirectory() ? find(f, name) : f.getName().equals(name) ? f : null;
            if (hit != null) return hit;
        }
        return null;
    }

    /* Mod: HP bergetar setiap tombol gamepad ditekan. */
    private int padAxes;

    /** Batas gerak analog sebelum terbaca: Rendah, Sedang, Tinggi, Sangat tinggi. */
    private int stickDead() {
        int[] dead = { 16000, 10000, 6000, 3000 };
        return dead[getSharedPreferences("gfx", MODE_PRIVATE).getInt("sens", 2)];
    }

    private void padBuzz() {
        if (getSharedPreferences("gfx", MODE_PRIVATE).getInt("padvibe", 0) == 1) {
            RumbleTouchOverlay.buzz(this);
        }
    }

    /** Analog kiri, D-pad (hat) dan pelatuk datang sebagai sumbu, bukan tombol. */
    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
                && e.getAction() == android.view.MotionEvent.ACTION_MOVE) {
            float x = e.getAxisValue(android.view.MotionEvent.AXIS_X);
            float y = e.getAxisValue(android.view.MotionEvent.AXIS_Y);
            float hx = e.getAxisValue(android.view.MotionEvent.AXIS_HAT_X);
            float hy = e.getAxisValue(android.view.MotionEvent.AXIS_HAT_Y);
            float lt = Math.max(e.getAxisValue(android.view.MotionEvent.AXIS_LTRIGGER),
                    e.getAxisValue(android.view.MotionEvent.AXIS_BRAKE));
            float rt = Math.max(e.getAxisValue(android.view.MotionEvent.AXIS_RTRIGGER),
                    e.getAxisValue(android.view.MotionEvent.AXIS_GAS));
            float d = stickDead() / 32767f;
            int now = (x < -d || hx < -0.5f ? 1 : 0) | (x > d || hx > 0.5f ? 2 : 0)
                    | (y < -d || hy < -0.5f ? 4 : 0) | (y > d || hy > 0.5f ? 8 : 0)
                    | (lt > 0.3f ? 16 : 0) | (rt > 0.3f ? 32 : 0);
            if ((now & ~padAxes) != 0) padBuzz(); // hanya saat arah baru ditekan
            padAxes = now;
        }
        return super.dispatchGenericMotionEvent(e);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        boolean pad = (e.getSource() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD;
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && !pad) {
            if (e.getAction() == KeyEvent.ACTION_UP
                    && (exitDialog == null || !exitDialog.isShowing())) {
                exitDialog = RumbleExitDialog.create(this, this::finish,
                        getSharedPreferences("rumble", MODE_PRIVATE).getInt("debug_log", 0) == 1
                                ? this::pickLogTarget : null);
                exitDialog.show();
            }
            return true;
        }
        if (e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0
                && (KeyEvent.isGamepadButton(e.getKeyCode())
                        || (pad && e.getKeyCode() >= KeyEvent.KEYCODE_DPAD_UP
                                && e.getKeyCode() <= KeyEvent.KEYCODE_DPAD_RIGHT))) {
            padBuzz();
        }
        return super.dispatchKeyEvent(RumbleGamepadMapping.remap(this, e));
    }

    @Override
    protected void onDestroy() {
        poll.removeCallbacks(watchPad);
        super.onDestroy();
        System.exit(0); // proses :game dimulai bersih setiap kali MAIN
    }
}
