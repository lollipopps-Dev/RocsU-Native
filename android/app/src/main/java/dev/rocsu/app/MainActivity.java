package dev.rocsu.app;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.Settings;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup.LayoutParams;
import android.view.ViewOutlineProvider;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * The app: pick, build, run, log. The game's stone is on the left, words and buttons are on the right.
 * Everything is a button, so a gamepad can reach it all. B goes back, and cancels while something runs.
 */
public class MainActivity extends Activity {
    static { System.loadLibrary("rocsu_app"); }
    static native String nativeFacts();
    static native String selfTest();  // "" means it passed

    private interface Job { void run() throws Exception; }
    private enum Page { HOME, ALLOW, BROWSE, OUTPUT, LOG, MORE }

    // The screen
    private Page page = Page.HOME;
    private LinearLayout column;
    private StoneView stone;
    private TextView output, progressText;
    private ScrollView outputScroll;
    private String notice = "";  // one line under the title of the home page
    private boolean noticeIsBad;
    private String outputTitle = "";
    private Button first;

    // The state
    private final StringBuilder log = new StringBuilder(), shownOutput = new StringBuilder();  // only touched on the main thread
    private GameFolder game;
    private String fingerprint = "";
    private File saved;  // the build
    private boolean built, busy, building, wide;
    private File browsing;       // null: the list of storages
    private String cameFrom = "";  // the folder to select after going up
    private volatile Tool tool;

    // --- frame ---------------------------------------------------------------------------------------

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setStatusBarColor(0);
        getWindow().setNavigationBarColor(0);
        getWindow().setNavigationBarContrastEnforced(false);
        FrameLayout root = new FrameLayout(this);
        root.addView(new BackdropView(this));
        wide = getResources().getConfiguration().screenWidthDp >= 600;
        LinearLayout frame = new LinearLayout(this);
        frame.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        stone = new StoneView(this);
        frame.addView(stone, wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.42f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.32f));
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_VERTICAL);
        column.setClipChildren(false);
        column.setClipToPadding(false);
        column.setPadding(dp(16), dp(20), dp(28), dp(16));
        frame.addView(column, wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.58f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.68f));
        frame.setOnApplyWindowInsetsListener((v, insets) -> {  // keep clear of system bars and camera holes
            android.graphics.Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return WindowInsets.CONSUMED;
        });
        root.addView(frame);
        setContentView(root);

        log.append(facts());
        show(Page.HOME);
        String last = getPreferences(MODE_PRIVATE).getString("path", null);
        if (last != null && Environment.isExternalStorageManager()) open(new File(last));
    }

    private int dp(float v) { return Look.dp(this, v); }

    private void show(Page p) {
        page = p;
        column.removeAllViews();
        output = null;
        outputScroll = null;
        progressText = null;
        first = null;
        switch (p) {
            case HOME: home(); break;
            case ALLOW: allowPage(); break;
            case BROWSE: browsePage(); break;
            case OUTPUT: outputPage(); break;
            case LOG: logPage(); break;
            case MORE: more(); break;
        }
        hints();
        if (!wide) {  // the stone sits on top: buttons come first, and the stone gets the room that is left
            boolean panel = false;
            for (int i = 0; i < column.getChildCount(); i++) panel |= ((LinearLayout.LayoutParams) column.getChildAt(i).getLayoutParams()).weight > 0;
            column.setLayoutParams(panel ? new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1.3f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        }
        if (first != null) {
            first.setFocusedByDefault(true);
            first.requestFocus();
        }
    }

    private void title(String s) {
        TextView t = Look.text(this, s, 32, 800, Look.QUARTZ);
        t.setMaxLines(2);
        t.setEllipsize(TextUtils.TruncateAt.END);
        t.setAccessibilityHeading(true);
        column.addView(t);
    }
    private TextView line(String s, int color) {
        TextView t = Look.text(this, s, 16, 400, color);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(6);
        column.addView(t, at);
        return t;
    }
    private Button gold(String name, Runnable action) {
        Button b = Look.button(this, name, true, action);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(20);
        column.addView(b, at);
        if (first == null) first = b;
        return b;
    }
    /** Quiet buttons next to each other: name, action, name, action... */
    private void row(Object... all) {
        LinearLayout r = new LinearLayout(this);
        r.setClipChildren(false);
        for (int k = 0; k < all.length; k += 2) {
            Button b = Look.button(this, (String) all[k], false, (Runnable) all[k + 1]);
            LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1);
            if (k > 0) at.leftMargin = dp(10);
            r.addView(b, at);
            if (first == null) first = b;
        }
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(10);
        column.addView(r, at);
    }
    /** What the gamepad does here. */
    private void hints() {
        String back = busy ? "Cancel" : page == Page.HOME ? "Leave" : page == Page.BROWSE && browsing != null ? "Up" : "Back";
        TextView t = Look.text(this, "A  Select      B  " + back, 14, 500, Look.HAZE);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(page == Page.HOME ? 4 : 16);
        column.addView(t, at);
    }
    private ScrollView textPanel(CharSequence s) {
        output = Look.text(this, "", 14, 400, Look.QUARTZ);
        output.setTypeface(Typeface.MONOSPACE);
        output.setText(s);
        output.setPadding(dp(18), dp(14), dp(18), dp(14));
        ScrollView v = new ScrollView(this);
        v.setBackground(new Look.Cut(dp(14), dp(3), 0x59080D2B, 0x73080D2B, Look.GOLD));
        v.setPadding(dp(3), dp(3), dp(3), dp(3));
        v.setClipToPadding(true);
        keepInside(v);
        v.setDefaultFocusHighlightEnabled(false);
        v.addView(output);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1);
        at.topMargin = dp(14);
        column.addView(v, at);
        return outputScroll = v;
    }
    // The column lets selected buttons grow over its edge, so a scrolling part must cut itself off.
    private static void keepInside(View v) { v.setOutlineProvider(ViewOutlineProvider.BOUNDS); v.setClipToOutline(true); }
    private void toEnd() { ScrollView v = outputScroll; if (v != null) v.post(() -> v.scrollTo(0, Math.max(0, v.getChildAt(0).getHeight() - v.getHeight()))); }

    // --- pages ---------------------------------------------------------------------------------------

    private void home() {
        if (game == null) {
            stone.set("", 0);
            title("Pick a Wii U game");
            line(notice.isEmpty() ? "Choose the folder of a game you dumped yourself. It must be decrypted, with code, content and meta inside." : notice, noticeIsBad ? Look.GARNET : Look.HAZE);
            gold("Pick a game folder", this::pickFolder);
            row("Get our test programs", (Runnable) this::copySamples, "More", (Runnable) () -> show(Page.MORE));
        } else {
            stone.set(fingerprint, built ? 1 : 0);
            title(game.title);
            line(!notice.isEmpty() ? notice : built ? "Built and ready to run." : "Not built yet. You only need to build it once.",
                    noticeIsBad ? Look.GARNET : built ? Look.TURQUOISE : Look.HAZE);
            if (built) gold("Run", this::play); else gold("Build", this::build);
            row("Pick another game", (Runnable) this::pickFolder, "Log", (Runnable) () -> show(Page.LOG));
            if (built) row("Build again", (Runnable) this::build, "More", (Runnable) () -> show(Page.MORE));
            else row("More", (Runnable) () -> show(Page.MORE));
        }
        TextView early = line("Early test version: games cannot run yet, but our test programs can.", Look.HAZE);
        early.setTextSize(14);
        ((LinearLayout.LayoutParams) early.getLayoutParams()).topMargin = dp(16);
    }

    private void outputPage() {
        title(outputTitle);
        if (busy && building) {  // the stone shows how far it is; words come at the end, in the log
            progressText = line("Reading the program", Look.HAZE);
            progressText.setTextSize(20);
        } else {
            textPanel(shownOutput);
            toEnd();
        }
        if (busy) { if (tool != null) row("Cancel", (Runnable) this::cancel); }
        else row("Back", (Runnable) () -> show(Page.HOME), "Save the log", (Runnable) this::saveLog, "Share", (Runnable) this::shareLog);
    }

    private void logPage() {
        title("Log");
        if (!notice.isEmpty()) line(notice, noticeIsBad ? Look.GARNET : Look.TURQUOISE);
        textPanel(log);
        toEnd();
        row("Save the log", (Runnable) this::saveLog, "Share", (Runnable) this::shareLog, "Back", (Runnable) () -> show(Page.HOME));
    }

    private void more() {
        title("RocsU Native " + version());
        line("Made by Lollipopps-Dev. Free and open source.", Look.HAZE);
        gold("Get our test programs", this::copySamples);
        row("Test this device", (Runnable) this::testDevice, "Log", (Runnable) () -> show(Page.LOG));
        row("Back", (Runnable) () -> show(Page.HOME));
    }

    private void say(String s, boolean bad) { notice = s; noticeIsBad = bad; }

    // --- log and work ----------------------------------------------------------------------------------

    private void add(String s) {
        log.append(s);
        shownOutput.append(s);
        if (page == Page.OUTPUT && output != null) { output.append(s); toEnd(); }
    }
    private void addLater(String s) { runOnUiThread(() -> add(s)); }
    private void begin(String title) {
        say("", false);
        shownOutput.setLength(0);
        outputTitle = title;
        log.append("\n[").append(time("HH:mm:ss")).append("] ").append(title).append('\n');
    }
    private void note(String s) { log.append("[").append(time("HH:mm:ss")).append("] ").append(s).append('\n'); }
    private static String time(String form) { return new SimpleDateFormat(form, Locale.ROOT).format(new Date()); }
    private Tool newTool() { return new Tool(new File(getApplicationInfo().nativeLibraryDir), getCacheDir()); }

    /** Runs slow work away from the screen, then `after` on it. A problem goes to the log and to `after`'s page as a notice. */
    private void work(boolean canCancel, Page during, Job job, Runnable after) {
        if (busy) return;
        busy = true;
        tool = canCancel ? newTool() : null;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        show(during);
        new Thread(() -> {
            String problem = null;
            try {
                job.run();
            } catch (GameFolder.Refused e) {
                problem = e.getMessage();
            } catch (Exception e) {
                problem = "Failed: " + e;
            }
            String p = problem;
            runOnUiThread(() -> {
                busy = false;
                tool = null;
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                if (p != null) { note(p); say(p, true); }
                after.run();
            });
        }).start();
    }

    private void cancel() { Tool t = tool; if (t != null) t.cancel(); }
    /** A and B work as "select" and "back", whatever this device makes of them. */
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        int key = e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A ? KeyEvent.KEYCODE_DPAD_CENTER : e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B ? KeyEvent.KEYCODE_BACK : 0;
        if (key == 0) return super.dispatchKeyEvent(e);
        return super.dispatchKeyEvent(new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(), key, e.getRepeatCount(), e.getMetaState(), e.getDeviceId(), e.getScanCode(), e.getFlags(), e.getSource()));
    }
    @Override public void onBackPressed() {
        if (busy) cancel();
        else if (page == Page.BROWSE && browsing != null) up();
        else if (page != Page.HOME) show(Page.HOME);
        else super.onBackPressed();
    }
    @Override protected void onDestroy() { cancel(); super.onDestroy(); }

    // --- 1. pick -----------------------------------------------------------------------------------

    private void pickFolder() {
        if (!Environment.isExternalStorageManager()) { show(Page.ALLOW); return; }
        String last = getPreferences(MODE_PRIVATE).getString("path", null);
        if (browsing == null && last != null) { browsing = new File(last).getParentFile(); cameFrom = new File(last).getName(); }
        if (browsing != null && browsing.list() == null) browsing = null;  // gone, such as an SD card
        show(Page.BROWSE);
    }

    // Android's own folder picker cannot be finished with a gamepad: "Use this folder" is out of reach.
    // Our own browser needs this permission. The user gives it once, on a page of Android's settings.
    private void allowPage() {
        title("Allow file access");
        line("Android will open a settings page. Turn on the switch there, then come back with B. RocsU Native reads the games you pick, and only writes its own test programs and logs.", Look.HAZE);
        gold("Open the setting", () -> startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName()))));
        row("Back", (Runnable) () -> show(Page.HOME));
    }
    @Override protected void onResume() {
        super.onResume();
        if (page == Page.ALLOW && Environment.isExternalStorageManager()) pickFolder();
    }

    private void browsePage() {
        title(browsing == null ? "Where is your game?" : isStorage(browsing) ? storageName(browsing) : browsing.getName());
        List<File> folders = new ArrayList<>();
        if (browsing == null) for (StorageVolume v : getSystemService(StorageManager.class).getStorageVolumes()) { if (v.getDirectory() != null) folders.add(v.getDirectory()); }
        else {
            File[] all = browsing.listFiles(f -> f.isDirectory() && !f.getName().startsWith("."));
            if (all != null) folders.addAll(Arrays.asList(all));
            folders.sort((x, y) -> x.getName().compareToIgnoreCase(y.getName()));
        }
        String[] here = browsing == null ? null : browsing.list();
        if (browsing != null && folders.isEmpty()) line(here == null ? "Cannot read this folder." : GameFolder.whyNot(here), Look.GARNET);
        else line("Folders with a Wii U game are gold.", Look.HAZE);

        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(dp(8), dp(4), dp(8), dp(4));
        list.setClipToPadding(false);
        ScrollView scroll = new ScrollView(this);
        scroll.setFocusable(false);
        keepInside(scroll);
        scroll.addView(list);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1);
        at.topMargin = dp(12);
        column.addView(scroll, at);
        for (File f : folders) {
            boolean isGame = browsing != null && GameFolder.looksLikeOne(f);
            Button b = Look.button(this, browsing == null ? storageName(f) : isGame ? GameFolder.title(f) : f.getName(), false, () -> {
                if (isGame) open(f);
                else { browsing = f; cameFrom = ""; show(Page.BROWSE); }
            });
            if (isGame) b.setTextColor(Look.GOLD);
            b.setSingleLine(true);
            b.setEllipsize(TextUtils.TruncateAt.END);
            LinearLayout.LayoutParams one = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
            one.bottomMargin = dp(8);
            list.addView(b, one);
            if (first == null || f.getName().equals(cameFrom)) first = b;
        }
        if (browsing == null) row("Back", (Runnable) () -> show(Page.HOME));
        else row("Up one folder", (Runnable) this::up, "Close", (Runnable) () -> show(Page.HOME));
    }
    private void up() {
        cameFrom = browsing.getName();
        browsing = isStorage(browsing) ? null : browsing.getParentFile();
        show(Page.BROWSE);
    }
    private boolean isStorage(File f) { StorageVolume v = getSystemService(StorageManager.class).getStorageVolume(f); return v == null || f.equals(v.getDirectory()); }
    private String storageName(File f) { StorageVolume v = getSystemService(StorageManager.class).getStorageVolume(f); return v == null ? f.getName() : v.isPrimary() ? "This device" : v.getDescription(this); }

    private void open(File folder) {
        if (busy) return;
        game = null;
        built = false;
        fingerprint = "";
        browsing = folder.getParentFile();
        cameFrom = folder.getName();
        begin("Opening the folder");
        work(false, Page.OUTPUT, () -> {
            GameFolder g = new GameFolder(folder);
            String hash = hash(g.program);
            File b = new File(getFilesDir(), "builds/" + hash + ".rocsu");
            b.getParentFile().mkdirs();
            boolean ready = b.exists() && newTool().run(this::addLater, "check", g.program.getPath(), b.getPath()) == 0;
            runOnUiThread(() -> {
                game = g; saved = b; built = ready; fingerprint = hash;
                getPreferences(MODE_PRIVATE).edit().putString("path", folder.getPath()).apply();
                note(g.title + "\nFolder: " + folder.getName() + "\nProgram: " + g.program.getName() + ", " + g.program.length() + " bytes\nSHA-256: " + hash);
            });
        }, () -> show(Page.HOME));
    }

    private static String hash(File f) throws Exception {
        MessageDigest d = MessageDigest.getInstance("SHA-256");
        try (InputStream in = Files.newInputStream(f.toPath())) {
            byte[] b = new byte[65536];
            for (int n; (n = in.read(b)) > 0; ) d.update(b, 0, n);
        }
        StringBuilder s = new StringBuilder();
        for (byte b : d.digest()) s.append(String.format(Locale.ROOT, "%02x", b));
        return s.toString();
    }

    // --- 2. build, 3. run --------------------------------------------------------------------------

    private void build() {
        begin("Building " + game.title);
        built = false;
        building = true;
        stone.set(fingerprint, 0);
        int[] code = {0};
        work(true, Page.OUTPUT, () -> {
            Files.deleteIfExists(saved.toPath());
            code[0] = tool.run(new Progress(), "build", game.program.getPath(), saved.getPath(), "progress");
            new File(saved.getPath() + ".part").delete();  // left behind by a cancel
        }, () -> {
            building = false;
            built = code[0] == 0 && saved.exists();
            if (built) note("Build finished");
            else if (!noticeIsBad) { say(ended("Build", code[0]), code[0] != Tool.CANCELLED); note(notice); }
            if (built || code[0] == Tool.CANCELLED) show(Page.HOME);
            else { outputTitle = notice; show(Page.OUTPUT); }
            if (built) stone.shine();
        });
    }

    /** Takes "progress 37" lines out of the text and cuts the stone that far. */
    private class Progress implements java.util.function.Consumer<String> {
        private String rest = "";
        @Override public void accept(String s) {
            rest += s;
            for (int end; (end = rest.indexOf('\n')) >= 0; rest = rest.substring(end + 1)) {
                String l = rest.substring(0, end);
                if (!l.startsWith("progress ")) { addLater(l + "\n"); continue; }
                int percent = Integer.parseInt(l.substring(9).trim());
                runOnUiThread(() -> {
                    if (!busy) return;
                    stone.cutTo(percent / 100f);
                    if (progressText != null) progressText.setText(percent < 100 ? percent + "% translated" : "Saving the build");
                });
            }
        }
    }

    private void play() {
        begin("Running " + game.title);
        int[] code = {0};
        work(true, Page.OUTPUT, () -> code[0] = tool.run(this::addLater, "play", game.program.getPath(), saved.getPath()), () -> {
            outputTitle = noticeIsBad ? notice : code[0] == 0 ? "The program finished" : ended("Run", code[0]);
            say("", false);
            note(outputTitle);
            show(Page.OUTPUT);
        });
    }

    private static String ended(String what, int code) {
        if (code == Tool.CANCELLED) return what + " cancelled";
        return what + " failed: " + (code > 128 ? "crashed, signal " + (code - 128) : "error code " + code);
    }

    // --- 4. log ------------------------------------------------------------------------------------

    private void saveLog() {
        String content = log.toString();
        String[] name = {""};
        say("", false);
        work(false, Page.LOG, () -> {
            File folder = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS), "RocsU Logs");
            folder.mkdirs();
            File f = new File(folder, "rocsu-" + time("yyyyMMdd-HHmmss") + ".txt");
            Files.write(f.toPath(), content.getBytes("UTF-8"));
            name[0] = f.getName();
        }, () -> {
            if (!noticeIsBad) say("Saved: Documents/RocsU Logs/" + name[0], false);
            show(Page.LOG);
            say("", false);
        });
    }

    private void shareLog() {
        String s = log.toString();
        if (s.length() > 100_000) s = "(the start is left out; save the log for all of it)\n" + s.substring(s.length() - 100_000);  // Android's limit
        startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, s), "Share the log"));
    }

    // --- test programs and device tests -------------------------------------------------------------

    private void copySamples() {
        begin("Copying our test programs");
        String[] made = {"", ""};
        work(false, Page.OUTPUT, () -> {
            made[0] = sample("RocsU Test Program", "hello.rpx");
            made[1] = sample("RocsU Cancel Test", "cancel.rpx");
        }, () -> {
            if (!noticeIsBad) {
                say("Saved in Documents: “" + made[0] + "” and “" + made[1] + "”. Now pick one of these folders.", false);
                note(notice);
                game = null;
                browsing = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS);
                cameFrom = made[0];
            }
            show(Page.HOME);
        });
    }

    /** After a reinstall, Android does not let us change the old copy. Then the next free name is used. */
    private String sample(String name, String file) throws IOException {
        for (int n = 1; ; n++) {
            String folder = n == 1 ? name : name + " " + n;
            Path to = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS), folder + "/code/" + file).toPath();
            try (InputStream in = getAssets().open("tests/" + file)) {
                Files.createDirectories(to.getParent());
                Files.write(to, in.readAllBytes());
                return folder;
            } catch (IOException e) {
                if (n == 20) throw e;
            }
        }
    }

    private void testDevice() {
        begin("Testing this device");
        add("Can it run code we generate? " + codeTest() + "\n");
        boolean[] ok = {false};
        work(false, Page.OUTPUT, () -> {
            File files = new File(getFilesDir(), "tests"), work = new File(getCacheDir(), "tests");
            files.mkdirs();
            work.mkdirs();
            for (String name : getAssets().list("tests"))
                try (InputStream in = getAssets().open("tests/" + name)) {
                    Files.copy(in, new File(files, name).toPath(), StandardCopyOption.REPLACE_EXISTING);
                }
            ok[0] = new DeviceTests(new File(getApplicationInfo().nativeLibraryDir), files, work, line -> addLater(line + "\n")).runAll();
        }, () -> { outputTitle = ok[0] ? "This device passed all tests" : "Some tests failed"; say("", false); show(Page.OUTPUT); });
    }

    // If generated code crashes here, the whole app closes. A note written first tells us at the next start.
    private String codeTest() {
        SharedPreferences notes = getPreferences(MODE_PRIVATE);
        if (notes.getBoolean("testing", false)) {
            notes.edit().putBoolean("testing", false).commit();
            return "FAILED: the app closed during this test last time. Press the button again to retry.";
        }
        notes.edit().putBoolean("testing", true).commit();
        String error = selfTest();
        notes.edit().putBoolean("testing", false).commit();
        return error.isEmpty() ? "PASSED" : "FAILED: " + error;
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "(unknown version)";
        }
    }

    private String facts() {
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        getSystemService(ActivityManager.class).getMemoryInfo(memory);
        return "RocsU Native " + version() + "\nMade by Lollipopps-Dev\n"
                + "\nDevice: " + Build.MANUFACTURER + " " + Build.MODEL
                + "\nChip: " + Build.SOC_MODEL
                + "\nAndroid: " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")"
                + "\nMemory: " + memory.totalMem / (1024 * 1024) + " MB\n"
                + nativeFacts();
    }
}
