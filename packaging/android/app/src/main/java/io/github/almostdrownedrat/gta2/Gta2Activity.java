// Grand Theft Auto 2 Recompiled for Android: SDL's activity, the game in the device-built <files>/bin/libgta2_game.so
// (its entry is SDL_main; SetupRunner builds it from the player's installer). Agent L, 2026-11-26 - from the Zone of
// the Enders Recompiled Android app (after the Orta app's OrtaActivity): the BACK menu (SideMenu), the touch controls
// (TouchOverlay + jni/app/touchpad.c in libgta2_app.so), saves / log / soundtracks (MediaImport) / graphics driver.
// The BACK menu follows the toolkit's Android template (THPS 2X v2.0.2 PortActivity), without its boot animation.
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.almostdrownedrat.gta2;

import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.os.Build;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

import org.libsdl.app.SDLActivity;

public class Gta2Activity extends SDLActivity {
    private static final String TAG = "GTA2";
    private static final String GAME_TITLE = "Grand Theft Auto 2";

    /** The game the setup built on this device: <files>/bin/libgta2_game.so - SDL runs its SDL_main (there is no
     *  libmain.so in the APK). (An app may load code from its own private files; it may not exec.) */
    private File deviceGame() { return SetupRunner.gameLibrary(this); }

    @Override
    protected String[] getLibraries() {
        // libgta2_app.so (the touch controls' virtual gamepad) links libSDL3.so, so it loads after it
        return new String[] { "SDL3", "gta2_app" };
    }

    @Override
    protected String getMainSharedObject() {
        File g = deviceGame();
        Log.i(TAG, "game: the device-built " + g + " (" + g.length() + " bytes)");
        return g.getAbsolutePath();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if (!SetupRunner.isInstalled(this)) {
            // not built yet (or by an older APK's kit): the setup first
            super.onCreate(savedInstanceState);
            startActivity(new Intent(this, SetupActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            finish();
            return;
        }
        // Before SDL loads the libraries: the game's Vulkan is libvulkan_port.so (the system driver, or the player's
        // Turnip in files/turnip/ through libadrenotools - vulkan_port.c reads XR_NATIVE_DIR / XR_HOST_ROOT;
        // GTA2_VK_DRIVER=system|turnip in dev_env.txt forces one)
        try {
            String nat = getApplicationInfo().nativeLibraryDir;
            Os.setenv("XR_NATIVE_DIR", nat, true);
            Os.setenv("XR_HOST_ROOT", getFilesDir().getAbsolutePath(), true);
            Os.setenv("SDL_VULKAN_LIBRARY", new File(nat, "libvulkan_port.so").getAbsolutePath(), true);
            // gamepads only through Android's own input (as PPSSPP does), not SDL's HIDAPI over USB: HIDAPI claims an
            // Xbox 360 / PlayStation pad on USB (a Retroid Pocket's built-in controls in XInput mode are one) and SDL
            // then skips the Android device - without the USB permission the pad gave no input at all (issue #15)
            Os.setenv("SDL_JOYSTICK_HIDAPI", "0", false);
        } catch (ErrnoException e) {
            Log.w(TAG, "setenv: " + e);
        }
        // the display's size for ASPECT RATIO AUTO (issue #5): the game reads its options before SDL knows the display
        try {
            android.graphics.Rect b = getWindowManager().getMaximumWindowMetrics().getBounds();
            int w = Math.max(b.width(), b.height()), h = Math.min(b.width(), b.height());
            Os.setenv("GTA2_DISPLAY_SIZE", w + "x" + h, true);
            Log.i(TAG, "display " + w + "x" + h);
        } catch (Throwable e) {   // (getMaximumWindowMetrics: Android 11+)
            android.util.DisplayMetrics m = getResources().getDisplayMetrics();
            try { Os.setenv("GTA2_DISPLAY_SIZE", Math.max(m.widthPixels, m.heightPixels) + "x"
                            + Math.min(m.widthPixels, m.heightPixels), true); } catch (ErrnoException ignored) { }
        }
        // measurements without a rebuild (as Orta's loader): <external files>/dev_env.txt, KEY=VALUE a line, set for
        // the game (lines starting with # ignored) - a developer's aid; a player never has the file
        java.io.File devEnv = new java.io.File(getExternalFilesDir(null), "dev_env.txt");
        if (devEnv.isFile()) {
            try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(devEnv))) {
                String line;
                while ((line = r.readLine()) != null) {
                    line = line.trim();
                    int eq = line.indexOf('=');
                    if (line.isEmpty() || line.startsWith("#") || eq <= 0) continue;
                    Os.setenv(line.substring(0, eq).trim(), line.substring(eq + 1).trim(), true);
                    Log.i(TAG, "dev_env.txt: " + line);
                }
            } catch (java.io.IOException | ErrnoException e) {
                Log.w(TAG, "dev_env.txt: " + e);
            }
        }
        startRunLog();
        applyPendingSaves();            // a saves import staged before the restart: swapped in before the game runs
        prepareUserDirs();
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        immersive();
        // BACK: with targetSdk 36 the back gesture / key reaches an app only through OnBackInvokedCallback
        // (predictive back; onBackPressed and KEYCODE_BACK are no longer delivered on Android 13+). BACK opens the
        // menu; in the open menu it goes back one level; in the touch layout editor it ends editing.
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> {
                    Log.i(TAG, "[BACK] back gesture / key");
                    onBackMenu();
                });
        }
        // the touch controls over SDL's surface (TouchOverlay.java)
        mOverlay = new TouchOverlay(this);
        mLayout.addView(mOverlay, new android.widget.RelativeLayout.LayoutParams(
            android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        // the BACK menu: a panel sliding in from the left (SideMenu.java), above the touch controls
        mMenu = new SideMenu(this);
        mMenu.setOnClosed(this::immersive);
        mLayout.addView(mMenu, new android.widget.RelativeLayout.LayoutParams(
            android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        // no launcher in front of the game (yet): the controls are there from the start
        mOverlay.setGameRunning();
        // the controls drawn again whenever the layout under them changes (the game's surface after a rotation or a
        // new swapchain), and a few times while the game starts: on some phones (Xiaomi with Game Turbo, issue #3)
        // they worked but stayed invisible until the aspect ratio was changed
        mLayout.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
            if (l != ol || t != ot || r != or || b != ob) refreshControls();   // a real change only (no layout loop)
        });
        if (mSurface != null)
            mSurface.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
                if (l != ol || t != ot || r != or || b != ob) refreshControls();
            });
        for (int ms : new int[] { 1000, 3000, 8000 }) mLayout.postDelayed(this::refreshControls, ms);
    }

    /** The touch controls (and the BACK menu above them) to the front and drawn again. */
    private void refreshControls() {
        if (mOverlay == null) return;
        mOverlay.bringToFront();
        if (mMenu != null) mMenu.bringToFront();
        mOverlay.invalidate();
    }

    @Override
    protected void onResume() {
        super.onResume();
        immersive();                // (back from Home / another app: the bars hidden again)
        if (Integer.bitCount(rotationMask()) > 1) startRotListener();
    }

    /** SDL_CreateWindow calls this through JNI; with an empty SDL_HINT_ORIENTATIONS and a resizable window SDL asks for
     *  SCREEN_ORIENTATION_FULL_USER, which dropped the manifest's landscape (issue #3: a phone held upright turned the
     *  game to portrait). The game's own SDL_Init / SDL_Quit resets hints, so the rule sits here and ignores w / h /
     *  hint: the player's ROTATION choice (BACK > Controls, issue #18) decides. */
    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        Log.i(TAG, "[ORIENT] SDL asked w=" + w + " h=" + h + " resizable=" + resizable + " hint='" + hint + "' -> rotation rule");
        applyRotation();
    }

    // ---- Rotation (issue #18, the maintainer's design 2026-12-18) -------------------------------------------
    // The player ticks the allowed angles: 0 = landscape (the default), 90 = portrait, 180 = landscape upside down,
    // 270 = portrait upside down. One ticked: fixed there. Several: the picture follows the device's turning, but only
    // to the ticked angles (Android has no constant for e.g. 0 + 90, so an OrientationEventListener picks the fixed
    // orientation) - and not while the system's rotation lock is on. Portrait: the picture at the top edge, the touch
    // controls below it with a layout of their own (TouchOverlay). Shared Android base: a port changes ROT_DEFAULT only.
    static final int ROT_0 = 1, ROT_90 = 2, ROT_180 = 4, ROT_270 = 8;
    static final int ROT_DEFAULT = ROT_0;                  // GTA 2: landscape only, as before
    private android.view.OrientationEventListener mRotListener;
    private int mRotAngle = -1;                            // the angle requested last (0 / 90 / 180 / 270)

    int rotationMask() {
        int m = getSharedPreferences("rotation", MODE_PRIVATE).getInt("rotation", ROT_DEFAULT) & 15;
        return m == 0 ? ROT_DEFAULT : m;
    }

    void setRotationMask(int m) {
        if ((m & 15) == 0) return;                         // at least one angle stays ticked
        getSharedPreferences("rotation", MODE_PRIVATE).edit().putInt("rotation", m & 15).apply();
        Log.i(TAG, "[ORIENT] rotation angles " + rotationText(m));
        applyRotation();
    }

    static String rotationText(int m) {
        StringBuilder b = new StringBuilder();
        for (int a = 0; a < 4; a++) if ((m & (1 << a)) != 0) b.append(b.length() > 0 ? " + " : "").append(a * 90);
        return b.toString();
    }

    private static int orientationFor(int angle) {
        switch (angle) {
            case 90:  return android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
            case 180: return android.content.pm.ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE;
            case 270: return android.content.pm.ActivityInfo.SCREEN_ORIENTATION_REVERSE_PORTRAIT;
            default:  return android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE;
        }
    }

    private void requestAngle(int angle) {
        if (angle == mRotAngle) return;
        mRotAngle = angle;
        Log.i(TAG, "[ORIENT] " + angle + " degrees");
        setRequestedOrientation(orientationFor(angle));
    }

    /** The angle the screen shows now (0 / 90 / 180 / 270 in the sense above), from the display's rotation. */
    private int currentAngle() {
        int rot = getWindowManager().getDefaultDisplay().getRotation();
        boolean land = getResources().getConfiguration().orientation == android.content.res.Configuration.ORIENTATION_LANDSCAPE;
        boolean naturalLand = land == (rot == android.view.Surface.ROTATION_0 || rot == android.view.Surface.ROTATION_180);
        return angleForStep(naturalLand, (4 - rot) % 4);
    }

    /** step = the device turned clockwise by step * 90 degrees from its natural position (the sensor's 0 / 90 / 180 /
     *  270); natural portrait (phones, the Odin 2's panel) or natural landscape (many tablets). */
    private static int angleForStep(boolean naturalLand, int step) {
        return naturalLand ? new int[] { 0, 270, 180, 90 }[step] : new int[] { 90, 180, 270, 0 }[step];
    }

    void applyRotation() {
        int m = rotationMask();
        if (Integer.bitCount(m) == 1) {
            stopRotListener();
            requestAngle(Integer.numberOfTrailingZeros(m) * 90);
            return;
        }
        int cur = currentAngle();                          // several: stay where we are when that is allowed
        if ((m & (1 << (cur / 90))) == 0)
            cur = Integer.numberOfTrailingZeros(m) * 90;
        mRotAngle = -1;
        requestAngle(cur);
        startRotListener();
    }

    private void startRotListener() {
        if (mRotListener != null) { mRotListener.enable(); return; }
        mRotListener = new android.view.OrientationEventListener(this) {
            @Override
            public void onOrientationChanged(int o) {
                if (o == ORIENTATION_UNKNOWN) return;
                try {   // the system's rotation lock is respected: locked = the picture stays where it is
                    if (android.provider.Settings.System.getInt(getContentResolver(),
                            android.provider.Settings.System.ACCELEROMETER_ROTATION, 1) == 0) return;
                } catch (Exception e) { /* no setting: follow */ }
                int step = ((o + 45) / 90) % 4;
                int off = Math.abs(o - step * 90);
                if (Math.min(off, 360 - off) > 30) return;    // near a corner: no flapping between two angles
                int rot = getWindowManager().getDefaultDisplay().getRotation();
                boolean land = getResources().getConfiguration().orientation
                               == android.content.res.Configuration.ORIENTATION_LANDSCAPE;
                boolean naturalLand = land == (rot == android.view.Surface.ROTATION_0 || rot == android.view.Surface.ROTATION_180);
                int angle = angleForStep(naturalLand, step);
                if ((rotationMask() & (1 << (angle / 90))) != 0) requestAngle(angle);
            }
        };
        if (mRotListener.canDetectOrientation()) mRotListener.enable();
        else Log.i(TAG, "[ORIENT] no orientation sensor: stays at " + mRotAngle);
    }

    private void stopRotListener() { if (mRotListener != null) mRotListener.disable(); }

    @Override
    protected void onPause() {
        super.onPause();
        stopRotListener();
    }

    /** A size change (rotation, fold, split screen): the touch controls lay out and draw again for the new size. */
    @Override
    public void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        if (mOverlay != null) { mOverlay.requestLayout(); mOverlay.invalidate(); }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) { immersive(); refreshControls(); }
    }

    /** The display at 60 Hz where it offers it (the game paces to 60; ZOE 2026-11-21: at the Odin 2's default
     *  120 Hz a 60 fps game's pacing presented only every ~34 ms). The same resolution, the refresh closest to 60. */
    private void prefer60Hz() {
        android.view.Display d = getWindowManager().getDefaultDisplay();
        if (d == null) return;
        android.view.Display.Mode cur = d.getMode(), best = null;
        for (android.view.Display.Mode m : d.getSupportedModes()) {
            if (m.getPhysicalWidth() != cur.getPhysicalWidth() || m.getPhysicalHeight() != cur.getPhysicalHeight()) continue;
            if (best == null || Math.abs(m.getRefreshRate() - 60f) < Math.abs(best.getRefreshRate() - 60f)) best = m;
        }
        if (best == null || Math.abs(best.getRefreshRate() - 60f) > 1f) return;
        WindowManager.LayoutParams lp = getWindow().getAttributes();
        if (lp.preferredDisplayModeId != best.getModeId()) {
            lp.preferredDisplayModeId = best.getModeId();
            getWindow().setAttributes(lp);
            Log.i(TAG, "display mode " + best.getModeId() + " (" + best.getRefreshRate() + " Hz)");
        }
    }

    private void immersive() {
        prefer60Hz();
        // edge to edge, the bars' backgrounds transparent: a hidden status bar's black background could stay over
        // the picture's top (Odin 2, some starts - the FPS counter under it)
        getWindow().setStatusBarColor(android.graphics.Color.TRANSPARENT);
        getWindow().setNavigationBarColor(android.graphics.Color.TRANSPARENT);
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        }
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    // ---- Input: the BACK menu takes every key while open; a real gamepad hides the touch controls (AUTO) -------

    private TouchOverlay mOverlay;
    private SideMenu mMenu;
    private boolean mSelectHeld, mStartHeld;    // a gamepad's SELECT + START together open the menu too

    private static native void nativeTouchPadEnable(boolean on);

    /** The gamepads Android reports as built in (not USB / Bluetooth / a dock's), one name per line. */
    public static String builtInPadNames() {
        StringBuilder b = new StringBuilder();
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d == null || d.isVirtual() || d.isExternal() || !fromGamepad(d.getSources())) continue;
            b.append(d.getName()).append('\n');
        }
        return b.toString();
    }

    private static boolean fromGamepad(int source) {
        return (source & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
            || (source & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK;
    }

    private void gamepadUsed() {
        if (mOverlay == null || mOverlay.getVisibility() != android.view.View.VISIBLE
            || mOverlay.getMode() != TouchOverlay.MODE_AUTO || mOverlay.isEditing()) return;
        mOverlay.onGamepadInput();
        try { nativeTouchPadEnable(false); } catch (UnsatisfiedLinkError ignored) { }
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent e) {
        int k = e.getKeyCode();
        boolean pad = fromGamepad(e.getSource()), down = e.getAction() == android.view.KeyEvent.ACTION_DOWN;
        if (pad && k == android.view.KeyEvent.KEYCODE_BUTTON_SELECT) mSelectHeld = down;
        if (pad && k == android.view.KeyEvent.KEYCODE_BUTTON_START) mStartHeld = down;
        // the open menu takes every key (pad / keyboard), the game sees none; BACK itself comes through
        // OnBackInvokedCallback (onBackMenu) on Android 13+, as a key only on older ones. A gamepad's releases still
        // reach the game, so nothing held when the menu opened (SELECT + START) stays held there.
        if (mMenu != null && mMenu.isOpen()) {
            if (k == android.view.KeyEvent.KEYCODE_BACK && Build.VERSION.SDK_INT >= 33)
                return super.dispatchKeyEvent(e);
            mMenu.onKey(e);
            if (pad && !down) super.dispatchKeyEvent(e);
            return true;
        }
        // Android 12 and older: the system BACK key / gesture comes as KEYCODE_BACK, and SDL would eat it (it never
        // reaches onBackPressed) - so it opens the menu here, on the press like SideMenu.onKey's BACK (so the release
        // never reopens a menu its press closed); a gamepad's own BACK button stays the game's
        if (k == android.view.KeyEvent.KEYCODE_BACK && Build.VERSION.SDK_INT < 33 && !pad) {
            if (down && e.getRepeatCount() == 0) onBackMenu();
            return true;
        }
        // a gamepad's menu keys: the Guide / Home button (BUTTON_MODE), or SELECT + START held together
        if (pad && k == android.view.KeyEvent.KEYCODE_BUTTON_MODE) {
            if (down && e.getRepeatCount() == 0) onBackMenu();
            return true;
        }
        if (pad && down && e.getRepeatCount() == 0 && mSelectHeld && mStartHeld
            && (k == android.view.KeyEvent.KEYCODE_BUTTON_SELECT || k == android.view.KeyEvent.KEYCODE_BUTTON_START)) {
            onBackMenu();
            return true;
        }
        if (pad && k != android.view.KeyEvent.KEYCODE_BACK) gamepadUsed();
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent e) {
        if (mMenu != null && mMenu.isOpen() && fromGamepad(e.getSource())) return mMenu.onMotion(e);
        if (fromGamepad(e.getSource())) gamepadUsed();
        return super.dispatchGenericMotionEvent(e);
    }

    @Override
    public boolean dispatchTouchEvent(android.view.MotionEvent e) {
        // a touch brings the hidden (AUTO) controls back - the hidden view itself gets no touches
        if (mOverlay != null && (mMenu == null || !mMenu.isOpen()) && e.getActionMasked() == android.view.MotionEvent.ACTION_DOWN
            && mOverlay.getMode() == TouchOverlay.MODE_AUTO && mOverlay.getVisibility() != android.view.View.VISIBLE) {
            try { nativeTouchPadEnable(true); } catch (UnsatisfiedLinkError ignored) { }
            mOverlay.onTouchEvent(android.view.MotionEvent.obtain(e.getDownTime(), e.getEventTime(),
                android.view.MotionEvent.ACTION_CANCEL, e.getX(), e.getY(), 0));
        }
        return super.dispatchTouchEvent(e);
    }

    /** Android 12 and older: BACK as onBackPressed (13+: OnBackInvokedCallback). */
    @Override
    public void onBackPressed() {
        onBackMenu();
    }

    /** BACK: the menu as a panel from the left (SideMenu; the game keeps running behind it). BACK in the open menu
     *  goes back one level / closes it; in the touch layout editor it ends editing. */
    private void onBackMenu() {
        if (mOverlay == null || mMenu == null) return;
        if (mMenu.isOpen()) { mMenu.back(); return; }
        if (mOverlay.isEditing()) { mOverlay.setEditing(false); return; }
        mOverlay.release();
        mMenu.open(rootPage());
        immersive();
    }

    // ---- The menu: Back to the game, Controls, Graphics driver, About, Import / Export (GTA 2, 2026-12-05) ---

    private static String pct(float f) { return Math.round(f * 100) + " %"; }

    private SideMenu.Page rootPage() {
        return new SideMenu.Page() {
            public String title() { return GAME_TITLE; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Back to the game") { @Override void run() { mMenu.close(); } });
                l.add(new SideMenu.Item("Controls") { @Override void run() { mMenu.push(controlsPage()); } });
                String drv = driverName(Gta2Activity.this);   // Settings split up (maintainer 2026-12-05)
                l.add(new SideMenu.Item("Graphics driver: " + (drv != null ? drv : "system")) {
                    @Override void run() { mMenu.push(driverPage()); }
                });
                l.add(new SideMenu.Item("About and licences") { @Override void run() { mMenu.push(aboutPage()); } });
                l.add(new SideMenu.Item("Import / Export") { @Override void run() { mMenu.push(importExportPage()); } });
                l.add(new SideMenu.Item("Exit game") { @Override void run() { confirmExit(); } });   // maintainer 2026-12-05
                return l;
            }
        };
    }

    // Controls (the maintainer's order 2026-12-05): Controllers, Edit touch controls, Reset touch layout; Rotation
    // at the end (issue #18, the maintainer 2026-12-18: under Controls, so every port takes it over easily)
    private SideMenu.Page controlsPage() {
        return new SideMenu.Page() {
            public String title() { return "Controls"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Controllers") { @Override void run() { mMenu.push(padPage()); } });
                l.add(new SideMenu.Item("Edit touch controls") { @Override void run() { mMenu.push(editPage()); } });
                l.add(new SideMenu.Item("Reset touch layout") { @Override void run() { mOverlay.resetLayout(); mMenu.refresh(); } });
                l.add(new SideMenu.Item("Rotation: " + rotationText(rotationMask())) {   // issue #18
                    @Override void run() { mMenu.push(rotationPage()); } });
                return l;
            }
        };
    }

    /** Rotation (issue #18): a box per angle; one ticked = fixed, several = follows the device's turning. */
    private SideMenu.Page rotationPage() {
        return new SideMenu.Page() {
            public String title() { return "Rotation"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                String[] names = { "0\u00b0  landscape", "90\u00b0  portrait", "180\u00b0  landscape, upside down",
                                   "270\u00b0  portrait, upside down" };
                for (int a = 0; a < 4; a++) {
                    final int bit = 1 << a;
                    l.add(new SideMenu.Check(names[a]) {
                        @Override boolean get() { return (rotationMask() & bit) != 0; }
                        @Override void set(boolean on) {
                            int m = on ? rotationMask() | bit : rotationMask() & ~bit;
                            if (m != 0) setRotationMask(m);          // the last ticked angle stays
                            mMenu.refresh();
                        }
                    });
                }
                l.add(new SideMenu.Item(Integer.bitCount(rotationMask()) > 1
                        ? "Several ticked: turns with the device (not while rotation is locked)"
                        : "One ticked: the picture stays at this angle"));
                l.add(new SideMenu.Item("Portrait: the picture at the top, touch controls below, with a layout of their own"));
                return l;
            }
        };
    }

    private void confirmExit() {
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Exit game")
            .setMessage("Close GTA 2? Progress since your last save is lost.")
            .setPositiveButton("Exit", (dlg, w) -> { Log.i(TAG, "[MENU] exit game"); finishAndRemoveTask(); System.exit(0); })
            .setNegativeButton("Cancel", null).show();
    }

    /** Controllers: the connected pads as Android sees them (the game merges every one into its input; no swapping),
     *  then the touch controls' two boxes (2026-12-04: a tick is seen at a glance; the stored mode stays the same,
     *  MODE_AUTO = shown + hidden while a controller is used). */
    private SideMenu.Page padPage() {
        return new SideMenu.Page() {
            public String title() { return "Controllers"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                java.util.Set<String> seen = new java.util.HashSet<>();
                int n = 0;
                for (int id : android.view.InputDevice.getDeviceIds()) {
                    android.view.InputDevice d = android.view.InputDevice.getDevice(id);
                    if (d == null || d.isVirtual() || !fromGamepad(d.getSources())) continue;
                    if (!seen.add(d.getDescriptor())) continue;     // one pad can show as several input devices
                    l.add(new SideMenu.Item(d.getName() + "  (" + (d.isExternal() ? "external" : "built in") + ")"));
                    n++;
                }
                if (n == 0) l.add(new SideMenu.Item("No controller connected"));
                if (mOverlay.getMode() != TouchOverlay.MODE_OFF) {
                    l.add(new SideMenu.Item("GTA 2 touch controls  (touch"
                        + (mOverlay.getVisibility() == View.VISIBLE ? ")" : ", hidden while a controller is used)")));
                    l.add(new SideMenu.Check("Hide them while a controller is used") {
                        @Override boolean get() { return mOverlay.getMode() == TouchOverlay.MODE_AUTO; }
                        @Override void set(boolean on) { mOverlay.setMode(on ? TouchOverlay.MODE_AUTO : TouchOverlay.MODE_ALWAYS); mMenu.refresh(); }
                    });
                }
                l.add(new SideMenu.Check("Touch controls") {
                    @Override boolean get() { return mOverlay.getMode() != TouchOverlay.MODE_OFF; }
                    @Override void set(boolean on) {
                        mOverlay.setMode(on ? TouchOverlay.MODE_AUTO : TouchOverlay.MODE_OFF);
                        try { nativeTouchPadEnable(on); } catch (UnsatisfiedLinkError ignored) { }
                        mMenu.refresh();                         // the lines above it come and go
                    }
                });
                return l;
            }
        };
    }

    /** Edit touch controls: Button size (editor + all), opacity, single buttons, the left stick and its sensitivity. */
    private SideMenu.Page editPage() {
        return new SideMenu.Page() {
            public String title() { return "Edit touch controls"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Button size") { @Override void run() { mMenu.push(sizePage()); } });
                l.add(new SideMenu.Item("Opacity") {           // 10-100 % in steps of 10 (issue #6)
                    @Override String value() { return mOverlay.getOpacity() + " %"; }
                    @Override void step(int d) {
                        int o = Math.round((mOverlay.getOpacity() + 10 * d) / 10f) * 10;   // an old 25 / 75 snaps to the grid
                        mOverlay.setOpacity(Math.max(10, Math.min(100, o)));
                    }
                });
                l.add(new SideMenu.Item("Show or hide single buttons") { @Override void run() { mMenu.push(hidePage()); } });
                l.add(new SideMenu.Item("Stick position") {    // the left stick: Floating = centres where the thumb lands (issue #1)
                    @Override String value() { return mOverlay.getFixedStick() ? "Fixed" : "Floating"; }
                    @Override void step(int d) { mOverlay.setFixedStick(!mOverlay.getFixedStick()); }
                });
                l.add(new SideMenu.Item("Stick sensitivity") {
                    @Override String value() { return pct(mOverlay.getSensitivity()); }
                    @Override void step(int d) {                // 100-300 % in steps of 25 (issue #6: 125 / 175 %)
                        float v = Math.round((mOverlay.getSensitivity() + 0.25f * d) * 4f) / 4f;
                        mOverlay.setSensitivity(Math.max(1f, Math.min(3f, v)));
                    }
                });
                return l;
            }
        };
    }

    /** Button size (maintainer 2026-12-05): first the editor for single buttons, then all buttons at once. */
    private SideMenu.Page sizePage() {
        return new SideMenu.Page() {
            public String title() { return "Button size"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Move and resize single buttons") {
                    @Override void run() { mMenu.close(); mOverlay.setEditing(true); }
                });
                l.add(new SideMenu.Check("Snap to grid") {     // issue #12: like PPSSPP's Snap, for even layouts
                    @Override boolean get() { return mOverlay.getSnap(); }
                    @Override void set(boolean on) { mOverlay.setSnap(on); }
                });
                l.add(new SideMenu.Item("Grid size") {         // 8-64 dp in steps of 4
                    @Override String value() { return mOverlay.getGrid() + " dp"; }
                    @Override void step(int d) { mOverlay.setGrid(mOverlay.getGrid() + TouchOverlay.GRID_STEP * d); }
                });
                l.add(new SideMenu.Item("Size of all buttons") {   // 50-150 %, on top of each button's own size
                    @Override String value() { return pct(mOverlay.getScale()); }
                    @Override void step(int d) { mOverlay.setScale(Math.max(0.5f, Math.min(1.5f, mOverlay.getScale() + 0.25f * d))); }
                });
                return l;
            }
        };
    }

    private SideMenu.Page hidePage() {
        return new SideMenu.Page() {
            public String title() { return "Show or hide single buttons"; }   // ticked = shown
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                for (int i = 0; i < TouchOverlay.N; i++) {
                    final int b = i;
                    l.add(new SideMenu.Check(TouchOverlay.NAMES[b]) {
                        @Override boolean get() { return !mOverlay.isHidden(b); }
                        @Override void set(boolean on) { mOverlay.setHidden(b, !on); }
                    });
                }
                return l;
            }
        };
    }

    /** Import / Export (maintainer 2026-12-05): everything that comes in or goes out as a file - Saves, Soundtracks,
     *  Shaders, Translations, Export log. */
    private SideMenu.Page importExportPage() {
        return new SideMenu.Page() {
            public String title() { return "Import / Export"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Saves") { @Override void run() { mMenu.push(savesPage()); } });
                l.add(new SideMenu.Item("Export log") { @Override void run() { mMenu.push(logPage()); } });
                if (mediaTracks() > 0) {                      // custom soundtracks (-PmediaTracks; GTA 2: MIXTAPE)
                    int n = MediaImport.albums(mediaDir()).size();
                    l.add(new SideMenu.Item("Soundtracks: " + (n == 0 ? "none" : n + (n == 1 ? " album" : " albums"))) {
                        @Override void run() { mMenu.push(soundtracksPage()); }
                    });
                }
                {                                             // shader packs into shader/ (maintainer 2026-11-26)
                    int n = ShaderImport.packs(shaderDir()).size();
                    l.add(new SideMenu.Item("Shaders: " + (n == 0 ? "none" : n + (n == 1 ? " pack" : " packs"))) {
                        @Override void run() { mMenu.push(shadersPage()); }
                    });
                }
                l.add(new SideMenu.Item("Translations: " + (transFile().isFile() ? "installed" : "none")) {
                    @Override void run() { mMenu.push(translationsPage()); }
                });
                return l;
            }
        };
    }

    /** About and licences: assets/licenses/README.txt line by line, when the build has one. */
    private SideMenu.Page aboutPage() {
        return new SideMenu.Page() {
            public String title() { return "About and licences"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(
                         getAssets().open("licenses/README.txt"), java.nio.charset.StandardCharsets.UTF_8))) {
                    String line;
                    while ((line = r.readLine()) != null) if (!line.trim().isEmpty()) l.add(new SideMenu.Item(line.trim()));
                } catch (IOException e) {
                    l.add(new SideMenu.Item("(no licence list in this build)"));
                }
                return l;
            }
        };
    }

    private void message(String title, String text) {
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(title).setMessage(text).setPositiveButton("OK", null).show();
    }

    private static final int PICK_DRIVER = 4711, PICK_SAVE_EXPORT = 4713, PICK_SAVE_IMPORT = 4714,
                             PICK_LOG_EXPORT = 4715, PICK_MEDIA = 4716,
                             PICK_SHADER_ZIP = 4717, PICK_SHADER_DIR = 4718, PICK_TRANS = 4719;
    private static final android.net.Uri DOWNLOADS =
        android.net.Uri.parse("content://com.android.providers.downloads.documents/root/downloads");

    private void pickOpen(int request) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        i.putExtra(android.provider.DocumentsContract.EXTRA_INITIAL_URI, DOWNLOADS);
        startActivityForResult(i, request);
    }

    private void pickCreate(int request, String mime, String name) {
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType(mime);
        i.putExtra(Intent.EXTRA_TITLE, name);
        i.putExtra(android.provider.DocumentsContract.EXTRA_INITIAL_URI, DOWNLOADS);
        startActivityForResult(i, request);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request < PICK_DRIVER || request > PICK_TRANS) {          // SDL's own file dialog
            super.onActivityResult(request, result, data);
            return;
        }
        immersive();
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        android.net.Uri u = data.getData();
        switch (request) {
            case PICK_MEDIA: importMedia(u); break;
            case PICK_TRANS: importTranslations(u); break;
            case PICK_SHADER_ZIP: case PICK_SHADER_DIR: importShaders(u, request == PICK_SHADER_DIR); break;
            case PICK_SAVE_EXPORT: {
                String err = exportSaves(u);
                message("Saves", err.isEmpty() ? "Your saves are exported. Keep the zip file somewhere safe (it "
                        + "is not deleted when the app is uninstalled)." : err);
                break;
            }
            case PICK_SAVE_IMPORT: {
                String err = stageSaves(u);
                if (!err.isEmpty()) { message("Saves", err); break; }
                new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                    .setTitle("Saves")
                    .setMessage("The saves are ready. The game restarts now to use them; your current saves are "
                                + "kept as a backup in saves_backup/.")
                    .setCancelable(false)
                    .setPositiveButton("Restart now", (dlg, w) -> { restartApp(); System.exit(0); })
                    .setNegativeButton("Cancel", (dlg, w) -> deleteTree(new File(userDir(this), SAVES_STAGE)))
                    .show();
                break;
            }
            case PICK_LOG_EXPORT: {
                String err = exportLog(u);
                message("Export log", err.isEmpty() ? "The log is exported. Please attach this file to your report." : err);
                break;
            }
            case PICK_DRIVER: {
                final String[] slot = { null };
                String err = importDriver(u, slot);
                if (!err.isEmpty()) { message("Graphics driver", err); break; }
                new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                    .setTitle("Graphics driver")
                    .setMessage(keptDriverName(new File(driversDir(this), slot[0])) + " is added. Use it now? The game "
                                + "restarts to switch the driver.")
                    .setPositiveButton("Use now", (dlg, w) -> switchToKept(slot[0]))
                    .setNegativeButton("Later", null)
                    .show();
                break;
            }
            default: break;
        }
    }

    // ---- Storage --------------------------------------------------------------------------------------------

    /** The user's files (SDL's external storage path): /storage/emulated/0/Android/data/<package>/files - game/,
     *  saves/, data/ (gta2.log, logs/), media/; reachable with adb and file managers. Internal storage when none is
     *  mounted. */
    static File userDir(Context ctx) {
        File ext = ctx.getExternalFilesDir(null);
        return ext != null && android.os.Environment.MEDIA_MOUNTED.equals(android.os.Environment.getExternalStorageState(ext))
            ? ext : ctx.getFilesDir();
    }

    /** The whole layout - game/, saves/, data/, media/, shader/ (maintainer 2026-11-26) - made here, before the game,
     *  group-writable (adb push / file managers); shareTree on every start also fixes what the game created since. */
    private void prepareUserDirs() {
        for (String name : new String[] { "game", "saves", "data", "media", "shader" }) {
            File d = new File(userDir(this), name);
            d.mkdirs();
            shareTree(d);
        }
    }

    /** Dirs 2770, files 0660 (the app writes -rw------- by default). */
    private static void shareTree(File f) {
        try {
            android.system.Os.chmod(f.getPath(), f.isDirectory() ? 02770 : 0660);
        } catch (Exception ignored) { }
        File[] kids = f.isDirectory() ? f.listFiles() : null;
        if (kids != null) for (File k : kids) shareTree(k);
    }

    private static int copyTree(File from, File to) throws IOException {
        if (from.isDirectory()) {
            to.mkdirs();
            int n = 0;
            File[] kids = from.listFiles();
            if (kids != null) for (File k : kids) n += copyTree(k, new File(to, k.getName()));
            return n;
        }
        java.nio.file.Files.copy(from.toPath(), to.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        return 1;
    }

    static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        f.delete();
    }

    private static String readText(File f) {
        try { return new String(java.nio.file.Files.readAllBytes(f.toPath())).trim(); } catch (IOException e) { return ""; }
    }

    private static String stamp() {
        return new java.text.SimpleDateFormat("yyyyMMdd-HHmmss", java.util.Locale.ROOT).format(new java.util.Date());
    }

    private static int countFiles(File f) {
        if (!f.isDirectory()) return f.isFile() ? 1 : 0;
        int n = 0;
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) n += countFiles(k);
        return n;
    }

    // ---- Saves export / import (Orta 2026-11-13: uninstalling deletes Android/data/<package>/files, so the saves
    // need a way out). GTA 2's saves = the user folder's saves/ (saves/player/*, saves/settings.ini,
    // saves/registry.txt). Export = one zip of saves/ (entries "saves/..."), written through the system file picker.
    // Import = such a zip unpacked next to saves/ (SAVES_STAGE), then a restart; applyPendingSaves swaps it in at the
    // next start, BEFORE the game runs (the running game keeps its files open / cached). The saves replaced by an
    // import are zipped to saves_backup/ first (the newest 5 kept).
    private static final String SAVES_STAGE = ".saves_import";

    private SideMenu.Page savesPage() {
        return new SideMenu.Page() {
            public String title() { return "Saves"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Export saves (zip)...") {
                    @Override void run() { mMenu.close(); pickCreate(PICK_SAVE_EXPORT, "application/zip", "GTA2-saves-" + stamp() + ".zip"); }
                });
                l.add(new SideMenu.Item("Import saves (zip)...") { @Override void run() { mMenu.close(); pickOpen(PICK_SAVE_IMPORT); } });
                l.add(new SideMenu.Item("(uninstalling the app deletes its saves - export them first)"));
                l.add(new SideMenu.Item("(an import restarts the game; the old saves go to saves_backup/)"));
                return l;
            }
        };
    }

    /** saves/ as a zip (entries "saves/<path>") into out; returns the file count. */
    private static int zipSaves(File saves, OutputStream out) throws IOException {
        int[] n = { 0 };
        try (java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(out)) {
            zipAdd(z, saves, "saves", n);
        }
        return n[0];
    }

    private static void zipAdd(java.util.zip.ZipOutputStream z, File f, String name, int[] n) throws IOException {
        if (f.isDirectory()) {
            z.putNextEntry(new java.util.zip.ZipEntry(name + "/"));
            z.closeEntry();
            File[] kids = f.listFiles();
            if (kids != null) {
                java.util.Arrays.sort(kids);
                for (File k : kids) zipAdd(z, k, name + "/" + k.getName(), n);
            }
            return;
        }
        java.util.zip.ZipEntry e = new java.util.zip.ZipEntry(name);
        e.setTime(f.lastModified());
        z.putNextEntry(e);
        java.nio.file.Files.copy(f.toPath(), z);
        z.closeEntry();
        n[0]++;
    }

    /** Export: "" on success, else a sentence for the player. */
    private String exportSaves(android.net.Uri u) {
        File saves = new File(userDir(this), "saves");
        if (countFiles(saves) == 0) return "There are no saves yet (start a game and save first).";
        try (OutputStream o = getContentResolver().openOutputStream(u, "wt")) {
            if (o == null) return "The file could not be written.";
            int n = zipSaves(saves, o);
            Log.i(TAG, "[SAVES] exported " + n + " files -> " + u);
            return "";
        } catch (Exception e) {
            Log.e(TAG, "[SAVES] export failed: " + e);
            return "The saves could not be exported: " + e.getMessage();
        }
    }

    /** Import, step 1: the picked zip's "saves/..." entries unpacked into SAVES_STAGE (checked: only relative paths,
     *  at least one save file; other entries are skipped); "" on success, else a sentence for the player. */
    private String stageSaves(android.net.Uri u) {
        File stage = new File(userDir(this), SAVES_STAGE);
        deleteTree(stage);
        stage.mkdirs();
        int n = 0;
        try (InputStream in = getContentResolver().openInputStream(u);
             java.util.zip.ZipInputStream z = new java.util.zip.ZipInputStream(in)) {
            java.util.zip.ZipEntry e;
            while ((e = z.getNextEntry()) != null) {
                String name = e.getName().replace('\\', '/');
                if (!name.startsWith("saves/")) continue;
                name = name.substring(6);
                if (name.isEmpty()) continue;
                if (name.startsWith("/") || name.contains(":") || ("/" + name + "/").contains("/../")) {
                    deleteTree(stage);
                    return "This zip file has paths outside its own folder - it is not a saves export.";
                }
                File f = new File(stage, name);
                if (!f.getCanonicalPath().startsWith(stage.getCanonicalPath() + File.separator)) {
                    deleteTree(stage);
                    return "This zip file has paths outside its own folder - it is not a saves export.";
                }
                if (e.isDirectory()) { f.mkdirs(); continue; }
                f.getParentFile().mkdirs();
                try (OutputStream o = new FileOutputStream(f)) {
                    byte[] buf = new byte[65536];
                    int r;
                    while ((r = z.read(buf)) > 0) o.write(buf, 0, r);
                }
                if (e.getTime() > 0) f.setLastModified(e.getTime());
                n++;
            }
        } catch (Exception ex) {
            deleteTree(stage);
            Log.e(TAG, "[SAVES] import failed: " + ex);
            return "The file could not be read as a zip: " + ex.getMessage();
        }
        if (n == 0) {
            deleteTree(stage);
            return "This zip file holds no saves. Please choose a file made with Export saves (GTA2-saves-....zip).";
        }
        Log.i(TAG, "[SAVES] import staged: " + n + " files from " + u);
        return "";
    }

    /** Import, step 2 (onCreate, before the game): a staged import replaces saves/; the old one is zipped to
     *  saves_backup/ first. A failed backup leaves everything as it was (the stage stays for the next try). */
    private void applyPendingSaves() {
        File root = userDir(this), stage = new File(root, SAVES_STAGE), saves = new File(root, "saves");
        if (!stage.exists()) return;
        if (countFiles(stage) == 0) { deleteTree(stage); return; }
        File bdir = new File(root, "saves_backup");
        if (saves.isDirectory()) {
            if (countFiles(saves) > 0) {
                bdir.mkdirs();
                File b = new File(bdir, "saves-before-import-" + stamp() + ".zip");
                try (OutputStream o = new FileOutputStream(b)) {
                    zipSaves(saves, o);
                } catch (IOException e) {
                    Log.e(TAG, "[SAVES] backup failed, import not applied: " + e);
                    b.delete();
                    return;
                }
                File[] old = bdir.listFiles((d, nm) -> nm.startsWith("saves-before-import-") && nm.endsWith(".zip"));
                if (old != null && old.length > 5) {
                    java.util.Arrays.sort(old);                       // the stamp sorts by time
                    for (int i = 0; i < old.length - 5; i++) old[i].delete();
                }
            }
            deleteTree(saves);
        }
        if (!stage.renameTo(saves)) {
            try { copyTree(stage, saves); } catch (IOException e) { Log.e(TAG, "[SAVES] import copy failed: " + e); return; }
            deleteTree(stage);
        }
        shareTree(saves);
        if (bdir.exists()) shareTree(bdir);
        Log.i(TAG, "[SAVES] import applied (old saves in " + bdir + ")");
    }

    // ---- Logs: the game's own (<ext>/data/gta2.log, the run before as data/gta2.previous.log; the setup's
    // data/logs/setup.log) and the
    // app's run logs (Orta 2026-11-19: every start runs `logcat --pid` of this process into
    // <files>/data/logs/run_<stamp>.txt, written as it goes, so a crash keeps everything up to it; the newest LOG_KEEP
    // runs stay). Export log writes the chosen one, or all of them, with the device / driver lines on top.
    private static final int LOG_KEEP = 5;
    private static Process sLogcat;
    private static File sRunLog;            // this start's logcat
    private File[] mLogSel;                 // what Export log writes; null = everything

    static File runLogDir(Context ctx) { return new File(ctx.getFilesDir(), "data/logs"); }
    static File gameLogDir(Context ctx) { return new File(userDir(ctx), "data"); }

    private File[] runLogs() {
        File[] r = runLogDir(this).listFiles((dir, n) -> n.startsWith("run_") && n.endsWith(".txt"));
        if (r == null) return new File[0];
        java.util.Arrays.sort(r, (a, b) -> b.getName().compareTo(a.getName()));   // newest first
        return r;
    }

    private File[] gameLogs() {
        java.util.List<File> l = new java.util.ArrayList<>();
        File d = gameLogDir(this);
        for (File f : new File[] { new File(d, "gta2.log"), new File(d, "gta2.previous.log"), new File(d, "logs/setup.log") })
            if (f.isFile()) l.add(f);
        File[] r = l.toArray(new File[0]);
        java.util.Arrays.sort(r, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));   // newest first
        return r;
    }

    private static String when(File f) {
        return new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm:ss", java.util.Locale.ROOT).format(new java.util.Date(f.lastModified()));
    }

    /** Export log (as the toolkit template): the kept runs, newest first, the game's own logs, or all of them. */
    private SideMenu.Page logPage() {
        return new SideMenu.Page() {
            public String title() { return "Export log"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                File[] game = gameLogs(), runs = runLogs();
                if (game.length + runs.length == 0) { l.add(new SideMenu.Item("There is no log yet.")); return l; }
                for (final File r : runs) {
                    String n = r.getName();         // run_yyyyMMdd-HHmmss.txt
                    String at = n.length() >= 23 ? n.substring(4, 8) + "-" + n.substring(8, 10) + "-" + n.substring(10, 12)
                        + " " + n.substring(13, 15) + ":" + n.substring(15, 17) + ":" + n.substring(17, 19) : n;
                    l.add(new SideMenu.Item("Run " + at + (r.equals(sRunLog) ? "  (this run)" : "") + "  - "
                                            + Math.max(1, r.length() >> 10) + " KB") {
                        @Override void run() { mLogSel = new File[] { r }; mMenu.close(); pickLogExport(); }
                    });
                }
                for (final File g : game) {
                    l.add(new SideMenu.Item("Game log " + g.getName() + "  - " + when(g) + ", "
                                            + Math.max(1, g.length() >> 10) + " KB") {
                        @Override void run() { mLogSel = new File[] { g }; mMenu.close(); pickLogExport(); }
                    });
                }
                if (game.length + runs.length > 1)
                    l.add(new SideMenu.Item("All " + (game.length + runs.length) + " logs") {
                        @Override void run() { mLogSel = null; mMenu.close(); pickLogExport(); }
                    });
                l.add(new SideMenu.Item("(the newest " + LOG_KEEP + " starts are kept)"));
                return l;
            }
        };
    }

    private void startRunLog() {
        try {
            File d = runLogDir(this);
            d.mkdirs();
            File[] old = d.listFiles((dir, n) -> n.startsWith("run_") && n.endsWith(".txt"));
            if (old != null && old.length >= LOG_KEEP) {
                java.util.Arrays.sort(old, (a, b) -> a.getName().compareTo(b.getName()));
                for (int i = 0; i <= old.length - LOG_KEEP; i++) old[i].delete();
            }
            File f = new File(d, "run_" + stamp() + ".txt");
            sRunLog = f;
            sLogcat = new ProcessBuilder("logcat", "-v", "time", "--pid=" + android.os.Process.myPid())
                .redirectErrorStream(true).redirectOutput(f).start();
        } catch (Exception e) {
            Log.e(TAG, "[LOG] run log not started: " + e);
        }
    }

    private void pickLogExport() { pickCreate(PICK_LOG_EXPORT, "text/plain", "gta2_log_" + stamp() + ".txt"); }

    /** Export: "" on success, else a sentence for the player. */
    private String exportLog(android.net.Uri u) {
        File[] logs = mLogSel;
        if (logs == null) {
            File[] game = gameLogs(), runs = runLogs();
            logs = new File[game.length + runs.length];
            System.arraycopy(game, 0, logs, 0, game.length);
            System.arraycopy(runs, 0, logs, game.length, runs.length);
        }
        if (logs.length == 0 || !logs[0].exists()) return "There is no log yet.";
        String ver = "?";
        try { ver = getPackageManager().getPackageInfo(getPackageName(), 0).versionName; } catch (Exception ignored) { }
        String drv = driverName(this);
        try (OutputStream o = getContentResolver().openOutputStream(u, "wt")) {
            if (o == null) return "The file could not be written.";
            StringBuilder h = new StringBuilder();
            h.append("Grand Theft Auto 2 Recompiled for Android ").append(ver).append('\n')
             .append("Device: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL)
             .append(Build.VERSION.SDK_INT >= 31 ? " (" + Build.SOC_MODEL + ")" : "").append(", Android ").append(Build.VERSION.RELEASE)
             .append(" (API ").append(Build.VERSION.SDK_INT).append(")\n")
             .append("Driver in use: ").append(drv != null ? drv : "system").append('\n')
             .append("RAM: ").append(totalRamMb()).append(" MB; free storage: ").append(getFilesDir().getUsableSpace() >> 20).append(" MB\n");
            o.write(h.toString().getBytes());
            byte[] buf = new byte[65536];
            for (File r : logs) {
                o.write(("\n===== " + r.getName() + " (" + when(r) + ") =====\n").getBytes());
                try (InputStream in = new java.io.FileInputStream(r)) {
                    int n;
                    while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
                }
            }
            Log.i(TAG, "[LOG] exported " + logs.length + " logs -> " + u);
            return "";
        } catch (Exception e) {
            Log.e(TAG, "[LOG] export failed: " + e);
            return "The log could not be exported: " + e.getMessage();
        }
    }

    private long totalRamMb() {
        android.app.ActivityManager.MemoryInfo mi = new android.app.ActivityManager.MemoryInfo();
        ((android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE)).getMemoryInfo(mi);
        return mi.totalMem >> 20;
    }

    // ---- Soundtracks (the toolkit template's, THPS 2X v2.0.2; MediaImport.java): BACK > Settings > Soundtracks -
    // "Import folder..." (the system folder picker; one album per folder that holds music, sub folders included), the
    // albums in media/ with their songs and size (tap = remove), and a restart afterwards: GTA 2 scans media/ when it
    // starts (its radio station MIXTAPE plays the albums).

    private int mediaTracks() { return getResources().getInteger(R.integer.media_tracks); }
    private File mediaDir() { return new File(userDir(this), "media"); }

    private SideMenu.Page soundtracksPage() {
        return new SideMenu.Page() {
            public String title() { return "Soundtracks"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Import folder...") { @Override void run() { mMenu.close(); pickMediaFolder(); } });
                for (final MediaImport.Album a : MediaImport.albums(mediaDir())) {
                    String more = a.songs > mediaTracks() ? "  - only the first " + mediaTracks() + " play" : "";
                    int cut = a.rel.lastIndexOf('/');        // the album's name as the game shows it, its folder after
                    String label = cut < 0 ? a.rel : a.rel.substring(cut + 1) + "  (" + a.rel.substring(0, cut) + ")";
                    l.add(new SideMenu.Item(label + "  - " + a.songs + (a.songs == 1 ? " song, " : " songs, ")
                                            + MediaImport.mb(a.bytes) + more) {
                        @Override void run() { confirmRemoveAlbum(a); }
                    });
                }
                l.add(new SideMenu.Item("(a folder with music files is one album; a folder of album folders gives one "
                                        + "album each - MP3, FLAC, Ogg Vorbis, WAV)"));
                l.add(new SideMenu.Item("(the radio station MIXTAPE plays them - choose the album in the game's SOUND "
                                        + "options; tap an album to remove it)"));
                return l;
            }
        };
    }

    private void pickMediaFolder() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        // opens in the device's Music folder (where music usually is); the player can go anywhere from there
        i.putExtra(android.provider.DocumentsContract.EXTRA_INITIAL_URI,
                   android.net.Uri.parse("content://com.android.externalstorage.documents/document/primary%3AMusic"));
        try {
            startActivityForResult(i, PICK_MEDIA);
        } catch (Exception e) {
            message("Soundtracks", "This device has no folder picker.");
        }
    }

    private void askRestart(String title, String text) {
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(title).setMessage(text + " The game reads the " + title.toLowerCase(java.util.Locale.ROOT)
                                        + " when it starts: restart it now?")
            .setPositiveButton("Restart now", (dlg, w) -> { restartApp(); System.exit(0); })
            .setNegativeButton("Later", null).show();
    }

    private void confirmRemoveAlbum(final MediaImport.Album a) {
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Soundtracks")
            .setMessage("Remove the album \"" + a.rel + "\" (" + a.songs + " songs, " + MediaImport.mb(a.bytes)
                        + ") from the app? The music in the folder you imported it from stays.")
            .setPositiveButton("Remove", (dlg, w) -> {
                MediaImport.remove(mediaDir(), a.rel);
                Log.i(TAG, "[MEDIA] album removed: " + a.rel);
                mMenu.refresh();
                askRestart("Soundtracks", "\"" + a.rel + "\" is removed.");
            })
            .setNegativeButton("Cancel", null).show();
    }

    /** The picked folder: scan it (in the background), tell what it holds and ask, then copy with a progress bar. */
    @SuppressWarnings("deprecation")
    private void importMedia(final android.net.Uri tree) {
        final android.app.ProgressDialog wait = new android.app.ProgressDialog(this, android.R.style.Theme_DeviceDefault_Dialog_Alert);
        wait.setTitle("Soundtracks");
        wait.setMessage("Looking at the folder...");
        wait.setCancelable(false);
        wait.show();
        new Thread(() -> {
            final MediaImport.Plan p = MediaImport.scan(getContentResolver(), tree);
            runOnUiThread(() -> { wait.dismiss(); askImport(p); });
        }, "media-scan").start();
    }

    private void askImport(final MediaImport.Plan p) {
        if (p.albums.isEmpty()) {
            message("Soundtracks", "There is no music the game can play in \"" + p.name + "\" (MP3, FLAC, Ogg Vorbis "
                    + "or WAV), neither in it nor in its sub folders.");
            return;
        }
        int songs = 0;
        StringBuilder big = new StringBuilder();
        for (java.util.Map.Entry<String, Integer> e : p.albums.entrySet()) {
            songs += e.getValue();
            if (e.getValue() > mediaTracks())
                big.append("\n- ").append(e.getKey().isEmpty() ? p.name : p.name + "/" + e.getKey()).append(": ")
                   .append(e.getValue()).append(" songs");
        }
        long free = mediaDir().getParentFile().getUsableSpace();
        if (p.bytes + (64L << 20) > free) {
            message("Soundtracks", "Not enough free space: the music needs " + MediaImport.mb(p.bytes) + ", the device "
                    + "has " + MediaImport.mb(free) + " free.");
            return;
        }
        int n = p.albums.size();
        StringBuilder msg = new StringBuilder();
        msg.append("\"").append(p.name).append("\": ").append(n).append(n == 1 ? " album, " : " albums, ").append(songs)
           .append(songs == 1 ? " song, " : " songs, ").append(MediaImport.mb(p.bytes)).append(".");
        if (p.skipped > 0) msg.append("\n").append(p.skipped).append(" other files (pictures, text, other formats) are left out.");
        if (big.length() > 0) msg.append("\n\nThe game plays at most ").append(mediaTracks())
                                 .append(" songs per album - only the first ones of these play:").append(big);
        if (new File(mediaDir(), p.name).exists())
            msg.append("\n\nThe app already has \"").append(p.name).append("\" - it is replaced.");
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Import soundtracks").setMessage(msg.toString())
            .setPositiveButton(new File(mediaDir(), p.name).exists() ? "Replace" : "Import", (dlg, w) -> copyMedia(p))
            .setNegativeButton("Cancel", null).show();
    }

    @SuppressWarnings("deprecation")
    private void copyMedia(final MediaImport.Plan p) {
        final android.app.ProgressDialog bar = new android.app.ProgressDialog(this, android.R.style.Theme_DeviceDefault_Dialog_Alert);
        final boolean[] cancel = { false };
        bar.setTitle("Importing \"" + p.name + "\"");
        bar.setProgressStyle(android.app.ProgressDialog.STYLE_HORIZONTAL);
        bar.setMax(1000);
        bar.setCancelable(false);
        bar.setButton(android.content.DialogInterface.BUTTON_NEGATIVE, "Cancel", (d, w) -> cancel[0] = true);
        bar.show();
        final File media = mediaDir();
        media.mkdirs();
        new Thread(() -> {
            final long[] last = { 0 };
            final String err = MediaImport.copy(getContentResolver(), p, media, (done, total, file) -> {
                long now = android.os.SystemClock.uptimeMillis();
                if (now - last[0] > 100) {
                    last[0] = now;
                    final int v = (int) (done * 1000 / Math.max(1, total));
                    runOnUiThread(() -> { bar.setProgress(v); bar.setMessage(file); });
                }
                return !cancel[0];
            });
            shareTree(media);
            runOnUiThread(() -> {
                bar.dismiss();
                if (err.equals("cancel")) { message("Soundtracks", "The import is cancelled - nothing was added."); return; }
                if (!err.isEmpty()) { message("Soundtracks", err); return; }
                Log.i(TAG, "[MEDIA] imported \"" + p.name + "\": " + p.files.size() + " files, " + p.bytes + " bytes, "
                      + p.albums.size() + " albums");
                int n = p.albums.size();
                askRestart("Soundtracks", "\"" + p.name + "\" is imported (" + n + (n == 1 ? " album)." : " albums)."));
            });
        }, "media-import").start();
    }

    // ---- Translations: BACK > Settings > Translations - GTA2-translations.pak (the release's extra file: more
    // languages, e.g. Portuguese) into the user folder, where the setup puts it too (maintainer 2026-12-05: an update
    // that only changes the app no longer shows the setup, so the pak needs a way in without it)

    private File transFile() { return new File(userDir(this), "GTA2-translations.pak"); }

    private SideMenu.Page translationsPage() {
        return new SideMenu.Page() {
            public String title() { return "Translations"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Import translations (.pak)...") { @Override void run() { mMenu.close(); pickTranslations(); } });
                File t = transFile();
                l.add(new SideMenu.Item(t.isFile() ? "Installed: GTA2-translations.pak  - " + MediaImport.mb(t.length())
                                                   : "Not installed"));
                l.add(new SideMenu.Item("(GTA2-translations.pak from the release page adds more languages - choose one "
                                        + "in the game: RECOMP OPTIONS > ENHANCEMENTS > LANGUAGE)"));
                return l;
            }
        };
    }

    private void pickTranslations() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");                                      // a .pak has no MIME type of its own
        i.putExtra(android.provider.DocumentsContract.EXTRA_INITIAL_URI, DOWNLOADS);
        try {
            startActivityForResult(i, PICK_TRANS);
        } catch (Exception e) {
            message("Translations", "This device has no file picker.");
        }
    }

    /** Copies the pak next to the old one and swaps it in only when it is a zip (the pak is one) and complete. */
    private void importTranslations(final android.net.Uri u) {
        final File dst = transFile(), tmp = new File(dst.getPath() + ".part");
        new Thread(() -> {
            String err = "";
            try (InputStream in = getContentResolver().openInputStream(u);
                 java.io.OutputStream out = new java.io.FileOutputStream(tmp)) {
                if (in == null) throw new IOException("no data");
                byte[] b = new byte[1 << 16];
                int n;
                while ((n = in.read(b)) > 0) out.write(b, 0, n);
            } catch (IOException e) {
                err = "The file could not be copied (" + e.getMessage() + ").";
            }
            if (err.isEmpty()) {
                try (java.util.zip.ZipFile z = new java.util.zip.ZipFile(tmp)) {
                    boolean gxt = false;
                    for (java.util.Enumeration<? extends java.util.zip.ZipEntry> e = z.entries(); e.hasMoreElements(); )
                        if (e.nextElement().getName().toLowerCase(java.util.Locale.ROOT).endsWith(".gxt")) gxt = true;
                    if (!gxt) err = "That is not GTA2-translations.pak (it holds no game texts).";
                } catch (IOException e) {
                    err = "That is not GTA2-translations.pak (not a .pak / zip file).";
                }
            }
            if (err.isEmpty() && !tmp.renameTo(dst)) err = "The file could not be stored (storage).";
            if (!err.isEmpty()) tmp.delete();
            Log.i(TAG, "[TRANS] import: " + (err.isEmpty() ? "ok, " + dst.length() + " bytes" : err));
            final String e2 = err;
            runOnUiThread(() -> {
                if (!e2.isEmpty()) { message("Translations", e2); return; }
                askRestart("Translations", "The translations are installed.");
            });
        }, "trans-import").start();
    }

    // ---- Shaders (ShaderImport.java): BACK > Settings > Shaders - "Import shader pack (.zip)..." / "Import folder..."
    // into shader/, the packs there with their size (tap = remove), a restart afterwards (the game reads shader/ when
    // it starts); the shader is chosen in the game: RECOMP OPTIONS > SHADERS.

    private File shaderDir() { return new File(userDir(this), "shader"); }

    private SideMenu.Page shadersPage() {
        return new SideMenu.Page() {
            public String title() { return "Shaders"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                l.add(new SideMenu.Item("Import shader pack (.zip file)...") {
                    @Override void run() { mMenu.close(); pickShaders(false); }
                });
                l.add(new SideMenu.Item("Import unpacked shader folder...") { @Override void run() { mMenu.close(); pickShaders(true); } });
                for (final ShaderImport.Pack k : ShaderImport.packs(shaderDir()))
                    l.add(new SideMenu.Item(k.name + "  - " + MediaImport.mb(k.bytes)) {
                        @Override void run() { confirmRemoveShaders(k); }
                    });
                l.add(new SideMenu.Item("(RetroArch slang shaders, e.g. libretro's slang-shaders zip - choose one in the "
                                        + "game: RECOMP OPTIONS > SHADERS; tap a pack to remove it)"));
                return l;
            }
        };
    }

    private void pickShaders(boolean folder) {
        Intent i;
        if (folder) {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        } else {
            i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");                                  // some providers do not type zips as application/zip
            i.putExtra(Intent.EXTRA_MIME_TYPES, new String[] { "application/zip", "application/x-zip-compressed",
                                                               "application/octet-stream" });
        }
        i.putExtra(android.provider.DocumentsContract.EXTRA_INITIAL_URI, DOWNLOADS);
        try {
            startActivityForResult(i, folder ? PICK_SHADER_DIR : PICK_SHADER_ZIP);
        } catch (Exception e) {
            message("Shaders", "This device has no file picker.");
        }
    }

    private void confirmRemoveShaders(final ShaderImport.Pack k) {
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Shaders")
            .setMessage("Remove the shader pack \"" + k.name + "\" (" + MediaImport.mb(k.bytes) + ") from the app? "
                        + "The file you imported it from stays.")
            .setPositiveButton("Remove", (dlg, w) -> {
                ShaderImport.remove(shaderDir(), gameLogDir(this), k);
                Log.i(TAG, "[SHADER] pack removed: " + k.name);
                mMenu.refresh();
                askRestart("Shaders", "\"" + k.name + "\" is removed.");
            })
            .setNegativeButton("Cancel", null).show();
    }

    @SuppressWarnings("deprecation")
    private void importShaders(final android.net.Uri u, final boolean folder) {
        final android.app.ProgressDialog wait = new android.app.ProgressDialog(this, android.R.style.Theme_DeviceDefault_Dialog_Alert);
        wait.setTitle("Shaders");
        wait.setMessage(folder ? "Looking at the folder..." : "Looking at the file...");
        wait.setCancelable(false);
        wait.show();
        new Thread(() -> {
            final ShaderImport.Plan p = folder ? ShaderImport.folder(getContentResolver(), u)
                                               : ShaderImport.zip(getContentResolver(), u);
            runOnUiThread(() -> { wait.dismiss(); askImportShaders(p, folder); });
        }, "shader-scan").start();
    }

    private void askImportShaders(final ShaderImport.Plan p, boolean folder) {
        if (p == null) { message("Shaders", "That is not a .zip file - a shader pack comes as a .zip or a folder."); return; }
        if (folder && p.presets == 0) {
            message("Shaders", "There are no shader presets (.slangp) in \"" + p.name + "\" or its sub folders. A "
                    + "shader pack in a .zip: use \"Import shader pack (.zip file)...\".");
            return;
        }
        long free = shaderDir().getParentFile().getUsableSpace();
        long need = p.bytes * (p.zip ? 3 : 1) + (64L << 20);   // a zip is unpacked once more by the game
        if (need > free) {
            message("Shaders", "Not enough free space: the shaders need about " + MediaImport.mb(need) + ", the device "
                    + "has " + MediaImport.mb(free) + " free.");
            return;
        }
        File dst = ShaderImport.target(shaderDir(), p);
        String msg = "\"" + p.name + "\": " + MediaImport.mb(p.bytes)
                     + (p.zip ? " (the game unpacks it at its next start)." : ", " + p.presets + " presets.")
                     + (dst.exists() ? "\n\nThe app already has it - it is replaced." : "");
        new android.app.AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle("Import shaders").setMessage(msg)
            .setPositiveButton(dst.exists() ? "Replace" : "Import", (dlg, w) -> copyShaders(p))
            .setNegativeButton("Cancel", null).show();
    }

    @SuppressWarnings("deprecation")
    private void copyShaders(final ShaderImport.Plan p) {
        final android.app.ProgressDialog bar = new android.app.ProgressDialog(this, android.R.style.Theme_DeviceDefault_Dialog_Alert);
        final boolean[] cancel = { false };
        bar.setTitle("Importing \"" + p.name + "\"");
        bar.setProgressStyle(android.app.ProgressDialog.STYLE_HORIZONTAL);
        bar.setMax(1000);
        bar.setCancelable(false);
        bar.setButton(android.content.DialogInterface.BUTTON_NEGATIVE, "Cancel", (d, w) -> cancel[0] = true);
        bar.show();
        final File shader = shaderDir();
        shader.mkdirs();
        new Thread(() -> {
            final long[] last = { 0 };
            final String err = ShaderImport.copy(getContentResolver(), p, shader, (done, total, file) -> {
                long now = android.os.SystemClock.uptimeMillis();
                if (now - last[0] > 100) {
                    last[0] = now;
                    final int v = (int) (done * 1000 / Math.max(1, total));
                    runOnUiThread(() -> { bar.setProgress(v); bar.setMessage(file); });
                }
                return !cancel[0];
            });
            shareTree(shader);
            runOnUiThread(() -> {
                bar.dismiss();
                if (err.equals("cancel")) { message("Shaders", "The import is cancelled - nothing was added."); return; }
                if (!err.isEmpty()) { message("Shaders", err); return; }
                Log.i(TAG, "[SHADER] imported \"" + p.name + "\": " + p.rel.size() + " files, " + p.bytes + " bytes");
                askRestart("Shaders", "\"" + p.name + "\" is imported.");
            });
        }, "shader-import").start();
    }

    // ---- Graphics driver: the system driver or a Turnip package the player added (.adpkg.zip, e.g. purple-turnip).
    // Up to MAX_DRIVERS packages are kept, each unpacked in its own folder <files>/drivers/<n>/ (the .so + meta.json).
    // The one in use is a copy in <files>/turnip/ with driver.txt (line 1 the library's file name - what
    // vkshim/vulkan_port.c reads -, line 2 the display name, line 3 the kept folder it came from). The Vulkan library
    // picks its driver once per process, so every switch restarts the game (RestartActivity).
    private static final int MAX_DRIVERS = 5;

    static File driversDir(Context ctx) { return new File(ctx.getFilesDir(), "drivers"); }
    static File turnipDir(Context ctx) { return new File(ctx.getFilesDir(), "turnip"); }

    /** The kept driver folders, by number. */
    private File[] keptDrivers() { return keptDrivers(this); }

    static File[] keptDrivers(Context ctx) {
        File[] d = driversDir(ctx).listFiles(f -> f.isDirectory() && f.getName().matches("[0-9]+")
                                                  && new File(f, "meta.json").isFile());
        if (d == null) return new File[0];
        java.util.Arrays.sort(d, (a, b) -> Integer.compare(Integer.parseInt(a.getName()), Integer.parseInt(b.getName())));
        return d;
    }

    /** meta.json "name" (+ "driverVersion"), else null. */
    private static String metaName(File dir) {
        try {
            org.json.JSONObject j = new org.json.JSONObject(readText(new File(dir, "meta.json")));
            String n = j.optString("name", "").trim();
            if (n.isEmpty()) return null;
            String v = j.optString("driverVersion", "").trim();
            return v.isEmpty() ? n : n + " " + v;
        } catch (Exception e) { return null; }
    }

    private static String metaLib(File dir) {
        try {
            String lib = new org.json.JSONObject(readText(new File(dir, "meta.json"))).optString("libraryName", "");
            return lib.isEmpty() ? null : new File(lib).getName();
        } catch (Exception e) { return null; }
    }

    static String keptDriverName(File dir) {
        String n = metaName(dir);
        if (n != null) return n;
        String lib = metaLib(dir);
        return lib != null ? lib : "Driver " + dir.getName();
    }

    /** The driver in use: null = the system driver; else meta.json's name in turnip/, else driver.txt's library. */
    static String driverName(Context ctx) {
        File dir = turnipDir(ctx);
        String[] l = readText(new File(dir, "driver.txt")).split("\n");
        if (l[0].trim().isEmpty() || !new File(dir, l[0].trim()).isFile()) return null;
        String n = metaName(dir);
        return n != null ? n : l[0].trim();
    }

    /** The kept folder the driver in use came from (driver.txt line 3), "" if none. */
    private String driverSlotInUse() {
        if (driverName(this) == null) return "";
        String[] l = readText(new File(turnipDir(this), "driver.txt")).split("\n");
        return l.length > 2 ? l[2].trim() : "";
    }

    private SideMenu.Page driverPage() {
        return new SideMenu.Page() {
            public String title() { return "Graphics driver"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                final String drv = driverName(Gta2Activity.this), inUse = driverSlotInUse();
                l.add(new SideMenu.Item("In use: " + (drv != null ? drv : "System driver")));
                File[] kept = keptDrivers();
                for (final File k : kept) {
                    final boolean cur = k.getName().equals(inUse);
                    l.add(new SideMenu.Item(keptDriverName(k) + (cur ? "  (in use)" : "")) {
                        @Override void run() { if (!cur) switchToKept(k.getName()); }
                    });
                }
                if (kept.length < MAX_DRIVERS)
                    l.add(new SideMenu.Item("Add driver (.adpkg.zip)...") {
                        @Override void run() { mMenu.close(); pickOpen(PICK_DRIVER); }
                    });
                else
                    l.add(new SideMenu.Item("(" + MAX_DRIVERS + " drivers kept - remove one to add another)"));
                if (kept.length > 0)
                    l.add(new SideMenu.Item("Remove a kept driver...") { @Override void run() { mMenu.push(removeDriverPage()); } });
                l.add(new SideMenu.Item("Use system driver" + (drv == null ? "  (in use)" : "")) {
                    @Override void run() {
                        if (drv == null) return;
                        new File(turnipDir(Gta2Activity.this), "driver.txt").delete();
                        Log.i(TAG, "[DRIVER] system driver chosen");
                        restartApp();
                        System.exit(0);
                    }
                });
                l.add(new SideMenu.Item("(the game restarts to switch the driver)"));
                return l;
            }
        };
    }

    private SideMenu.Page removeDriverPage() {
        return new SideMenu.Page() {
            public String title() { return "Remove a kept driver"; }
            public java.util.List<SideMenu.Item> items() {
                java.util.List<SideMenu.Item> l = new java.util.ArrayList<>();
                final String inUse = driverSlotInUse();
                for (final File k : keptDrivers()) {
                    final String name = keptDriverName(k);
                    final boolean cur = k.getName().equals(inUse);
                    l.add(new SideMenu.Item("Remove " + name + (cur ? "  (in use)" : "")) {
                        @Override void run() {
                            new android.app.AlertDialog.Builder(Gta2Activity.this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                                .setTitle("Graphics driver")
                                .setMessage("Remove " + name + " from the kept drivers?" + (cur ? " It stays in use until "
                                            + "you choose another driver." : ""))
                                .setPositiveButton("Remove", (dlg, w) -> {
                                    deleteTree(k);
                                    if (cur) {          // the copy in turnip/ stays in use, no longer tied to a kept folder
                                        File txt = new File(turnipDir(Gta2Activity.this), "driver.txt");
                                        String[] t = readText(txt).split("\n");
                                        try (OutputStream o = new FileOutputStream(txt)) {
                                            o.write((t[0].trim() + "\n" + (t.length > 1 ? t[1].trim() : "") + "\n").getBytes());
                                        } catch (IOException ignored) { }
                                    }
                                    Log.i(TAG, "[DRIVER] removed kept driver " + k.getName() + " (" + name + ")");
                                    mMenu.back();
                                })
                                .setNegativeButton("Cancel", null)
                                .show();
                        }
                    });
                }
                if (l.isEmpty()) l.add(new SideMenu.Item("No driver kept"));
                return l;
            }
        };
    }

    /** A kept driver into turnip/ (a copy: removing the kept one later never breaks the one in use), then restart. */
    private void switchToKept(String slot) {
        String err = activateKept(this, slot);
        if (!err.isEmpty()) { message("Graphics driver", err); return; }
        restartApp();
        System.exit(0);
    }

    /** The kept driver drivers/<slot> made the one in use (a copy in turnip/ with driver.txt); "" or a sentence.
     *  (The game picks its driver once per process: the caller restarts it - or, the setup, starts it after.) */
    static String activateKept(Context ctx, String slot) {
        File src = new File(driversDir(ctx), slot), dst = turnipDir(ctx);
        String lib = metaLib(src);
        if (lib == null || !new File(src, lib).isFile()) return "This driver package is incomplete. Please remove it and add it again.";
        File tmp = new File(ctx.getFilesDir(), "data/tmp/turnip_new");
        deleteTree(tmp);
        try {
            copyTree(src, tmp);
            try (OutputStream o = new FileOutputStream(new File(tmp, "driver.txt"))) {
                o.write((lib + "\n" + keptDriverName(src) + "\n" + slot + "\n").getBytes());
            }
        } catch (IOException e) {
            deleteTree(tmp);
            return "The driver could not be installed (storage): " + e.getMessage();
        }
        deleteTree(dst);
        if (!tmp.renameTo(dst)) { deleteTree(tmp); return "The driver could not be installed (storage)."; }
        Log.i(TAG, "[DRIVER] chosen: " + keptDriverName(src) + " (" + lib + ", kept " + slot + ")");
        return "";
    }

    /** Turnip drivers run only on Adreno GPUs (Qualcomm SoCs); on any other GPU the game would end at its first
     *  Vulkan call. Android 12+ names the SoC maker; older: allowed. */
    static boolean maybeAdreno() {
        if (Build.VERSION.SDK_INT < 31) return true;
        String m = Build.SOC_MANUFACTURER;
        if (m == null || m.isEmpty() || m.equalsIgnoreCase("unknown")) return true;
        m = m.toLowerCase(java.util.Locale.ROOT);
        return m.contains("qti") || m.contains("qualcomm");
    }

    /** An adrenotools .adpkg.zip (meta.json + the driver .so) the player picked, unpacked into the lowest free
     *  drivers/<n>/. Returns "" on success (slot[0] = the folder's name), else a sentence for the player. */
    private String importDriver(android.net.Uri uri, String[] slot) { return importDriver(this, uri, slot); }

    static String importDriver(Context ctx, android.net.Uri uri, String[] slot) {
        if (!maybeAdreno())
            return "Turnip drivers work only on Adreno GPUs (Snapdragon). This device has a " + Build.SOC_MANUFACTURER
                   + " " + Build.SOC_MODEL + ". Please keep the system driver.";
        File[] kept = keptDrivers(ctx);
        if (kept.length >= MAX_DRIVERS) return MAX_DRIVERS + " drivers are kept already - please remove one first.";
        File tmp = new File(ctx.getFilesDir(), "data/tmp/driver_new");
        deleteTree(tmp);
        tmp.mkdirs();
        String lib;
        try (InputStream in = ctx.getContentResolver().openInputStream(uri);
             java.util.zip.ZipInputStream z = new java.util.zip.ZipInputStream(in)) {
            java.util.zip.ZipEntry e;
            while ((e = z.getNextEntry()) != null) {
                String n = new File(e.getName()).getName();      // flat: no folders, no ".."
                if (e.isDirectory() || !(n.equals("meta.json") || n.endsWith(".so"))) continue;
                try (OutputStream o = new FileOutputStream(new File(tmp, n))) {
                    byte[] buf = new byte[65536];
                    int r;
                    while ((r = z.read(buf)) > 0) o.write(buf, 0, r);
                }
            }
            if (!new File(tmp, "meta.json").exists()) {
                deleteTree(tmp);
                return "This file is not a driver package (no meta.json). Please choose a Turnip .adpkg.zip.";
            }
            lib = metaLib(tmp);
            if (lib == null || !new File(tmp, lib).exists()) {
                deleteTree(tmp);
                return "The driver package names a library it does not contain.";
            }
        } catch (Exception ex) {
            deleteTree(tmp);
            Log.e(TAG, "[DRIVER] cannot import " + uri + ": " + ex);
            return "The driver package could not be read: " + ex.getMessage();
        }
        // the same package twice (same name, same library size): not kept again
        String name = keptDriverName(tmp);
        long size = new File(tmp, lib).length();
        for (File k : kept) {
            String kl = metaLib(k);
            if (name.equals(keptDriverName(k)) && kl != null && new File(k, kl).length() == size) {
                deleteTree(tmp);
                return name + " is kept already.";
            }
        }
        java.util.Set<String> used = new java.util.HashSet<>();
        for (File k : kept) used.add(k.getName());
        File[] all = driversDir(ctx).listFiles();                   // also half-made folders (no meta.json)
        if (all != null) for (File a : all) used.add(a.getName());
        int n = 1;
        while (used.contains(String.valueOf(n))) n++;
        File dst = new File(driversDir(ctx), String.valueOf(n));
        driversDir(ctx).mkdirs();
        if (!tmp.renameTo(dst)) { deleteTree(tmp); return "The driver could not be stored (storage)."; }
        slot[0] = dst.getName();
        Log.i(TAG, "[DRIVER] kept " + name + " (" + lib + ") as drivers/" + slot[0]);
        return "";
    }

    /** The driver switch and the saves import: an app cannot exec itself, and a PendingIntent alarm is a blocked
     *  background start on Android 14+ (Orta, S23 2026-11-13) - so RestartActivity (its own process) is started now,
     *  while this one is in the foreground; the caller ends this process right after, RestartActivity waits for that
     *  and starts the game again. */
    public void restartApp() {
        Intent i = new Intent(this, RestartActivity.class);
        i.putExtra(RestartActivity.EXTRA_PID, android.os.Process.myPid());
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        startActivity(i);
    }
}
