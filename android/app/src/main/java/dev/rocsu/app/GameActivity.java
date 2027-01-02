package dev.rocsu.app;

import android.app.Activity;
import android.app.Dialog;
import android.app.Presentation;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.hardware.display.DisplayManager;
import android.os.BatteryManager;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.Process;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.text.InputFilter;
import android.text.InputType;
import android.view.Display;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewGroup.LayoutParams;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.text.DateFormat;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * The screen a program draws on, and the menu of a running game. It lives in its own process, together with the program, so a crash cannot
 * close the app. Android can hand a window only to an activity, which is why this is not a child process like the others.
 */
public class GameActivity extends Activity implements SurfaceHolder.Callback, GameMenu.Host {
    static { System.loadLibrary("rocsu_app"); }
    static final String COMMAND = "command", TEXT = "text";      // what to run, and the file for everything it says
    static final String TITLE = "title", OPENED = "opened", LOG = "log", COVER = "cover";  // the game's name; and files: the log so far, and the game's picture
    static final int ENDED = RESULT_FIRST_USER, LEFT = ENDED + 256;  // ENDED + the exit code; or the user left. RESULT_CANCELED: it crashed

    private native void run(Surface window, String text, String[] command);  // comes back only through ended()
    private native void loseWindow();
    private native void newWindow(Surface window);
    private native void padWindow(Surface window);  // for the GamePad's picture on the other screen; null: it goes away
    private native void pause(boolean on);
    private native void look(int shape, boolean sharp, boolean smooth);
    private native int preparing();  // thousandths of what the last runs drew, or -1
    private native boolean numbers(long[] to);  // milliseconds played, pictures, draws, draws left out, pictures made in between
    private static native void press(int buttons);  // all that are down, in the Wii U's numbers
    private static native void move(float x, float y, float rightX, float rightY);
    private static native void touch(float x, float y, boolean down);  // a finger on the GamePad's screen, 0 to 1 from the left and the top
    private static native void feel(int sense, float x, float y, float z, float w, int turned, long time);  // 0: force, 1: turning, 2: place
    private static native void still(boolean flat);  // no sensors any more; flat: as if it lay on a table
    private static native int shake();   // waits until the game wants a vibration: milliseconds << 8 | strength. No milliseconds: stop
    private static native void calm();   // stop shaking
    private static native String[] asked();  // waits until the game wants a text: see app.cpp
    private static native void typed(int number, String text, boolean ok);
    private static native void blow(boolean on);  // into the microphone
    private native void report();  // writes down how far the program came

    private static final int PLUS_AND_MINUS = 0xC;
    private boolean started, game;  // game: it has a menu, and B belongs to it
    private final java.util.Set<Integer> keys = new java.util.HashSet<>(), axes = new java.util.HashSet<>();  // what is down: keys, and the ones that some gamepads send as an axis
    private int finger = -1;             // the one that touches the game's picture
    private int stickX, stickY;          // where the stick points in the menu
    private final Handler clock = new Handler(Looper.getMainLooper());
    private final Runnable held = () -> { if (!game) leave(); else if (this.settings.get(PlaySettings.Choice.HOLD) == 0) openMenu(); };
    private final Runnable second = this::everySecond;

    private PlaySettings settings;
    private FrameLayout main, stage;      // all of the first screen; and the game's picture with what lies on top of it
    private SurfaceView view;
    private Filter filter;
    private TextView overlay;
    private LinearLayout waiting;         // while the drawings of the last runs are prepared
    private ProgressBar bar;
    private View loading;                 // a sign that a game with a black picture is not stuck
    private long dark, began;             // since when it is black; and when the game began to run
    private Lower lower;                  // the second screen, or null
    private GameMenu menu;
    private boolean menuOpen, paused, hasWindow, visible;
    private String title = "";
    private File saves, played, picture;  // the game's saves; how long it was played; and where the user left off
    private Bitmap cover, leftOff;
    private long before, lastPlayed, counted;  // milliseconds of all earlier sessions; when the last one was; how much of this one is written down
    private final long[] now = new long[5];
    private long lastPictures, lastTime, lastDraws, lastLeft, lastBetween;
    private double speed = -1, skipped = -1, between = 0;  // between: pictures that smooth motion made
    private boolean driverWorks;  // it has shown pictures

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state != null) { setResult(LEFT); finish(); return; }  // Android ended our process: there is no program any more
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setDecorFitsSystemWindows(false);
        for (String word : getIntent().getStringArrayExtra(COMMAND)) {
            game |= word.equals("skip");
            if (word.startsWith("save=")) saves = new File(word.substring(5));
        }
        game &= saves != null;
        settings = new PlaySettings(this, saves == null ? "" : saves.getName());
        if (getIntent().getStringExtra(TITLE) != null) title = getIntent().getStringExtra(TITLE);
        stage = new FrameLayout(this);
        stage.setBackgroundColor(Color.BLACK);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        if (game) view.setOnTouchListener((v, e) -> touched(v, e));
        stage.addView(view);
        stage.addView(filter = new Filter(this));
        overlay = Look.text(this, "", 14, 700, Look.QUARTZ);
        overlay.setPadding(dp(10), dp(6), dp(10), dp(6));
        overlay.setBackgroundColor(0x99000000);
        overlay.setVisibility(View.GONE);
        stage.addView(overlay, new FrameLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
        if (game) {
            waiting = new LinearLayout(this);
            waiting.setOrientation(LinearLayout.VERTICAL);
            waiting.setGravity(android.view.Gravity.CENTER);
            TextView head = Look.text(this, "Getting the graphics ready", 22, 700, Look.QUARTZ), why = Look.text(this, "So the game does not stutter when things appear that you have seen before", 14, 400, Look.QUARTZ);
            bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            bar.setMax(1000);
            bar.setProgressTintList(android.content.res.ColorStateList.valueOf(Look.QUARTZ));
            LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(dp(320), dp(24));
            wide.topMargin = dp(14);
            waiting.addView(head); waiting.addView(why); waiting.addView(bar, wide);
            for (TextView t : new TextView[]{head, why}) t.setGravity(android.view.Gravity.CENTER);
            waiting.setVisibility(View.GONE);
            stage.addView(waiting);
            LinearLayout sign = new LinearLayout(this);
            sign.setGravity(Gravity.CENTER_VERTICAL);
            sign.addView(new ProgressBar(this), new LinearLayout.LayoutParams(dp(24), dp(24)));
            TextView words = Look.text(this, "The game is loading", 15, 500, Look.QUARTZ);
            words.setPadding(dp(10), 0, 0, 0);
            sign.addView(words);
            sign.setVisibility(View.GONE);
            FrameLayout.LayoutParams corner = new FrameLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.RIGHT);
            corner.setMargins(0, 0, dp(22), dp(18));
            stage.addView(loading = sign, corner);
            clock.post(this::showWaiting);
        }
        main = new FrameLayout(this);
        main.setBackgroundColor(Color.BLACK);
        main.addView(stage);
        setContentView(main);
        WindowInsetsController bars = getWindow().getInsetsController();
        if (bars != null) {
            bars.hide(WindowInsets.Type.systemBars());
            bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
        if (!game) return;
        sounds = new Sounds(this);
        new Thread(this::shaking, "vibration").start();
        new Thread(() -> { for (;;) { String[] a = asked(); runOnUiThread(() -> type(Integer.parseInt(a[0]), a[1], a[2], Integer.parseInt(a[3]), a[4].equals("1"))); } }, "typing").start();
        remember();
        Toast.makeText(this, "The Back button opens the menu", Toast.LENGTH_LONG).show();
        changed();
    }
    private int dp(float v) { return Look.dp(this, v); }

    // --- the window. It may go away and come back: the game rests meanwhile -------------------------

    @Override public void surfaceCreated(SurfaceHolder holder) {
        hasWindow = true;
        holder.getSurface().setFrameRate(60, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);  // a faster screen only costs battery
        if (started) newWindow(holder.getSurface());
        rest();
        if (started) return;
        started = true;
        Surface window = holder.getSurface();
        String text = getIntent().getStringExtra(TEXT);
        String[] command = getIntent().getStringArrayExtra(COMMAND);
        new Thread(null, () -> run(window, text, command), "program", 8 << 20).start();
    }
    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) { }
    /** The window must not be used after this returns. */
    @Override public void surfaceDestroyed(SurfaceHolder holder) { hasWindow = false; rest(); loseWindow(); }
    private void rest() { boolean rests = paused || !hasWindow || !visible; pause(rests); if (game) { sense(!rests); if (rests) calm(); } lastTime = 0; }

    @Override protected void onStart() {
        super.onStart();
        if (isFinishing()) return;
        visible = true;
        getSystemService(DisplayManager.class).registerDisplayListener(screens, null);
        arrangeScreens();
        rest();
        everySecond();
    }
    @Override protected void onStop() {
        if (visible) {
            visible = false;
            clock.removeCallbacks(second);
            getSystemService(DisplayManager.class).unregisterDisplayListener(screens);
            letGo();
            rest();
            writePlayed();
            arrangeScreens();
        }
        super.onStop();
    }
    /** Called by the program's thread. */
    private void ended(int code) { runOnUiThread(() -> { if (!isFinishing()) { writePlayed(); setResult(ENDED + (code & 255)); finish(); } }); }
    private void leave() { if (isFinishing()) return; writePlayed(); report(); setResult(LEFT); finish(); }

    // --- screens ------------------------------------------------------------------------------------

    private final DisplayManager.DisplayListener screens = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { arrangeScreens(); }
        @Override public void onDisplayRemoved(int id) { arrangeScreens(); }
        @Override public void onDisplayChanged(int id) {}
    };
    /** The second screen's window. It never takes the gamepad away from the game. */
    private static final class Lower extends Presentation {
        final FrameLayout root;
        Lower(Context c, Display d) {
            super(c, d, android.R.style.Theme_DeviceDefault_NoActionBar);
            root = new FrameLayout(getContext());
        }
        @Override protected void onCreate(Bundle state) {
            super.onCreate(state);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            setCancelable(false);
            root.setBackgroundColor(Color.BLACK);
            setContentView(root);
        }
    }
    private Display otherScreen() {
        DisplayManager all = getSystemService(DisplayManager.class);
        for (String kind : new String[] {DisplayManager.DISPLAY_CATEGORY_PRESENTATION, null})
            for (Display d : all.getDisplays(kind)) if (getDisplay() != null && d.getDisplayId() != getDisplay().getDisplayId() && (d.getFlags() & Display.FLAG_PRIVATE) == 0) return d;
        return null;
    }
    /** Puts the game on one screen and the menu on the other; or the menu on top of the game, if there is only one. */
    private void arrangeScreens() {
        if (!game) return;
        Display d = visible ? otherScreen() : null;
        if (lower != null && (d == null || !lower.isShowing() || lower.getDisplay().getDisplayId() != d.getDisplayId())) {
            Lower old = lower;
            lower = null;
            if (stage.getParent() == old.root) move(stage, main);
            old.root.removeAllViews();
            try { old.dismiss(); } catch (RuntimeException e) { /* its screen is gone already */ }
        }
        if (lower == null && d != null) {
            Lower l = new Lower(this, d);
            try { l.show(); lower = l; } catch (RuntimeException e) { /* then there is one screen */ }
        }
        boolean swapped = lower != null && settings.get(PlaySettings.Choice.SCREENS) == 1;
        FrameLayout forGame = swapped ? lower.root : main, rest = swapped ? main : lower != null ? lower.root : null;
        if (stage.getParent() != forGame) move(stage, forGame);
        for (FrameLayout f : new FrameLayout[] {main, lower == null ? null : lower.root})
            if (f != null) for (int k = f.getChildCount() - 1; k >= 0; k--) if (f.getChildAt(k) != stage) f.removeViewAt(k);
        menu = null;
        if (menuOpen) {
            FrameLayout to = rest != null ? rest : main;
            Context c = to == main ? this : lower.getContext();
            if (rest != null) to.addView(new BackdropView(c, 6));
            menu = new GameMenu(c, this);
            if (rest == null) menu.setBackgroundColor(0xE60A0F33);
            to.addView(menu);
        } else if (rest != null && settings.get(PlaySettings.Choice.IDLE) == 2) {
            SurfaceView pad = new SurfaceView(rest == main ? this : lower.getContext());
            pad.getHolder().addCallback(new SurfaceHolder.Callback() {
                @Override public void surfaceCreated(SurfaceHolder h) { padWindow(h.getSurface()); }
                @Override public void surfaceChanged(SurfaceHolder h, int format, int width, int height) { }
                @Override public void surfaceDestroyed(SurfaceHolder h) { padWindow(null); }
            });
            pad.setOnTouchListener((v, e) -> touched(v, e));
            pad.setFocusable(false);
            rest.addView(pad);
        } else if (rest != null) {
            View quiet = quiet(rest == main ? this : lower.getContext());
            quiet.setOnClickListener(v -> openMenu());
            quiet.setFocusable(false);
            rest.addView(quiet);
        }
    }
    private static void move(View v, FrameLayout to) { if (v.getParent() != null) ((ViewGroup) v.getParent()).removeView(v); to.addView(v, 0); }
    /** The other screen while the user plays, without the GamePad's picture. Black needs no battery on a screen whose points shine by themselves. */
    private View quiet(Context c) {
        LinearLayout v = new LinearLayout(c);
        v.setOrientation(LinearLayout.VERTICAL);
        v.setGravity(Gravity.CENTER);
        v.setPadding(dp(24), dp(24), dp(24), dp(24));
        if (settings.get(PlaySettings.Choice.IDLE) == 0) return v;
        TextView name = Look.text(c, title, 24, 700, Look.QUARTZ), hint = Look.text(c, "Touch here or press Back for the menu", 14, 500, Look.HAZE);
        name.setGravity(Gravity.CENTER);
        hint.setGravity(Gravity.CENTER);
        hint.setPadding(0, dp(8), 0, 0);
        v.addView(name);
        v.addView(hint);
        return v;
    }

    // --- the menu -----------------------------------------------------------------------------------

    private void openMenu() {
        if (menuOpen || isFinishing()) return;
        menuOpen = true;
        sounds.play(Sounds.Sound.SETTINGS);
        stickX = stickY = 0;
        letGo();
        takePicture();
        paused = settings.get(PlaySettings.Choice.PAUSES) == 0;
        rest();
        arrangeScreens();
        menu.opened();
    }
    @Override public void back() {
        sounds.play(Sounds.Sound.BACK);
        menuOpen = paused = false;
        arrangeScreens();
        rest();
    }
    @Override public void pause() { paused = !paused; rest(); if (menu != null) menu.refresh(); }
    @Override public void stop() { leave(); }
    @Override public void arrange() {
        if (lower == null) { menu.say("There is only one screen."); return; }
        settings.next(PlaySettings.Choice.SCREENS);
        arrangeScreens();
    }
    @Override public void share() {
        report();
        String s = read(getIntent().getStringExtra(LOG)) + read(getIntent().getStringExtra(TEXT));
        String opened = getIntent().getStringExtra(OPENED);
        if (opened != null) try { MainActivity.shareLog(this, Logs.save(MainActivity.logFolder(), title, s, opened), () -> shareText(s)); return; } catch (IOException e) { /* no access to files yet */ }
        shareText(s);
    }
    private void shareText(String s) {
        if (s.length() > 12_000) s = s.substring(0, 2_500) + "\n(too much text: a part is left out here)\n" + s.substring(s.length() - 9_500);  // what comes after is often cut off on the way
        startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, s), "Share the log"));
    }
    private static String read(String path) {
        try { return path == null ? "" : new String(Files.readAllBytes(new File(path).toPath()), "UTF-8"); } catch (IOException e) { return "(" + e + ")\n"; }
    }
    /** Copies the save into one .zip. The game rests meanwhile, so it cannot change a file halfway. */
    @Override public void backUp() {
        if (countSave()[0] == 0) { menu.say("This game has not saved anything yet."); return; }
        paused = true;
        rest();
        menu.refresh();
        menu.say("Backing up...");
        new Thread(() -> {
            String done;
            try {
                Thread.sleep(300);  // until the game really rests
                String name = title.replaceAll("[^A-Za-z0-9 ]", "").trim();
                File folder = backups();
                Files.createDirectories(folder.toPath());
                File to = new File(folder, (name.isEmpty() ? saves.getName() : name) + " " + new SimpleDateFormat("yyyy-MM-dd HH-mm-ss", Locale.ROOT).format(new Date()) + ".zip");
                File part = new File(to.getPath() + ".part");
                try (ZipOutputStream out = new ZipOutputStream(Files.newOutputStream(part.toPath())); java.util.stream.Stream<java.nio.file.Path> all = Files.walk(saves.toPath())) {
                    for (java.nio.file.Path p : (Iterable<java.nio.file.Path>) all.filter(Files::isRegularFile)::iterator) {
                        out.putNextEntry(new ZipEntry(saves.toPath().relativize(p).toString()));
                        Files.copy(p, out);
                        out.closeEntry();
                    }
                }
                Files.move(part.toPath(), to.toPath(), StandardCopyOption.ATOMIC_MOVE);
                note("backup", Long.toString(System.currentTimeMillis()));
                done = "Saved in " + to.getPath().replace(Environment.getExternalStorageDirectory().getPath() + "/", "");
            } catch (IOException | InterruptedException | RuntimeException e) { done = "Failed: " + e.getMessage(); }
            String say = done;
            runOnUiThread(() -> { if (menu != null) { menu.refresh(); menu.say(say); } });
        }).start();
    }
    private File backups() {
        return Environment.isExternalStorageManager() ? new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS), "RocsU saves") : new File(getExternalFilesDir(null), "RocsU saves");
    }

    // --- what the menu shows ------------------------------------------------------------------------

    private File note(String name) { return new File(played.getPath() + "." + name); }
    private void note(String name, String text) throws IOException {
        File part = note(name + ".part");
        Files.write(part.toPath(), text.getBytes("UTF-8"));
        Files.move(part.toPath(), note(name).toPath(), StandardCopyOption.ATOMIC_MOVE);
    }
    private long number(String name) { try { return Long.parseLong(read(note(name).getPath()).trim()); } catch (NumberFormatException e) { return 0; } }
    private void remember() {
        File dir = new File(getFilesDir(), "played");
        dir.mkdirs();
        played = new File(dir, saves.getName());
        before = number("time");
        lastPlayed = number("last");
        picture = note("jpg");
        leftOff = BitmapFactory.decodeFile(picture.getPath());
        cover = BitmapFactory.decodeFile(getIntent().getStringExtra(COVER));
    }
    private void writePlayed() {
        if (!game || !numbers(now) || now[0] - counted < 1000) return;
        counted = now[0];
        try { note("time", Long.toString(before + now[0])); note("last", Long.toString(System.currentTimeMillis())); } catch (IOException e) { /* only the time played is lost */ }
    }
    /** The picture on the screen right now: next time, the menu shows it as "where you left off". It stays on this device. */
    private void takePicture() {
        if (!hasWindow || !view.getHolder().getSurface().isValid()) return;
        Bitmap b = Bitmap.createBitmap(640, 360, Bitmap.Config.ARGB_8888);
        try {
            PixelCopy.request(view, b, result -> {
                if (result != PixelCopy.SUCCESS) return;
                try (OutputStream out = Files.newOutputStream(picture.toPath())) { b.compress(Bitmap.CompressFormat.JPEG, 85, out); } catch (IOException e) { /* then there is none */ }
            }, clock);
        } catch (IllegalArgumentException e) { /* the window went away just now */ }
    }
    private void showWaiting() {
        if (isFinishing() || isDestroyed()) return;
        int part = preparing();
        waiting.setVisibility(part < 0 ? View.GONE : View.VISIBLE);
        if (part >= 0) bar.setProgress(part, true);
        if (!numbers(now)) clock.postDelayed(this::showWaiting, 100);  // until the game runs
        else { dark = began = android.os.SystemClock.elapsedRealtime(); watchLoading(); }
    }
    /** In its first minute, a game may show nothing but black for some seconds while it reads its files. Then a small sign says so. */
    private void watchLoading() {
        if (isFinishing() || isDestroyed()) return;
        long time = android.os.SystemClock.elapsedRealtime();
        if (time - began > 60_000) { loading.setVisibility(View.GONE); return; }
        clock.postDelayed(this::watchLoading, 300);
        if (paused || !hasWindow || !view.getHolder().getSurface().isValid()) { dark = time; return; }
        Bitmap b = Bitmap.createBitmap(32, 18, Bitmap.Config.ARGB_8888);
        try {
            PixelCopy.request(view, b, result -> {
                int[] points = new int[32 * 18];
                if (result == PixelCopy.SUCCESS) b.getPixels(points, 0, 32, 0, 0, 32, 18);  // with no picture at all, they stay black
                for (int p : points) if ((p & 0xF0F0F0) != 0) { dark = android.os.SystemClock.elapsedRealtime(); break; }
                loading.setVisibility(android.os.SystemClock.elapsedRealtime() - dark > 1200 ? View.VISIBLE : View.GONE);
            }, clock);
        } catch (IllegalArgumentException e) { /* the window went away just now */ }
    }
    private void everySecond() {
        clock.removeCallbacks(second);
        if (!visible || !game) return;
        long time = android.os.SystemClock.elapsedRealtime();
        boolean resting = paused || !hasWindow;
        if (numbers(now)) {
            if (lastTime != 0 && time - lastTime >= 500 && !resting) {
                speed = (now[1] - lastPictures) * 1000.0 / (time - lastTime);
                between = (now[4] - lastBetween) * 1000.0 / (time - lastTime);
                long all = now[2] - lastDraws + now[3] - lastLeft;
                skipped = all == 0 ? 0 : 100.0 * (now[3] - lastLeft) / all;
            }
            if (now[1] > 30 && !driverWorks) { driverWorks = true; Drivers.trying(getFilesDir()).delete(); }
            lastTime = resting ? 0 : time; lastPictures = now[1]; lastDraws = now[2]; lastLeft = now[3]; lastBetween = now[4];
            if (now[0] - counted > 30_000) writePlayed();
        }
        if (menu != null) menu.refresh();
        int how = settings.get(PlaySettings.Choice.OVERLAY);
        overlay.setVisibility(how == 0 ? View.GONE : View.VISIBLE);
        if (how > 0) overlay.setText(speed() + (resting ? "" : " per second") + (between >= 1 && !resting ? String.format(Locale.ROOT, "\n(%.0f by the game)", speed) : "") + (how > 1 ? "\n" + power() : "") + (how > 2 ? "\n" + skipped() + " left out\n" + session() : ""));
        clock.postDelayed(second, 1000);
    }
    @Override public boolean paused() { return paused; }
    @Override public String title() { return title; }
    @Override public Bitmap cover() { return cover; }
    @Override public Bitmap leftOff() { return leftOff; }
    @Override public PlaySettings settings() { return settings; }
    private static String minutes(long ms) {
        long m = ms / 60_000;
        return m >= 60 ? m / 60 + " h " + m % 60 + " min" : m > 0 ? m + " min" : ms / 1000 + " s";
    }
    private static String date(long at) { return at == 0 ? "Never" : DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(new Date(at)); }
    @Override public String session() { return minutes(now[0]); }
    @Override public String total() { return minutes(before + now[0]); }
    @Override public String lastTime() { return lastPlayed == 0 ? "This is the first time" : date(lastPlayed); }
    @Override public String speed() { return paused ? "Paused" : speed < 0 ? "..." : String.format(Locale.ROOT, "%.0f", speed + between); }
    @Override public String skipped() { return skipped < 0 ? "..." : String.format(Locale.ROOT, "%.0f%%", skipped); }
    @Override public String power() {
        Intent b = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (b == null) return "Unknown";
        String s = b.getIntExtra(BatteryManager.EXTRA_LEVEL, 0) * 100 / Math.max(1, b.getIntExtra(BatteryManager.EXTRA_SCALE, 100)) + "%, " + b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) / 10 + " \u00B0C";
        if (b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0) return s + ", charging";
        double current = Math.abs((double) getSystemService(BatteryManager.class).getLongProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW));
        if (current < 20_000) current *= 1000;  // some devices count in thousandths, not millionths
        double watts = current / 1e6 * b.getIntExtra(BatteryManager.EXTRA_VOLTAGE, 0) / 1000;
        return watts > 0.1 && watts < 60 ? s + String.format(Locale.ROOT, ", %.1f W", watts) : s;
    }
    /** How many files the save has, and how many bytes. */
    private long[] countSave() {
        long[] n = {0, 0};
        try (java.util.stream.Stream<java.nio.file.Path> all = Files.walk(saves.toPath())) { all.filter(Files::isRegularFile).forEach(p -> { n[0]++; n[1] += p.toFile().length(); }); } catch (IOException | RuntimeException e) { /* what we could count */ }
        return n;
    }
    @Override public String saves() { long[] n = countSave(); return n[0] == 0 ? "None yet" : n[0] + (n[0] == 1 ? " file, " : " files, ") + (n[1] + 1023) / 1024 + " KB"; }
    @Override public String lastBackup() { return date(number("backup")); }
    @Override public String arrangement() { return lower == null ? "Only one" : settings.text(PlaySettings.Choice.SCREENS); }
    @Override public String controllers() {
        StringBuilder s = new StringBuilder();
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && (d.supportsSource(InputDevice.SOURCE_GAMEPAD) || d.supportsSource(InputDevice.SOURCE_JOYSTICK))) s.append(s.length() == 0 ? "" : "\n").append(d.getName());
        }
        return s.length() == 0 ? "None" : s.toString();
    }
    @Override public void changed() {
        look(settings.get(PlaySettings.Choice.SHAPE), settings.get(PlaySettings.Choice.EDGES) == 1, settings.get(PlaySettings.Choice.SMOOTH) == 0);
        filter.kind = settings.get(PlaySettings.Choice.FILTER);
        filter.invalidate();
        int corner = settings.get(PlaySettings.Choice.CORNER);
        overlay.setLayoutParams(new FrameLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, (corner < 2 ? Gravity.TOP : Gravity.BOTTOM) | (corner % 2 == 0 ? Gravity.LEFT : Gravity.RIGHT)));
        if (visible) sense(!paused && hasWindow);
        if (visible) { long t = lastTime; everySecond(); if (t == 0) lastTime = 0; }
    }
    /** A thin layer over the picture. Android lays it on top; the game does not know. */
    @Override public Sounds sounds() { return sounds; }
    private Sounds sounds;  // for the menu of a game

    private static final class Filter extends View {
        int kind;
        private final Paint paint = new Paint();
        Filter(Context c) { super(c); }
        @Override protected void onDraw(Canvas c) {
            if (kind == 1) {
                paint.setColor(0x47000000);
                int step = Math.max(4, getHeight() / 240);
                for (int y = 0; y < getHeight(); y += step) c.drawRect(0, y, getWidth(), y + step / 2, paint);
            } else if (kind == 2) c.drawColor(0x24FF8A1E);
            else if (kind == 3) c.drawColor(0x66000000);
        }
    }

    // --- buttons and sticks -------------------------------------------------------------------------

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        int code = e.getKeyCode();
        if (code == KeyEvent.KEYCODE_BACK || (!game && code == KeyEvent.KEYCODE_BUTTON_B)) {
            if (!down && !e.isCanceled()) { if (!game) leave(); else if (menuOpen && menu != null && menu.waitsForKey()) menu.key(0); else if (menuOpen) back(); else openMenu(); }
            return true;
        }
        if (menuOpen && menu != null) {
            boolean ours = true;
            if (menu.waitsForKey() && isButton(code)) { if (down && e.getRepeatCount() == 0) menu.key(code); }
            else if (code == KeyEvent.KEYCODE_BUTTON_A || code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_DPAD_CENTER) { if (down && e.getRepeatCount() == 0) menu.press(); }
            else if (code == KeyEvent.KEYCODE_BUTTON_B) { if (down && e.getRepeatCount() == 0) back(); }
            else if (code == KeyEvent.KEYCODE_BUTTON_L1 || code == KeyEvent.KEYCODE_BUTTON_R1) { if (down && e.getRepeatCount() == 0) menu.turn(code == KeyEvent.KEYCODE_BUTTON_L1 ? -1 : 1); }
            else if (code == KeyEvent.KEYCODE_DPAD_UP || code == KeyEvent.KEYCODE_DPAD_DOWN) { if (down) menu.move(0, code == KeyEvent.KEYCODE_DPAD_UP ? -1 : 1); }
            else if (code == KeyEvent.KEYCODE_DPAD_LEFT || code == KeyEvent.KEYCODE_DPAD_RIGHT) { if (down) menu.move(code == KeyEvent.KEYCODE_DPAD_LEFT ? -1 : 1, 0); }
            else ours = isButton(code);
            return ours || super.dispatchKeyEvent(e);
        }
        if (!isButton(code)) return super.dispatchKeyEvent(e);
        if (down && e.getRepeatCount() > 0) return true;  // held since before the menu closed
        if (down) keys.add(code); else keys.remove(code);
        lastPad = e.getDeviceId();
        send();
        return true;
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.getAction() != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(e);
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        java.util.Set<Integer> before = new java.util.HashSet<>(axes);
        axes.clear();
        if (x < -0.5f) axes.add(KeyEvent.KEYCODE_DPAD_LEFT);
        if (x > 0.5f) axes.add(KeyEvent.KEYCODE_DPAD_RIGHT);
        if (y < -0.5f) axes.add(KeyEvent.KEYCODE_DPAD_UP);
        if (y > 0.5f) axes.add(KeyEvent.KEYCODE_DPAD_DOWN);
        if (Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.4f) axes.add(KeyEvent.KEYCODE_BUTTON_L2);
        if (Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)) > 0.4f) axes.add(KeyEvent.KEYCODE_BUTTON_R2);
        if (menuOpen && menu != null) {
            if (menu.waitsForKey()) {
                for (int key : axes) if (!before.contains(key)) { menu.key(key); stickX = Math.round(x); stickY = Math.round(y); break; }
                return true;
            }
            x += e.getAxisValue(MotionEvent.AXIS_X);
            y += e.getAxisValue(MotionEvent.AXIS_Y);
            int nx = Math.abs(x) > 0.6f && Math.abs(x) >= Math.abs(y) ? (x > 0 ? 1 : -1) : 0, ny = Math.abs(y) > 0.6f && Math.abs(y) > Math.abs(x) ? (y > 0 ? 1 : -1) : 0;
            if ((nx != 0 || ny != 0) && (nx != stickX || ny != stickY)) menu.move(nx, ny);
            stickX = nx; stickY = ny;
            return true;
        }
        float turn = settings.get(PlaySettings.Choice.CAMERA_X) == 1 ? -1 : 1, tilt = settings.get(PlaySettings.Choice.CAMERA_Y) == 1 ? -1 : 1;
        move(e.getAxisValue(MotionEvent.AXIS_X), -e.getAxisValue(MotionEvent.AXIS_Y), turn * e.getAxisValue(MotionEvent.AXIS_Z), -tilt * e.getAxisValue(MotionEvent.AXIS_RZ));  // Android counts down as positive
        send();
        return true;
    }
    /** Nothing stays pressed when we cannot see the user's hands any more. */
    @Override public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (!has) letGo();
    }
    private void letGo() {
        keys.clear();
        axes.clear();
        move(0, 0, 0, 0);
        if (finger >= 0) { finger = -1; touch(lastX, lastY, false); }
        send();
    }
    private void send() {
        int all = 0;
        boolean blows = false;
        for (java.util.Set<Integer> some : java.util.List.of(keys, axes)) for (int key : some) {
            Buttons.Wii w = settings.buttons.of(key);
            if (w == null) continue;
            all |= w.bit;
            blows |= w == Buttons.Wii.BLOW;
        }
        press(all);
        blow(blows && settings.get(PlaySettings.Choice.BLOWING) == 0);
        if ((all & PLUS_AND_MINUS) != PLUS_AND_MINUS) clock.removeCallbacks(held);
        else if (!clock.hasCallbacks(held)) clock.postDelayed(held, 1000);
    }
    private static boolean isButton(int key) { return KeyEvent.isGamepadButton(key) || key >= KeyEvent.KEYCODE_DPAD_UP && key <= KeyEvent.KEYCODE_DPAD_RIGHT; }

    // --- how the device moves, and vibration ----------------------------------------------------------

    private SensorManager sensors;
    private HandlerThread sensing;
    private int turned;
    private boolean senses;
    private static final int[] SENSES = {Sensor.TYPE_ACCELEROMETER, Sensor.TYPE_GYROSCOPE, Sensor.TYPE_GAME_ROTATION_VECTOR};
    private final SensorEventListener felt = new SensorEventListener() {
        @Override public void onSensorChanged(SensorEvent e) {
            for (int k = 0; k < SENSES.length; k++) if (SENSES[k] == e.sensor.getType()) feel(k, e.values[0], e.values[1], e.values[2], e.values.length > 3 ? e.values[3] : 0, turned, e.timestamp);
        }
        @Override public void onAccuracyChanged(Sensor s, int a) { }
    };
    @Override public boolean canFeel() { return getSystemService(SensorManager.class).getDefaultSensor(Sensor.TYPE_GYROSCOPE) != null; }
    /** Only while the game runs: the sensors need a little battery. */
    private void sense(boolean on) {
        boolean wanted = settings.get(PlaySettings.Choice.MOTION) == 0;
        on &= wanted && canFeel();
        Display d = getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY);  // the sensors count from this screen, wherever the game is
        if (d != null) turned = d.getRotation();
        if (on == senses) { if (!wanted) still(true); return; }
        senses = on;
        if (sensors == null) { sensors = getSystemService(SensorManager.class); sensing = new HandlerThread("sensors"); sensing.start(); }
        if (on) for (int kind : SENSES) { Sensor s = sensors.getDefaultSensor(kind); if (s != null) sensors.registerListener(felt, s, 10_000, new Handler(sensing.getLooper())); }
        else { sensors.unregisterListener(felt); still(!wanted); }
    }
    /** The motor of the gamepad in use, or the device's own. */
    private Vibrator motor() {
        InputDevice pad = lastPad < 0 ? null : InputDevice.getDevice(lastPad);
        if (pad != null && pad.getVibratorManager().getVibratorIds().length > 0) return pad.getVibratorManager().getDefaultVibrator();
        return getSystemService(VibratorManager.class).getDefaultVibrator();
    }
    private volatile int lastPad = -1;
    private void shaking() {
        VibrationAttributes forGames = VibrationAttributes.createForUsage(VibrationAttributes.USAGE_MEDIA);
        Vibrator now = null;
        for (int v; (v = shake()) >= 0; ) {
            if (v >> 8 == 0) { if (now != null) now.cancel(); continue; }
            if (settings.get(PlaySettings.Choice.VIBRATION) == 1) continue;
            now = motor();
            if (now.hasVibrator()) now.vibrate(VibrationEffect.createOneShot(v >> 8, now.hasAmplitudeControl() ? Math.max(1, v & 255) : VibrationEffect.DEFAULT_AMPLITUDE), forGames);
        }
    }

    // --- a text for the game --------------------------------------------------------------------------

    private Dialog typing;
    /** The game wants the user to type something, such as a name. number 0: not any more. */
    private void type(int number, String text, String hint, int most, boolean hidden) {
        if (typing != null) { Dialog old = typing; typing = null; old.setOnDismissListener(null); old.dismiss(); }
        if (number == 0 || isFinishing() || isDestroyed()) return;
        Dialog d = typing = new Dialog(this, android.R.style.Theme_DeviceDefault_Dialog_NoActionBar);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(22), dp(16), dp(22), dp(16));
        box.setBackground(new Look.Cut(dp(14), 0, Look.LAPIS, Look.LAPIS, 0));
        box.addView(Look.text(this, hint.isBlank() ? "The game wants you to type something" : hint, 18, 700, Look.QUARTZ));
        EditText field = new EditText(this);
        field.setTypeface(Look.font(this, 500));
        field.setTextColor(Look.QUARTZ);
        field.setTextSize(22);
        field.setBackgroundTintList(android.content.res.ColorStateList.valueOf(Look.GOLD));
        field.setSingleLine(true);
        field.setInputType(hidden ? InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD : InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_WORDS | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        field.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        field.setFilters(new InputFilter[] {new InputFilter.LengthFilter(Math.max(1, most))});
        field.setText(text);
        field.setSelection(field.length());
        LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        box.addView(field, wide);
        boolean[] said = {false};
        java.util.function.Consumer<Boolean> answer = ok -> { if (said[0]) return; said[0] = true; typed(number, field.getText().toString(), ok); d.dismiss(); };
        LinearLayout row = new LinearLayout(this);
        LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1);
        half.setMargins(0, dp(12), dp(10), 0);
        row.addView(Look.button(this, "OK", false, () -> answer.accept(true)), half);
        row.addView(Look.button(this, "Cancel", false, () -> answer.accept(false)), half);
        box.addView(row, wide);
        if (most < 1000) box.addView(Look.text(this, most == 1 ? "One letter" : "Up to " + most + " letters", 13, 400, Look.HAZE));
        field.setOnEditorActionListener((v, action, e) -> { answer.accept(true); return true; });
        d.setContentView(box);
        d.setCanceledOnTouchOutside(false);
        d.setOnDismissListener(x -> { if (typing == d) typing = null; answer.accept(false); });  // also with the Back button
        WindowManager.LayoutParams at = d.getWindow().getAttributes();
        at.gravity = Gravity.TOP | Gravity.CENTER_HORIZONTAL;
        at.y = dp(12);
        at.width = Math.min(dp(460), getResources().getDisplayMetrics().widthPixels * 9 / 10);
        d.getWindow().setBackgroundDrawableResource(android.R.color.transparent);
        d.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        field.getViewTreeObserver().addOnWindowFocusChangeListener(has -> {  // Android may think that a handheld's buttons are a keyboard already
            if (has) field.post(() -> getSystemService(InputMethodManager.class).showSoftInput(field, 0));
        });
        d.show();
        field.requestFocus();
    }

    // --- touch: the game's picture is the GamePad's screen --------------------------------------------

    private float lastX, lastY;
    private boolean touched(View on, MotionEvent e) {
        if (menuOpen || settings.get(PlaySettings.Choice.TOUCH) == 1) return false;
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            float[] at = place(on, e.getX(), e.getY());
            if (at == null) return false;  // on a black bar
            finger = e.getPointerId(0);
            touch(lastX = at[0], lastY = at[1], true);
            return true;
        }
        int n = finger < 0 ? -1 : e.findPointerIndex(finger);
        if (n < 0) return true;
        boolean up = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_POINTER_UP && e.getActionIndex() == n;
        float[] at = place(on, e.getX(n), e.getY(n));
        if (at != null) { lastX = at[0]; lastY = at[1]; }
        touch(lastX, lastY, !up);
        if (up) finger = -1;
        return true;
    }
    /** Where that is in the game's picture, which is 16 wide and 9 high; or null: next to it. The same as present() in vulkan.cpp. */
    private float[] place(View on, float x, float y) {
        float w = on.getWidth(), h = on.getHeight(), wide = w, high = h;
        if (w <= 0 || h <= 0) return null;
        int shape = on == view ? settings.get(PlaySettings.Choice.SHAPE) : 0;
        boolean bars = shape == 0;  // 1: pulled to the window's shape, 2: its edges are cut off
        if (shape != 1) if (w * 9 > h * 16 == bars) wide = h * 16 / 9; else high = w * 9 / 16;
        float px = (x - (w - wide) / 2) / wide, py = (y - (h - high) / 2) / high;
        return px < 0 || px > 1 || py < 0 || py > 1 ? null : new float[] {px, py};
    }
    @Override protected void onDestroy() {
        super.onDestroy();
        Process.killProcess(Process.myPid());  // the program's thread never ends by itself
    }
}
