package dev.rocsu.app;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.graphics.Typeface;
import android.hardware.display.DisplayManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.SystemClock;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.Settings;
import android.text.TextUtils;
import android.text.format.Formatter;
import android.view.Display;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.Display;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.view.ViewGroup.LayoutParams;
import android.view.animation.AccelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import android.view.ViewOutlineProvider;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;

/**
 * The app: a shelf of games, then build, run, log. On a game's page its stone is on the left, words and buttons on the right.
 * Everything is a button, so a gamepad can reach it all. B goes back, and cancels while something runs.
 */
public class MainActivity extends Activity {
    static { System.loadLibrary("rocsu_app"); }
    static native String nativeFacts();
    static native String selfTest();  // "" means it passed

    private interface Job { void run() throws Exception; }
    private final Logs log = new Logs("");
    private final String opened = "RocsU was opened: " + time("yyyy-MM-dd HH:mm:ss");
    private enum Page { HOME, GAME, PROBLEM, CHECK, FOLDERS, ALLOW, BROWSE, OUTPUT, LOG, MORE, UPDATE, FILES, ABOUT, DRIVERS, FRONTENDS, FRONTEND }

    // The screen
    private Page page = Page.HOME;
    private FrameLayout stage;    // holds the page, and for a moment also the page that leaves
    private LinearLayout column;  // the page
    private StoneView stone;
    private HomeView home;  // the start page, once there are games. It stays, so the covers do too
    private BackdropView backdrop;
    private FrameLayout pages, root;
    private View spacer;
    private View rockPlace;      // where the stone goes on this page, or null for its usual place
    private boolean rockSmall;   // it sits on the corner of a cover
    private Card chosenCard;     // the gamepad is on it
    private final Map<Page, String> lastCard = new HashMap<>();  // to come back to the same one
    private TextView cardWords;  // explains the card when there is no second screen
    private FrameLayout popup;   // the news about an update, in front of everything; or null
    private StoneView popupStone;
    private TextView popupProgress;
    private View popupFirst;
    private long popupAt;
    private boolean offered;     // it opens by itself only once
    private LowerScreen lower;  // the card on the second screen, or null
    private boolean started;
    private String doing = "";
    private LinearLayout frame;
    private boolean onShelf;
    private Motion motion;
    private Sounds sounds;
    private String shownPlace = "";
    private int shownDepth;
    private TextView output, progressText;
    private ScrollView outputScroll;
    private String notice = "";  // one line under the title of the home page
    private boolean noticeIsBad;
    private String outputTitle = "";
    private View first;

    // The state
    private final StringBuilder shownOutput = new StringBuilder();  // only touched on the main thread
    private Library library;
    private List<Library.Entry> games = new ArrayList<>();
    private int scans;           // counts the searches for games; an old one stops when a new one starts
    private Library.Entry entry;  // the open game, and what we know of it:
    private GameFolder game;
    private String fingerprint = "";
    private File saved;  // the build
    private boolean built, busy, building, wide;
    private File browsing;       // null: the list of storages
    private String cameFrom = "";  // the folder to select after going up
    private volatile Tool tool;
    private int works;  // counts the jobs
    private Updater.Release newer;  // a newer version of this app, or null
    private volatile Updater updater;  // downloads it
    private boolean asking;            // GitHub, right now
    private long asked;                // when, for the last time

    // --- frame ---------------------------------------------------------------------------------------

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setStatusBarColor(0);
        getWindow().setNavigationBarColor(0);
        getWindow().setNavigationBarContrastEnforced(false);
        root = new FrameLayout(this);
        backdrop = new BackdropView(this, 17);
        root.addView(backdrop);
        wide = getResources().getConfiguration().screenWidthDp >= 600;
        frame = new LinearLayout(this);
        stone = new StoneView(this);
        motion = new Motion(backdrop, stone);
        sounds = new Sounds(this);
        if (state == null) sounds.first(Sounds.Sound.HELLO);
        frame.setClipChildren(false);
        frame.addView(stone);
        spacer = new View(this);
        stage = new FrameLayout(this);
        stage.setClipChildren(false);
        pages = new FrameLayout(this);
        pages.setClipChildren(false);
        home = homeView();
        registerReceiver(installing, new IntentFilter(INSTALLING), Context.RECEIVER_NOT_EXPORTED);
        home.setVisibility(View.INVISIBLE);
        pages.addView(home);
        stone.addOnLayoutChangeListener((v, l, t, w, b, ol, ot, ow, ob) -> { if (w - l != ow - ol || b - t != ob - ot) { place(column); moveStone(false); } });
        pages.setOnApplyWindowInsetsListener((v, insets) -> {  // keep clear of system bars and camera holes
            android.graphics.Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return WindowInsets.CONSUMED;
        });
        pages.addView(frame, 0);
        arrange();
        root.addView(pages);
        setContentView(root);
        fastestRefresh();

        log.add(facts());
        SharedPreferences notes = getPreferences(MODE_PRIVATE);
        library = new Library(getFilesDir(), getSharedPreferences("library", MODE_PRIVATE), versionCode());
        String last = notes.getString("path", null);
        if (last != null && !notes.contains("folders") && new File(last).getParent() != null) addFolder(new File(last).getParentFile());  // from 0.0.2-e or older
        show(Page.HOME);
        if (state == null) fromFrontend(getIntent());
    }
    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); fromFrontend(i); }

    /** On a wide screen the stone is on the left, in front of the page, so it can sit on a cover. On a tall one it is on top. */
    private void arrange() {
        frame.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        stone.setLayoutParams(wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.42f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.32f));
        frame.removeView(spacer);
        if (stage.getParent() != null) ((ViewGroup) stage.getParent()).removeView(stage);
        if (wide) {
            frame.addView(spacer, new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.58f));
            pages.addView(stage, 0, new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        } else frame.addView(stage, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.68f));
    }
    private boolean hasCards() { return page == Page.GAME || page == Page.MORE; }
    /** Pages with cards use the whole width, the others leave the left part to the stone. */
    private void place(LinearLayout page) {
        if (page == null) return;
        int left = !wide || Boolean.TRUE.equals(page.getTag()) ? 0 : stone.getWidth() > 0 ? stone.getWidth() : dp(getResources().getConfiguration().screenWidthDp * 0.42f);
        FrameLayout.LayoutParams at = page.getLayoutParams() instanceof FrameLayout.LayoutParams ? (FrameLayout.LayoutParams) page.getLayoutParams() : new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT);
        if (at.leftMargin == left && page.getLayoutParams() == at) return;
        at.leftMargin = left;
        page.post(() -> page.setLayoutParams(at));
        if (page.getParent() == null) page.setLayoutParams(at);
    }
    /** The screen was turned. The app keeps running, so a build goes on. */
    @Override public void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        if (wide == c.screenWidthDp >= 600) return;
        wide = !wide;
        arrange();
        pages.removeView(home);
        home = homeView();
        home.setVisibility(onShelf ? View.VISIBLE : View.INVISIBLE);
        home.setDescendantFocusability(onShelf ? ViewGroup.FOCUS_AFTER_DESCENDANTS : ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        pages.addView(home);
        home.set(games);
        if (newer != null) home.offer(newer.version);
        if (!busy && (page == Page.HOME || hasCards())) show(page);
        else { place(column); moveStone(false); }
        if (popup != null) showPopup(false);
    }

    // --- the shelf -----------------------------------------------------------------------------------

    private HomeView homeView() {
        return new HomeView(this, getPreferences(MODE_PRIVATE), wide, new HomeView.Host() {
            @Override public void open(Library.Entry e) { MainActivity.this.open(e); }
            @Override public void act(Library.Entry e) {
                MainActivity.this.open(e);
                if (page == Page.GAME) next();
            }
            @Override public void chosen(Library.Entry e) {
                tellLower();
                if (!onShelf || e == null) return;
                stone.set(e.hash, e.built ? 1 : 0, e.gem);
                backdrop.tint(e.color);
                motion.wake();
            }
            @Override public void addGames() { pickFolder(); }
            @Override public void more() { settings(); }
            @Override public String version() { return "Version " + MainActivity.this.version(); }
            @Override public void update() { updatePageOrAsk(); }
        });
    }

    // --- the second screen, if there is one ---------------------------------------------------------

    private final DisplayManager.DisplayListener screens = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { lowerScreen(); }
        @Override public void onDisplayRemoved(int id) { lowerScreen(); }
        @Override public void onDisplayChanged(int id) {}
    };
    private Display otherScreen() {
        DisplayManager all = getSystemService(DisplayManager.class);
        for (Display d : all.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) if (getDisplay() != null && d.getDisplayId() != getDisplay().getDisplayId() && (d.getFlags() & Display.FLAG_PRIVATE) == 0) return d;
        for (Display d : all.getDisplays()) if (getDisplay() != null && d.getDisplayId() != getDisplay().getDisplayId() && (d.getFlags() & Display.FLAG_PRIVATE) == 0) return d;
        return null;
    }
    private boolean wantsLower() { return getPreferences(MODE_PRIVATE).getBoolean("lower", true); }
    /** Opens, moves or closes the card on the second screen, whatever is right now. */
    private void lowerScreen() {
        Display d = started && wantsLower() ? otherScreen() : null;
        if (lower != null && (d == null || !lower.isShowing() || lower.getDisplay().getDisplayId() != d.getDisplayId())) {
            motion.second(null);
            try { lower.dismiss(); } catch (RuntimeException e) { /* its screen is gone already */ }
            lower = null;
        }
        if (lower != null || d == null) return;
        LowerScreen s = new LowerScreen(this, d, new LowerScreen.Host() {
            @Override public void act() { if (openCurrent()) next(); }
            @Override public void gamePage() { openCurrent(); }
            @Override public void check() { if (openCurrent()) MainActivity.this.check(); }
            @Override public void cancel() { MainActivity.this.cancel(); }
        });
        try { s.show(); } catch (RuntimeException e) { note("The second screen cannot be used: " + e.getMessage()); return; }
        lower = s;
        motion.second(s.backdrop);
        motion.wake();
        tellLower();
    }
    private Library.Entry current() { return entry != null && page != Page.HOME ? entry : home.chosen(); }
    private boolean openCurrent() {
        Library.Entry e = current();
        if (busy || e == null) return false;
        open(e);
        return page == Page.GAME;
    }
    private void tellLower() {
        if (lower != null && !busy && chosenCard != null && hasCards()) lower.explain(chosenCard, page == Page.GAME ? game.title : "RocsU Native");
        else if (lower != null) lower.show(current(), busy ? progressText != null && building ? "Building: " + progressText.getText() : doing : "");
    }
    @Override protected void onStart() {
        super.onStart();
        started = true;
        getSystemService(DisplayManager.class).registerDisplayListener(screens, null);
        lowerScreen();
    }
    @Override protected void onStop() {
        started = false;
        getSystemService(DisplayManager.class).unregisterDisplayListener(screens);
        lowerScreen();
        super.onStop();
    }

    /** The shelf comes and goes; the stone travels between the app's name and its place on the other pages. */
    private void showShelf(boolean on) {
        if (on == onShelf && home.getVisibility() == (on ? View.VISIBLE : View.INVISIBLE)) return;
        onShelf = on;
        moveStone(true);
        home.animate().cancel();
        home.setDescendantFocusability(on ? ViewGroup.FOCUS_AFTER_DESCENDANTS : ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        if (on) home.setVisibility(View.VISIBLE);
        if (!Motion.allowed()) { home.setAlpha(1); if (!on) home.setVisibility(View.INVISIBLE); return; }
        if (on) { home.setAlpha(0); home.setScaleX(1.06f); home.setScaleY(1.06f); }
        home.animate().alpha(on ? 1 : 0).scaleX(on ? 1 : 1.08f).scaleY(on ? 1 : 1.08f).setDuration(on ? 300 : 170).setInterpolator(new DecelerateInterpolator(1.6f))
                .withEndAction(() -> { if (!onShelf) home.setVisibility(View.INVISIBLE); }).start();
    }
    private void moveStone(boolean glide) {
        int w = stone.getWidth(), h = stone.getHeight();
        if (w == 0 || h == 0) return;
        float size = 1, x = 0, y = 0;
        if (onShelf) { size = dp(66) / (float) Math.min(w, h); x = dp(54) - stone.getLeft() - w / 2f; y = dp(42) - stone.getTop() - h / 2f; }
        else if (rockPlace != null) {
            if (!rockPlace.isLaidOut() || !rockPlace.isAttachedToWindow()) return;  // it calls us again
            android.graphics.Rect r = new android.graphics.Rect(0, 0, rockPlace.getWidth(), rockPlace.getHeight());
            pages.offsetDescendantRectToMyCoords(rockPlace, r);
            size = (rockSmall ? dp(92) : Math.min(r.width(), r.height())) / (float) Math.min(w, h);
            x = (rockSmall ? r.right - dp(16) : r.exactCenterX()) - frame.getLeft() - stone.getLeft() - w / 2f;
            y = (rockSmall ? r.bottom - dp(24) : r.exactCenterY()) - frame.getTop() - stone.getTop() - h / 2f;
        }
        stone.animate().cancel();
        if (glide && Motion.allowed()) { stone.animate().scaleX(size).scaleY(size).translationX(x).translationY(y).setDuration(420).setInterpolator(new DecelerateInterpolator(2)).start(); return; }
        stone.setScaleX(size); stone.setScaleY(size); stone.setTranslationX(x); stone.setTranslationY(y);
    }

    private Set<String> folders() { return new TreeSet<>(getPreferences(MODE_PRIVATE).getStringSet("folders", new HashSet<>())); }
    private void addFolder(File f) { Set<String> all = folders(); all.add(f.getPath()); getPreferences(MODE_PRIVATE).edit().putStringSet("folders", all).apply(); }

    /** Looks for games again. If nothing changed on the storage, the shelf stays as it is. `then` runs once they are on it. */
    private void rescan(Runnable then) {
        if (!Environment.isExternalStorageManager()) return;
        int mine = ++scans;
        Set<String> folders = folders();
        new Thread(() -> {
            List<Library.Entry> found = library.find(folders);
            runOnUiThread(() -> { if (mine == scans) shelve(found, mine, then); });
        }).start();
    }
    private void shelve(List<Library.Entry> found, int mine, Runnable then) {
        for (int k = 0; k < found.size(); k++)  // keep what was read already
            for (Library.Entry old : games) if (old.loaded && old.problem.isEmpty() && old.source.equals(found.get(k).source) && old.size == found.get(k).size && old.changed == found.get(k).changed) found.set(k, old);
        boolean first = games.isEmpty();
        games = found;
        String last = getPreferences(MODE_PRIVATE).getString("path", "");
        int k = 0;
        for (int i = 0; i < games.size(); i++) if (games.get(i).source.getPath().equals(last)) k = i;
        home.set(games);
        if (page == Page.HOME && !busy && (first || games.isEmpty())) show(Page.HOME);
        List<Library.Entry> todo = new ArrayList<>(games);
        if (!todo.isEmpty()) todo.add(0, todo.remove(k));  // the chosen one first, and only once
        new Thread(() -> {
            for (Library.Entry e : todo) {
                if (mine != scans) return;
                if (e.loaded) continue;
                library.load(e, newTool());
                runOnUiThread(() -> {
                    e.loaded = true;
                    if (mine != scans) return;
                    log.found(e.title, timed(e.title + "\nFile: " + e.source.getName() + (e.problem.isEmpty() ? "\nProgram: " + e.game.program.getName() + ", " + e.game.program.length() + " bytes\nSHA-256: " + e.hash + "\n" + e.state() + (e.told.isEmpty() ? "" : "\n" + e.told.trim()) : "\n" + e.problem)));
                    home.refresh();
                    startWanted(false);
                });
            }
            runOnUiThread(() -> { if (mine == scans) { startWanted(true); tellFrontends(); } });
            try { if (mine == scans) library.tidy(todo); } catch (Exception e) { /* only space, next time again */ }
        }).start();
        if (then != null) then.run();
    }

    private void open(Library.Entry e) {
        if (busy || !e.loaded) return;
        if (!e.problem.isEmpty()) { say(e.problem, true); title = e.title; show(Page.PROBLEM); return; }
        entry = e;
        game = e.game;
        saved = e.saved;
        built = e.built;
        fingerprint = e.hash;
        say("", false);
        show(Page.GAME);
    }

    private int dp(float v) { return Look.dp(this, v); }

    private void show(Page p) {
        if (p == Page.UPDATE) { showPopup(false); return; }  // it lies in front of the page that is open
        page = p;
        rockPlace = null;
        chosenCard = null;
        cardWords = null;
        if (p == Page.HOME && !busy && newer != null && !offered) stage.post(this::offer);
        LinearLayout old = column;
        boolean covers = p == Page.HOME && !games.isEmpty();
        if (covers) {
            for (int k = stage.getChildCount() - 1; k >= 0; k--) if (stage.getChildAt(k) != old || !wide || !Motion.allowed()) stage.removeViewAt(k);
            if (old != null && old.getParent() != null) {
                old.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
                deaf(old);
                old.animate().alpha(0).setStartDelay(0).setDuration(110).withEndAction(() -> stage.removeView(old)).start();
            }
            column = null;
            output = null;
            outputScroll = null;
            progressText = null;
            shownPlace = "";
            shownDepth = 0;
            showShelf(true);
            home.say(notice, noticeIsBad);
            home.refresh();
            home.focus();
            motion.wake();
            tellLower();
            return;
        }
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_VERTICAL);
        column.setClipChildren(false);
        column.setClipToPadding(false);
        column.setTag(wide && hasCards());
        if (wide && hasCards()) column.setPadding(dp(24), dp(14), dp(24), dp(10)); else column.setPadding(dp(16), dp(20), dp(28), dp(16));
        output = null;
        outputScroll = null;
        progressText = null;
        first = null;
        switch (p) {
            case HOME: welcome(); break;
            case GAME: gamePage(); break;
            case PROBLEM: problemPage(); break;
            case CHECK: checkPage(); break;
            case FOLDERS: foldersPage(); break;
            case ALLOW: allowPage(); break;
            case BROWSE: browsePage(); break;
            case OUTPUT: outputPage(); break;
            case LOG: logPage(); break;
            case MORE: more(); break;
            case FILES: filesPage(); break;
            case ABOUT: aboutPage(); break;
            case DRIVERS: driversPage(); break;
            case FRONTENDS: frontendsPage(); break;
            case FRONTEND: frontendPage(); break;
        }
        hints();
        if (!wide) {  // the stone sits on top: buttons come first, and the stone gets the room that is left
            boolean panel = false;
            for (int i = 0; i < column.getChildCount(); i++) panel |= ((LinearLayout.LayoutParams) column.getChildAt(i).getLayoutParams()).weight > 0;
            stage.setLayoutParams(panel ? new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1.3f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        }
        place(column);
        stage.addView(column);
        showShelf(false);
        moveStone(true);
        if (first != null) {
            first.setFocusedByDefault(true);
            if (byButtons) first.requestFocusFromTouch(); else first.requestFocus();  // the first button after a touch must not be lost
        }
        change(old);
        motion.wake();
        tellLower();
    }

    /** Going deeper, pages come from the right; going back, from the left. The same page again just changes. */
    private void change(LinearLayout old) {
        String place = page + (page == Page.BROWSE ? String.valueOf(browsing) : page == Page.GAME ? fingerprint : "");
        int depth = page == Page.HOME ? 0 : page == Page.BROWSE ? 2 + (browsing == null ? 0 : browsing.getPath().length()) : page == Page.OUTPUT || page == Page.LOG || page == Page.CHECK || page == Page.FOLDERS || page == Page.FILES || page == Page.ABOUT || page == Page.DRIVERS || page == Page.FRONTENDS ? 2 : page == Page.FRONTEND ? 3 : 1;
        int side = depth < shownDepth ? -1 : 1;
        boolean same = place.equals(shownPlace);
        shownPlace = place;
        shownDepth = depth;
        for (int k = stage.getChildCount() - 1; k >= 0; k--) if (stage.getChildAt(k) != column && (stage.getChildAt(k) != old || same || !wide || !Motion.allowed())) stage.removeViewAt(k);
        if (same || !Motion.allowed()) return;
        if (old != null && old.getParent() != null) {
            old.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
            deaf(old);
            old.animate().alpha(0).translationX(-side * dp(46)).setDuration(130).setInterpolator(new AccelerateInterpolator()).withEndAction(() -> stage.removeView(old)).start();
        }
        List<View> parts = new ArrayList<>();
        parts(column, parts);
        for (int k = 0; k < parts.size(); k++) enter(parts.get(k), side * dp(64), 40 + 32 * Math.min(k, 9));
    }
    private static void parts(ViewGroup of, List<View> out) {
        for (int k = 0; k < of.getChildCount(); k++) if ("parts".equals(of.getChildAt(k).getTag())) parts((ViewGroup) of.getChildAt(k), out); else out.add(of.getChildAt(k));
    }
    private static void enter(View v, float from, long wait) {
        v.setAlpha(0);
        v.setTranslationX(from);
        v.animate().alpha(1).translationX(0).setStartDelay(wait).setDuration(380).setInterpolator(new DecelerateInterpolator(2.4f)).start();
    }
    private static void deaf(View v) {  // a page that leaves no longer takes touches
        v.setClickable(false);
        if (v instanceof ViewGroup) for (int k = 0; k < ((ViewGroup) v).getChildCount(); k++) deaf(((ViewGroup) v).getChildAt(k));
    }

    /** 120 Hz where the screen can do it. */
    private void fastestRefresh() {
        Display d = getDisplay();
        if (d == null) return;
        Display.Mode best = d.getMode();
        for (Display.Mode m : d.getSupportedModes())
            if (m.getPhysicalWidth() == best.getPhysicalWidth() && m.getPhysicalHeight() == best.getPhysicalHeight() && m.getRefreshRate() > best.getRefreshRate()) best = m;
        WindowManager.LayoutParams a = getWindow().getAttributes();
        a.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(a);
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
        r.setBaselineAligned(false);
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
        if (wide && hasCards()) return;  // they need the room, and have a back button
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

    private void welcome() {
        stone.set("", 0, null);
        title("Add your Wii U games");
        line(notice.isEmpty() ? "Choose a game you dumped yourself: a .wua file, or a decrypted folder with code, content and meta inside. All games next to it are added too." : notice, noticeIsBad ? Look.GARNET : Look.HAZE);
        gold("Add games", this::pickFolder);
        row("Get our test programs", (Runnable) this::copySamples, "More", (Runnable) this::settings);
        early();
    }
    private void early() {
        TextView early = line("Early test version: games have mistakes and slow places. The gold button starts one.", Look.HAZE);
        early.setTextSize(14);
        ((LinearLayout.LayoutParams) early.getLayoutParams()).topMargin = dp(16);
    }

    /** The left side of a page with cards. The words and the gold button go into `column` for a moment, so the same helpers can be used. */
    private void cardPage(View picture, int height, String name, String[] chips, String words, int color, String button, Runnable action, List<Card> cards) {
        LinearLayout all = column, left = wide ? new LinearLayout(this) : column;
        LinearLayout sides = new LinearLayout(this);
        if (wide) {
            sides.setTag("parts");
            sides.setClipChildren(false);
            left.setTag("parts");
            left.setOrientation(LinearLayout.VERTICAL);
            left.setClipChildren(false);
            BarButton back = new BarButton(this, BarButton.Icon.BACK, "Back", this::onBackPressed);
            LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(dp(48), dp(40));
            at.leftMargin = -dp(8);
            left.addView(back, at);
            at = new LinearLayout.LayoutParams(picture.getTag() == null ? LayoutParams.MATCH_PARENT : height, height > 0 ? height : 0, height > 0 ? 0 : 1);
            at.topMargin = dp(8);
            left.addView(picture, at);
            rockPlace = picture;
            rockSmall = picture instanceof ImageView;
            picture.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> { if (r - l != or - ol || b - t != ob - ot) v.post(() -> { if (rockPlace == v) moveStone(true); }); });
        }
        TextView title = Look.text(this, name, wide ? 22 : 28, 800, Look.QUARTZ);
        title.setMaxLines(2);
        title.setEllipsize(TextUtils.TruncateAt.END);
        title.setAccessibilityHeading(true);
        title.setPadding(0, dp(12), 0, dp(6));
        left.addView(title);
        LinearLayout row = new LinearLayout(this);
        for (String c : chips) {
            if (c == null) continue;
            TextView chip = Look.text(this, c, 13, 500, Look.QUARTZ);
            chip.setSingleLine(true);
            chip.setPadding(dp(10), dp(4), dp(10), dp(4));
            chip.setBackground(new Look.Cut(dp(6), 0, 0x2EF5BC4B, 0x2EF5BC4B, 0));
            LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
            at.rightMargin = dp(6);
            row.addView(chip, at);
        }
        left.addView(row);
        TextView state = Look.text(this, words, 14, 400, color);
        state.setMaxLines(3);
        state.setEllipsize(TextUtils.TruncateAt.END);
        state.setPadding(0, dp(8), 0, 0);
        left.addView(state);
        if (wide && height > 0) left.addView(new View(this), new LinearLayout.LayoutParams(1, 0, 1));
        column = left;
        Button gold = gold(button, action);
        ((LinearLayout.LayoutParams) gold.getLayoutParams()).topMargin = dp(10);
        column = all;

        LinearLayout grid = new LinearLayout(this);
        grid.setTag("parts");
        grid.setOrientation(LinearLayout.VERTICAL);
        ScrollView scroll = new GlideScroll(this);
        scroll.setTag("parts");
        scroll.setVerticalScrollBarEnabled(false);
        keepInside(scroll);
        scroll.addView(grid);
        LinearLayout line = null;
        for (int k = 0; k < cards.size(); k++) {
            Card card = cards.get(k);
            if (k % 2 == 0) {
                line = new LinearLayout(this);
                LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
                if (k > 0) at.topMargin = dp(8);
                grid.addView(line, at);
            }
            LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1);
            if (k % 2 == 1) at.leftMargin = dp(8);
            line.addView(card, at);
            Page here = page;
            card.setOnFocusChangeListener((v, on) -> {
                if (on) { chosenCard = card; lastCard.put(here, card.title); if (cardWords != null) cardWords.setText(card.about); }
                else if (chosenCard == card) chosenCard = null;
                stage.post(this::tellLower);
            });
            if (card.title.equals(lastCard.get(page))) first = card;
        }
        LinearLayout right = wide ? new LinearLayout(this) : column;
        if (wide) { right.setTag("parts"); right.setOrientation(LinearLayout.VERTICAL); }
        LinearLayout.LayoutParams rest = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1);
        if (!wide) rest.topMargin = dp(14);
        right.addView(scroll, rest);
        if (lower == null) {
            cardWords = Look.text(this, "", 14, 400, Look.HAZE);
            cardWords.setLines(2);
            cardWords.setEllipsize(TextUtils.TruncateAt.END);
            cardWords.setPadding(dp(4), dp(8), dp(4), 0);
            right.addView(cardWords, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        }
        if (!wide) return;
        sides.addView(left, new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.29f));
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.71f);
        at.leftMargin = dp(22);
        sides.addView(right, at);
        column.addView(sides, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1));
    }
    private String size(long bytes) { return Formatter.formatShortFileSize(this, bytes); }
    private static String day(long when) { return java.text.DateFormat.getDateInstance(java.text.DateFormat.MEDIUM).format(new Date(when)); }

    private void gamePage() {
        stone.set(fingerprint, built ? 1 : 0, entry.gem);
        boolean ready = entry.supported();
        View picture = new View(this);
        int height = dp(Math.max(72, Math.min(150, getResources().getConfiguration().screenHeightDp - 290)));  // room for a long name and state
        if (entry.cover != null) {
            ImageView v = new ImageView(this);
            v.setImageBitmap(entry.cover);
            v.setScaleType(ImageView.ScaleType.CENTER_CROP);
            if (!entry.wide) v.setTag("square");
            v.setClipToOutline(true);
            v.setOutlineProvider(new ViewOutlineProvider() {  // two corners cut off, as on the shelf
                @Override public void getOutline(View on, android.graphics.Outline o) { o.setPath(Look.cut(0, 0, on.getWidth(), on.getHeight(), dp(12), new android.graphics.Path())); }
            });
            picture = v;
        }
        String have = entry.needs - entry.missing + " of " + entry.needs, archive = entry.source.isFile() ? ".wua file, " + size(entry.size) : "Dump folder";
        List<Card> cards = new ArrayList<>();
        cards.add(new Card(this, Sign.Kind.BUILD, built ? "Build again" : "Build", built ? "Built, " + size(saved.length()) : "Not built yet",
                "Translates the game's program into code for this device. Once is enough, until a new version of RocsU says otherwise.", this::build,
                built ? new String[] {"Size on this device", size(saved.length()), "Built on", day(saved.lastModified())} : new String[0]));
        cards.add(new Card(this, Sign.Kind.CHECK, "Check game", have + " functions ready", "Shows what this game asks from the Wii U's system, and what RocsU does not have yet.", this::check,
                "System functions ready", have, "Unknown instructions", "" + entry.unknown));
        cards.add(new Card(this, Sign.Kind.ROCK, "Rock color", built && entry.gem != null ? entry.gem.title : "Comes with the build", "Every game gets its own color when its build is finished. Select this to try the next one.", () -> {
            if (!built || entry.gem == null) { say("Build the game first. Then its rock gets a color.", false); show(Page.GAME); say("", false); return; }
            entry.gem = library.nextGem(entry.hash, entry.gem);
            home.refresh();
            show(Page.GAME);
            motion.celebrate();
        }, "Colors to choose from", "" + Gem.values().length));
        cards.add(new Card(this, Sign.Kind.FILES, "Files", archive, "Where the game and its build are, and how to delete the build. Your game file is never changed.", () -> show(Page.FILES), "Game", entry.source.getName(), "Kind", archive));
        cards.add(new Card(this, Sign.Kind.LOG, "Log", "Save or share it", "Everything RocsU did since you opened it. If something goes wrong, share this. It holds no game data.", () -> show(Page.LOG)));
        cardPage(picture, height, game.title, new String[] {built ? "Built" : "Not built", built && entry.gem != null ? entry.gem.title : null},
                !notice.isEmpty() ? notice : ready && !built ? "You only need to build it once." : ready ? drawsAsGame() ? "Ready to try. Expect mistakes and slow places." : "Ready to run." : "It cannot be played yet: " + entry.gaps() + ".",
                noticeIsBad ? Look.GARNET : built && ready ? Look.TURQUOISE : Look.HAZE, entry.action(), this::next, cards);
    }

    private void filesPage() {
        title("Files");
        line("Your game file is never changed.", Look.HAZE);
        textPanel("Game\n" + entry.source.getPath() + (entry.source.isFile() ? "\n" + size(entry.size) : "") + "\n\nProgram\n" + game.program.getName() + ", " + size(game.program.length()) + "\nSHA-256 " + entry.hash
                + "\n\nBuild\n" + (built ? size(saved.length()) + ", made on " + day(saved.lastModified()) : "None yet"));
        if (built) row("Back", (Runnable) this::back, "Delete the build", (Runnable) () -> {
            boolean gone = saved.delete();
            for (String end : new String[] {"", ".driver", ".ways", ".ways.trying", ".shaders", ".shaders.trying"}) new File(saved.getPath() + ".gpu" + end).delete();  // what is kept for the graphics chip
            if (gone) { built = entry.built = false; note("Deleted the build of " + game.title); home.refresh(); }
            say(gone ? "The build is deleted. You can build it again at any time." : "The build cannot be deleted.", !gone);
            show(Page.GAME);
            say("", false);
        });
        else row("Back", (Runnable) this::back);
    }

    /** The gold button of a game. */
    private void next() { if (!built) build(); else if (entry.supported()) play(); else tryStart(); }

    private void problemPage() {
        stone.set("", 0, null);
        title(title);
        line(notice, Look.GARNET);
        row("Back", (Runnable) () -> show(Page.HOME));
    }

    /** What the game needs, and what we do not have yet. It also goes into the log, so the user can send it. */
    private void check() {
        if (!log.has(entry.report)) { log.about(game.title); note("Check game: " + game.title); log.add(entry.report); }
        show(Page.CHECK);
    }
    private void checkPage() {
        title("Check game");
        line(entry.supported() ? "Everything this game asks for is there." : "System functions of the Wii U that this game uses: " + entry.needs + ". Ready: " + (entry.needs - entry.missing) + ". Missing: " + entry.missing + "."
                + (entry.unknown == 0 ? "" : " Unknown instructions: " + entry.unknown + "."), Look.HAZE);
        textPanel(entry.report);
        row("Save the log", (Runnable) this::saveLog, "Share", (Runnable) this::shareLog, "Back", (Runnable) this::back);
    }

    private void foldersPage() {
        title("Game folders");
        line("Select a folder to take it off the shelf. Your files stay where they are.", Look.HAZE);
        LinearLayout list = list();
        for (String f : folders()) entry(list, f, () -> {
            Set<String> left = folders();
            left.remove(f);
            getPreferences(MODE_PRIVATE).edit().putStringSet("folders", left).apply();
            rescan(null);
            show(Page.FOLDERS);
        });
        if (list.getChildCount() == 0) list.addView(Look.text(this, "No folders yet.", 16, 400, Look.HAZE));
        row("Add games", (Runnable) this::pickFolder, "Back", (Runnable) () -> show(Page.MORE));
    }

    // --- frontends ------------------------------------------------------------------------------------

    static final String START = "rocsuStart";
    private String starting;      // the game that a frontend wants, until it is found
    private boolean forFrontend;  // when this game ends, the frontend comes back
    private Frontends.Kind frontend = Frontends.Kind.ESDE;
    private Frontends frontends() { return new Frontends(this, library); }

    /** The games are read again when we come to the front, and startWanted() hears about each of them. */
    private void fromFrontend(Intent i) {
        String wanted = i.getStringExtra(START);
        if (wanted == null || (i.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) return;
        i.removeExtra(START);
        note("A frontend asks for " + (wanted.startsWith("hash:") ? "the game " + wanted.substring(5, 17) : new File(wanted).getName()));
        if (busy) { android.widget.Toast.makeText(this, "RocsU is busy. Try again when it has finished.", android.widget.Toast.LENGTH_LONG).show(); return; }
        if (popup != null) closePopup();
        starting = wanted;
        say("Starting your game", false);
        show(Page.HOME);
    }
    /** last: every game has been read. */
    private void startWanted(boolean last) {
        if (starting == null || busy) return;
        for (Library.Entry e : games) {
            if (!e.loaded || !isWanted(e)) continue;
            starting = null;
            open(e);
            if (page != Page.GAME) return;  // it has a problem, and the page says which
            if (!built) { say("Build this game first. After that, it starts from your frontend.", false); show(Page.GAME); return; }
            if (!e.supported()) return;
            forFrontend = true;
            play();
            return;
        }
        if (!last) return;
        starting = null;
        say("The game that your frontend asked for is not on your shelf. Press \"Add games\" and pick the folder that it is in.", true);
        show(Page.HOME);
    }
    private boolean isWanted(Library.Entry e) {
        if (starting.startsWith("hash:")) return starting.equals("hash:" + e.hash);
        try {
            String wanted = new File(starting).getCanonicalPath(), here = e.source.getCanonicalPath();
            return wanted.equals(here) || wanted.startsWith(here + "/");  // a frontend may know a folder's program and not the folder
        } catch (IOException x) { return false; }
    }
    /** Once a frontend was added, its list follows the builds. */
    private void tellFrontends() {
        if (!getPreferences(MODE_PRIVATE).getBoolean("frontends", false) || !Environment.isExternalStorageManager()) return;
        try { frontends().refresh(games); } catch (IOException e) { note("The list for frontends is not up to date: " + e.getMessage()); }
    }
    private Runnable to(Frontends.Kind k) { return () -> { frontend = k; say("", false); show(Page.FRONTEND); }; }
    private void frontendsPage() {
        title("Add to Frontend");
        line("A frontend is an app that shows the games of all your emulators in one place. Which one do you use?", Look.HAZE);
        row("ES-DE", to(Frontends.Kind.ESDE), "Daijisho", to(Frontends.Kind.DAIJISHO));
        row("Cocoon", to(Frontends.Kind.COCOON), "iisu", to(Frontends.Kind.IISU));
        row("Back", (Runnable) this::back);
    }
    private void frontendPage() {
        title("Add to " + frontend.title);
        if (!notice.isEmpty()) line(notice, noticeIsBad ? Look.GARNET : Look.TURQUOISE);
        StringBuilder s = new StringBuilder();
        for (int k = 0; k < frontend.steps.length; k++) s.append(k == 0 ? "" : "\n").append(k + 1).append(". ").append(frontend.steps[k]);
        s.append("\n\nOnly games that you have built are shown. New ones are added by themselves.");
        textPanel(s);
        output.setTypeface(Look.font(this, 400));
        output.setTextSize(16);
        Runnable add = () -> {
            if (!Environment.isExternalStorageManager()) { say("RocsU needs access to your files first. Add your games, then come back.", true); show(Page.FRONTEND); return; }
            try {
                int n = frontends().refresh(games);
                String done = frontends().add(frontend);
                getPreferences(MODE_PRIVATE).edit().putBoolean("frontends", true).apply();
                note(frontend.title + ": added, with " + n + (n == 1 ? " game" : " games"));
                say(done + (n == 0 ? " You have no built game yet." : ""), false);
                sounds.play(Sounds.Sound.SAVED);
            } catch (IOException e) { note(frontend.title + ": " + e.getMessage()); say("That did not work: " + e.getMessage() + ".", true); sounds.play(Sounds.Sound.WRONG); }
            show(Page.FRONTEND);
        };
        row(frontend.button, add, "Back", (Runnable) this::back);
    }

    // --- graphics drivers ----------------------------------------------------------------------------

    private boolean allCores() { return getPreferences(MODE_PRIVATE).getBoolean("cores", true); }
    private Drivers drivers() { return new Drivers(getFilesDir()); }
    /** The chosen one, or null for the device's own. */
    private Drivers.Driver driver() { String id = getPreferences(MODE_PRIVATE).getString("driver", ""); return id.isEmpty() ? null : drivers().find(id); }
    private void choose(Drivers.Driver d) { getPreferences(MODE_PRIVATE).edit().putString("driver", d == null ? "" : d.id()).apply(); }
    private void driversPage() {
        title("Graphics driver");
        if (!notice.isEmpty()) line(notice, noticeIsBad ? Look.GARNET : Look.TURQUOISE);
        else line("RocsU brings no drivers. Add a .zip file with one, like Turnip, from someone you trust: a driver can do everything that RocsU can. Then use \"Test the graphics\".", Look.HAZE);
        LinearLayout list = list();
        Drivers.Driver now = driver();
        Button own = entry(list, now == null ? "The device's own  (in use)" : "The device's own", () -> { choose(null); say("The device's own driver is in use.", false); show(Page.DRIVERS); });
        if (now == null) own.setTextColor(Look.GOLD);
        for (Drivers.Driver d : drivers().all()) {
            boolean used = now != null && now.id().equals(d.id());
            Button b = entry(list, used ? d.title + "  (in use)" : d.title, () -> { choose(d); say(d.title + " is in use from the next start of a game.", false); show(Page.DRIVERS); });
            if (used) { b.setTextColor(Look.GOLD); first = b; }
        }
        Runnable add = () -> {
            if (!Environment.isExternalStorageManager()) { say("RocsU needs access to your files first. Add your games, then come back.", true); show(Page.DRIVERS); return; }
            wantsDriver = true;
            File downloads = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS);
            browsing = downloads.isDirectory() ? downloads : null;
            cameFrom = "";
            say("", false);
            show(Page.BROWSE);
        };
        if (now == null) row("Add a driver", add, "Back", (Runnable) this::back);
        else row("Add a driver", add, "Delete it", (Runnable) () -> { drivers().remove(now); choose(null); say(now.title + " is deleted. The device's own driver is in use.", false); show(Page.DRIVERS); }, "Back", (Runnable) this::back);
    }
    private boolean wantsDriver;  // the browser looks for a driver, not for a game
    private void addDriver(File zip) {
        begin("Adding the graphics driver " + zip.getName());
        Drivers.Driver[] got = {null};
        work(false, Page.OUTPUT, () -> { try { got[0] = drivers().add(zip); } catch (Drivers.Refused e) { throw new GameFolder.Refused(e.getMessage()); } }, () -> {
            wantsDriver = false;
            if (got[0] != null) { choose(got[0]); note(got[0].title + " is added"); say(got[0].title + " is in use. Try \"Test the graphics\" in the settings now.", false); sounds.play(Sounds.Sound.DONE); }
            show(Page.DRIVERS);
        });
    }

    private LinearLayout list() {
        LinearLayout list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(dp(8), dp(4), dp(8), dp(4));
        list.setClipToPadding(false);
        ScrollView scroll = new GlideScroll(this);
        keepInside(scroll);
        scroll.addView(list);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1);
        at.topMargin = dp(12);
        column.addView(scroll, at);
        return list;
    }
    private Button entry(LinearLayout list, String name, Runnable action) {
        Button b = Look.button(this, name, false, action);
        b.setSingleLine(true);
        b.setEllipsize(TextUtils.TruncateAt.END);
        LinearLayout.LayoutParams one = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        one.bottomMargin = dp(8);
        list.addView(b, one);
        if (first == null) first = b;
        return b;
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
        else row("Back", (Runnable) this::back, "Save the log", (Runnable) this::saveLog, "Share", (Runnable) this::shareLog);
    }

    private void logPage() {
        title("Log");
        if (!notice.isEmpty()) line(notice, noticeIsBad ? Look.GARNET : Look.TURQUOISE);
        textPanel(logText());
        toEnd();
        row("Save the log", (Runnable) this::saveLog, "Share", (Runnable) this::shareLog, "Back", (Runnable) this::back);
    }

    private void settings() { sounds.play(Sounds.Sound.SETTINGS); show(Page.MORE); }
    private void more() {
        SharedPreferences notes = getPreferences(MODE_PRIVATE);
        int folders = folders().size();
        List<Card> cards = new ArrayList<>();
        cards.add(new Card(this, Sign.Kind.FOLDERS, "Game folders", folders == 0 ? "None yet" : folders == 1 ? "1 folder" : folders + " folders", "The folders RocsU looks in for games. Add more, or take one off the shelf. Your files stay where they are.", () -> show(Page.FOLDERS), "Games found", "" + games.size()));
        cards.add(new Card(this, Sign.Kind.SHELF, "Add to Frontend", "Cocoon, iisu, Daijisho, ES-DE", "Shows your built games in another app that has all your games. With a short guide for each.", () -> show(Page.FRONTENDS)));
        cards.add(new Card(this, Sign.Kind.UPDATE, "Updates", !notice.isEmpty() ? notice : asking ? "Looking for an update" : newer != null ? newer.version + " is out" : "Look for an update",
                "Asks GitHub for a newer version, and updates from inside the app. It sends nothing about you, your device or your games.", this::updatePageOrAsk, "You have", version()));
        cards.add(new Card(this, Sign.Kind.CLOCK, "Automatic checks", looksForUpdates() ? "On" : "Off", "Looks for an update when you open the app, and shows it to you.", () -> {
            notes.edit().putBoolean("updates", !looksForUpdates()).apply();
            sounds.play(looksForUpdates() ? Sounds.Sound.ON : Sounds.Sound.OFF);
            show(Page.MORE);
        }));
        if (otherScreen() != null) cards.add(new Card(this, Sign.Kind.SCREENS, "Second screen", wantsLower() ? "On" : "Off", "Shows the chosen game and explains settings on the lower screen.", () -> {
            notes.edit().putBoolean("lower", !wantsLower()).apply();
            sounds.play(wantsLower() ? Sounds.Sound.ON : Sounds.Sound.OFF);
            lowerScreen();
            show(Page.MORE);
        }));
        cards.add(new Card(this, Sign.Kind.SOUND, "Sound effects", sounds.effects(), "A stone, gem or drop of water for everything you do in the app. Games are not changed.", () -> { sounds.nextEffects(); show(Page.MORE); }));
        cards.add(new Card(this, Sign.Kind.MUSIC, "Lobby music", sounds.music(), "RocsU's own music, played on stones and gems. It stops when a game starts, and stays silent while you listen to something else.", () -> { sounds.nextMusic(); show(Page.MORE); }));
        cards.add(new Card(this, Sign.Kind.GAUGE, "Processor cores", allCores() ? "All at once" : "One at a time", "A Wii U has three cores that work at the same time. All at once is faster. If a game stops, stands still or behaves strangely, try one at a time.", () -> {
            notes.edit().putBoolean("cores", !allCores()).apply();
            sounds.play(allCores() ? Sounds.Sound.ON : Sounds.Sound.OFF);
            show(Page.MORE);
        }));
        Drivers.Driver driver = driver();
        cards.add(new Card(this, Sign.Kind.SLIDERS, "Graphics driver", driver == null ? "The device's own" : driver.title, "The part of the system that talks to the graphics chip. You can add another one, like Turnip, for Adreno chips. It can be faster or slower, or not work at all.", () -> show(Page.DRIVERS)));
        cards.add(new Card(this, Sign.Kind.DEVICE, "Test this device", notes.getString("deviceTest", "Not done yet"), "Runs all of RocsU's own tests here. It takes a few minutes.", this::testDevice, "Last result", notes.getString("deviceTest", "Not done yet")));
        cards.add(new Card(this, Sign.Kind.PICTURE, "Test the graphics", notes.getString("graphicsTest", "Not done yet"), "Draws three turning cubes, then compares a still picture point by point with the right one.", this::testGraphics, "Last result", notes.getString("graphicsTest", "Not done yet")));
        cards.add(new Card(this, Sign.Kind.PROGRAMS, "Test programs", "Copy them to Documents", "Three small programs of our own, to try building and running without a game.", this::copySamples));
        cards.add(new Card(this, Sign.Kind.LOG, "Log", "Save or share it", "Everything RocsU did since you opened it. If something goes wrong, share this. It holds no game data.", () -> { game = null; show(Page.LOG); }));
        cards.add(new Card(this, Sign.Kind.ABOUT, "About", "Credits and licenses", "RocsU Native is free and open source, under the GPL-3.0 license.", () -> show(Page.ABOUT), "Made by", "Lollipopps-Dev"));
        cardPage(new View(this), 0, "RocsU Native", new String[] {version(), "GPL-3.0"}, "Made by Lollipopps-Dev. Free and open source.", Look.HAZE,
                newer != null ? "Update to " + newer.version : "Add games", newer != null ? this::updatePageOrAsk : this::pickFolder, cards);
    }

    private void aboutPage() {
        title("About RocsU Native");
        line("Made by Lollipopps-Dev. github.com/lollipopps-Dev/RocsU-Native", Look.HAZE);
        String credits;
        try (InputStream in = getAssets().open("licenses/THIRD_PARTY.md")) {
            credits = new String(in.readAllBytes(), "UTF-8").replaceAll("\\[([^\\]]*)\\]\\(([^)]*)\\)", "$1 ($2)").replaceAll("(?m)^\\|[- |]*\\|$\\n?", "").replaceAll("(?m)^\\| ?| ?\\|$", "").replace(" | ", "\n  ").replaceAll("[`*]|(?m)^#+ ", "");
        } catch (IOException e) { credits = "The credits cannot be read: " + e; }
        textPanel(facts() + "\n" + credits);
        output.setTypeface(Look.font(this, 400));
        row("Back", (Runnable) this::back);
    }

    private boolean byButtons;  // the last input: a button, or a finger
    private String title = "";  // of a game that could not be opened
    private void say(String s, boolean bad) { notice = s; noticeIsBad = bad; if (bad && !s.isEmpty()) sounds.play(Sounds.Sound.WRONG); }

    // --- log and work ----------------------------------------------------------------------------------

    private void add(String s) {
        log.add(s);
        shownOutput.append(s);
        if (page == Page.OUTPUT && output != null) { output.append(s); toEnd(); }
    }
    private void addLater(String s) { runOnUiThread(() -> add(s)); }
    private void begin(String title) { begin(title, null); }
    private void begin(String title, String about) {  // about: the game's title, if it is about a game
        log.about(about);
        say("", false);
        shownOutput.setLength(0);
        outputTitle = doing = title;
        log.add("\n[" + time("HH:mm:ss") + "] " + title + "\n");
    }
    private void note(String s) { log.add(timed(s)); }
    private static String timed(String s) { return "[" + time("HH:mm:ss") + "] " + s + "\n"; }
    private static String time(String form) { return new SimpleDateFormat(form, Locale.ROOT).format(new Date()); }
    private Tool newTool() { return new Tool(new File(getApplicationInfo().nativeLibraryDir), getCacheDir()); }

    /** Runs slow work away from the screen, then `after` on it. A problem goes to the log and to `after`'s page as a notice. */
    private void work(boolean canCancel, Page during, Job job, Runnable after) {
        if (busy) return;
        busy = true;
        int mine = ++works;
        tool = canCancel ? newTool() : null;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        // Short work is over before a page for it would help, so that page waits a moment.
        if (canCancel) show(during);
        else stage.postDelayed(() -> { if (busy && mine == works) show(during); }, 350);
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

    private void cancel() {
        Tool t = tool;
        if (t != null) t.cancel();
        Updater u = updater;
        if (u != null) u.cancel();
    }
    /** A and B work as "select" and "back", whatever this device makes of them. */
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        // Android makes "fallback" presses out of buttons it has already sent once: those must not count twice. But it also makes
        // them out of sticks, and out of a D-pad that works like a stick, such as many handhelds have: those come only this way.
        byButtons = true;
        int k = e.getKeyCode();
        boolean arrow = k == KeyEvent.KEYCODE_DPAD_LEFT || k == KeyEvent.KEYCODE_DPAD_RIGHT || k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_DOWN;
        if (e.getAction() == KeyEvent.ACTION_DOWN && (arrow || (e.getFlags() & KeyEvent.FLAG_FALLBACK) == 0)) {
            motion.press(k == KeyEvent.KEYCODE_BUTTON_A ? KeyEvent.KEYCODE_DPAD_CENTER : k == KeyEvent.KEYCODE_BUTTON_B ? KeyEvent.KEYCODE_BACK : k, e.getRepeatCount() > 0);
            sound(k, e.getRepeatCount() > 0);
        }
        if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled() && (e.getFlags() & KeyEvent.FLAG_FALLBACK) == 0) {  // these two act when they are let go
            if (k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER) sounds.end(Sounds.Sound.SELECT, e.getDownTime());
            if (k == KeyEvent.KEYCODE_BUTTON_B || k == KeyEvent.KEYCODE_BACK) sounds.end(Sounds.Sound.BACK, e.getDownTime());
        }
        int key = e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A ? KeyEvent.KEYCODE_DPAD_CENTER : e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B ? KeyEvent.KEYCODE_BACK : 0;
        if (popup != null && SystemClock.uptimeMillis() - popupAt < 700 && key == KeyEvent.KEYCODE_DPAD_CENTER) return true;  // it came up just now: that press was meant for something else
        if (page == Page.HOME && onShelf && !busy && popup == null && e.getAction() == KeyEvent.ACTION_DOWN && e.getRepeatCount() == 0)
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_BUTTON_X: settings(); break;
                case KeyEvent.KEYCODE_BUTTON_Y: sounds.play(Sounds.Sound.VIEW); home.page(); break;
                case KeyEvent.KEYCODE_BUTTON_START: if (newer != null) show(Page.UPDATE); break;
                case KeyEvent.KEYCODE_BUTTON_SELECT: sounds.play(Sounds.Sound.VIEW); home.toggle(); break;
                case KeyEvent.KEYCODE_BUTTON_L1: home.step(-1); break;
                case KeyEvent.KEYCODE_BUTTON_R1: home.step(1); break;
            }
        // Android would turn X, Y, the shoulder buttons and others into "select" or "back". Outside the shelf they only move the stone.
        if (key == 0 && KeyEvent.isGamepadButton(e.getKeyCode())) return true;
        if (key == 0) return super.dispatchKeyEvent(e);
        return super.dispatchKeyEvent(new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(), key, e.getRepeatCount(), e.getMetaState(), e.getDeviceId(), e.getScanCode(), e.getFlags(), e.getSource()));
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) {  // the stone turns towards a finger
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            byButtons = false;
            float x = e.getX() - stone.getX() - stone.getWidth() / 2f, y = e.getY() - stone.getY() - stone.getHeight() / 2f, far = Math.max(1, (float) Math.hypot(x, y));
            motion.push(x / far, y / far, 0.4f, 0, 1);
            sounds.play(Sounds.Sound.TOUCH);
        }
        return super.dispatchTouchEvent(e);
    }
    private void sound(int key, boolean held) {
        Sounds.Sound s;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_UP: s = Sounds.Sound.UP; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: s = Sounds.Sound.DOWN; break;
            case KeyEvent.KEYCODE_DPAD_LEFT: s = Sounds.Sound.LEFT; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: s = Sounds.Sound.RIGHT; break;
            case KeyEvent.KEYCODE_BUTTON_L1: case KeyEvent.KEYCODE_BUTTON_L2: s = Sounds.Sound.PREVIOUS; break;
            case KeyEvent.KEYCODE_BUTTON_R1: case KeyEvent.KEYCODE_BUTTON_R2: s = Sounds.Sound.NEXT; break;
            default:
                if (held || !KeyEvent.isGamepadButton(key) || key == KeyEvent.KEYCODE_BUTTON_A || key == KeyEvent.KEYCODE_BUTTON_B) return;  // the volume buttons are not ours
                s = Sounds.Sound.OTHER;
        }
        sounds.play(s, held ? 0.4f : 1);
    }
    @Override public void onBackPressed() {
        sounds.play(Sounds.Sound.BACK);
        if (busy) cancel();
        else if (popup != null) closePopup();
        else if (page == Page.BROWSE && browsing != null) up();
        else if (page != Page.HOME) back();
        else super.onBackPressed();
    }
    private void back() {
        sounds.play(Sounds.Sound.BACK);
        say("", false);
        if (page == Page.BROWSE) { endBrowsing(); return; }
        if (page == Page.FRONTEND) { show(Page.FRONTENDS); return; }
        show((page == Page.OUTPUT || page == Page.LOG || page == Page.CHECK || page == Page.FILES) && game != null ? Page.GAME : page == Page.FOLDERS || page == Page.ABOUT || page == Page.DRIVERS || page == Page.FRONTENDS || page == Page.LOG || page == Page.OUTPUT ? Page.MORE : Page.HOME);
    }
    @Override protected void onDestroy() { cancel(); unregisterReceiver(installing); sounds.close(); super.onDestroy(); }

    // --- updates of this app -----------------------------------------------------------------------

    private boolean looksForUpdates() { return getPreferences(MODE_PRIVATE).getBoolean("updates", true); }

    /** Asks GitHub, away from the screen. `wanted`: the user pressed the button, so they get an answer in any case. */
    private void lookForUpdate(boolean wanted) {
        if (asking) return;
        asking = true;
        asked = SystemClock.elapsedRealtime();
        new Thread(() -> {
            Updater.Release found = null;
            String problem = "";
            try { found = Updater.latest(); } catch (IOException e) { problem = e instanceof java.net.UnknownHostException ? "No internet connection." : "Cannot ask GitHub: " + e.getMessage() + "."; }
            Updater.Release r = found != null && found.build > versionCode() ? found : null;
            String p = problem;
            runOnUiThread(() -> {
                if (isDestroyed()) return;
                asking = false;
                if (r != null) {
                    if (newer == null || newer.build != r.build) note("A newer version is out: " + r.version);
                    newer = r;
                    home.offer(r.version);
                    if (page == Page.HOME && !busy && !wanted) offer();
                } else if (!p.isEmpty()) note("Looking for an update: " + p);
                if (busy || page != Page.MORE || popup != null) return;
                if (wanted && r != null) { show(Page.UPDATE); return; }
                if (wanted) say(p.isEmpty() ? "You have the newest version." : p, !p.isEmpty());
                show(Page.MORE);
                say("", false);
            });
        }).start();
    }
    private void updatePageOrAsk() {
        if (newer != null) { say("", false); show(Page.UPDATE); return; }
        lookForUpdate(true);
        show(Page.MORE);
    }

    /** Opens the news about an update by itself, once. */
    private void offer() {
        if (starting != null || offered || newer == null || busy || popup != null || page != Page.HOME || isDestroyed()) return;
        offered = true;
        sounds.play(Sounds.Sound.NEWS);
        popupAt = SystemClock.uptimeMillis();
        say("", false);
        showPopup(true);
    }
    /** A card in front of everything, almost as large as the screen: what is new, and the button to get it. Called again, it shows the state of now. */
    private void showPopup(boolean byItself) {
        offered = true;
        boolean fresh = popup == null;
        if (!fresh) root.removeView(popup);
        popup = new FrameLayout(this);
        popup.setBackgroundColor(0xB3060A24);
        popup.setClickable(true);  // nothing behind it can be touched
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        card.setPadding(dp(18), dp(18), dp(24), dp(18));
        card.setClipChildren(false);
        card.setBackground(new Look.Cut(dp(26), dp(2), 0xFF1B2768, 0xFF1B2768, 0));
        if (popupStone == null) { popupStone = new StoneView(this); popupStone.set("update", 1, Gem.AMBER); }
        else if (popupStone.getParent() != null) ((ViewGroup) popupStone.getParent()).removeView(popupStone);
        popupStone.cutTo(busy ? 0 : 1);
        card.addView(popupStone, wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.32f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.3f));

        // The page's own helpers fill this column. What belongs to the page behind it is put back afterwards.
        LinearLayout behind = column;
        View behindFirst = first;
        TextView behindOutput = output;
        ScrollView behindScroll = outputScroll;
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_VERTICAL);
        column.setClipChildren(false);
        first = null;
        popupProgress = null;
        title(newer.version + " is out");
        if (busy) {
            popupProgress = line("Downloading", Look.HAZE);
            popupProgress.setTextSize(20);
            row("Cancel", (Runnable) this::cancel);
        } else {
            line(!notice.isEmpty() ? notice : "You have " + version() + ". Your games and saves stay where they are.", noticeIsBad ? Look.GARNET : Look.HAZE);
            textPanel(newer.news);
            output.setTypeface(Look.font(this, 400));
            output.setTextSize(15);
            LinearLayout words = column, buttons = new LinearLayout(this);
            buttons.setClipChildren(false);
            if (wide) column = buttons;
            if (getPackageManager().canRequestPackageInstalls()) gold("Update now", this::update);
            else gold("Allow updates first", () -> {
                say("Turn on the switch for RocsU Native, then come back with B.", false);
                startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName())));
            });
            row("Not now", (Runnable) this::closePopup);
            column = words;
            if (wide) {  // next to each other, so there is more room for the news
                LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, dp(62), 1.5f), other = new LinearLayout.LayoutParams(0, dp(62), 1);
                other.leftMargin = dp(12);
                View no = ((ViewGroup) buttons.getChildAt(1)).getChildAt(0);
                no.setLayoutParams(new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 1));
                buttons.getChildAt(0).setLayoutParams(half);
                buttons.getChildAt(1).setLayoutParams(other);
                LinearLayout.LayoutParams under = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
                under.topMargin = dp(16);
                column.addView(buttons, under);
            }
        }
        popupFirst = first;
        LinearLayout.LayoutParams at = wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.68f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.7f);
        at.leftMargin = wide ? dp(14) : 0;
        card.addView(column, at);
        column = behind;
        first = behindFirst;
        output = behindOutput;
        outputScroll = behindScroll;

        FrameLayout.LayoutParams most = new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT);
        most.setMargins(dp(26), dp(20), dp(26), dp(20));
        popup.addView(card, most);
        popup.setOnApplyWindowInsetsListener((v, insets) -> {
            android.graphics.Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return WindowInsets.CONSUMED;
        });
        root.addView(popup);
        popup.requestApplyInsets();
        pages.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        if (byButtons || byItself) popupFirst.requestFocusFromTouch(); else popupFirst.requestFocus();
        motion.front(popupStone);
        if (!fresh || !Motion.allowed()) return;
        popup.setAlpha(0);
        popup.animate().alpha(1).setDuration(200).start();
        card.setScaleX(0.9f);
        card.setScaleY(0.9f);
        card.setTranslationY(dp(40));
        card.animate().scaleX(1).scaleY(1).translationY(0).setDuration(420).setInterpolator(new DecelerateInterpolator(2.4f)).start();
    }
    private void closePopup() {
        FrameLayout old = popup;
        if (old == null) return;
        popup = null;
        popupStone = null;
        popupProgress = null;
        motion.front(null);
        say("", false);
        deaf(old);
        old.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        if (Motion.allowed()) old.animate().alpha(0).setDuration(150).withEndAction(() -> root.removeView(old)).start(); else root.removeView(old);
        pages.setDescendantFocusability(ViewGroup.FOCUS_BEFORE_DESCENDANTS);
        if (onShelf) home.focus();
        else if (first != null || column != null) show(page);
    }

    /** Downloads, checks, and hands the file to Android, which asks the user. Android refuses an app with another signature. */
    private void update() {
        Updater.Release r = newer;
        File file = new File(getCacheDir(), "update.apk");
        begin("Updating to " + r.version);
        updater = new Updater();
        boolean[] done = {false}, stopped = {false};
        work(false, Page.UPDATE, () -> {
            try {
                updater.download(r, file, percent -> runOnUiThread(() -> {
                    if (!busy) return;
                    if (popupStone != null) popupStone.cutTo(percent / 100f);
                    sounds.grow(percent / 100f);
                    motion.wake();
                    if (popupProgress != null) popupProgress.setText(percent < 100 ? percent + "% of " + (r.size + 999_999) / 1_000_000 + " MB" : "Checking");
                }));
                PackageInfo in = getPackageManager().getPackageArchiveInfo(file.getPath(), 0);
                if (in == null || !getPackageName().equals(in.packageName) || in.getLongVersionCode() <= versionCode()) throw new IOException("this is not a newer RocsU Native");
                install(file);
                done[0] = true;
            } catch (Updater.Cancelled e) { stopped[0] = true;
            } catch (IOException e) { throw new GameFolder.Refused("The update did not work: " + e.getMessage() + ".");
            } finally { file.delete(); }
        }, () -> {
            updater = null;
            if (stopped[0]) say("Update cancelled.", false);
            else if (done[0]) sounds.play(Sounds.Sound.COLOR);
            if (done[0]) say("Android asks you now. The app closes when the update is in: open it again.", false);
            show(Page.UPDATE);
        });
    }
    private static final String INSTALLING = "dev.rocsu.app.INSTALLING";
    private void install(File file) throws IOException {
        PackageInstaller all = getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams how = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        how.setAppPackageName(getPackageName());
        how.setSize(file.length());
        int id = all.createSession(how);
        try (PackageInstaller.Session s = all.openSession(id)) {
            try (OutputStream out = s.openWrite("app", 0, file.length())) { Files.copy(file.toPath(), out); s.fsync(out); }
            Intent back = new Intent(INSTALLING).setPackage(getPackageName());
            s.commit(PendingIntent.getBroadcast(this, id, back, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE).getIntentSender());
        } catch (IOException | RuntimeException e) {
            all.abandonSession(id);
            throw e;
        }
    }
    private final BroadcastReceiver installing = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) {
            int state = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (state == PackageInstaller.STATUS_PENDING_USER_ACTION) { startActivity(i.getParcelableExtra(Intent.EXTRA_INTENT, Intent.class)); return; }
            if (state == PackageInstaller.STATUS_SUCCESS) return;  // Android closes this version now
            String why = state == PackageInstaller.STATUS_FAILURE_ABORTED ? "The update was not installed." : state == PackageInstaller.STATUS_FAILURE_CONFLICT ? "Android refused the update: its signature is different."
                    : state == PackageInstaller.STATUS_FAILURE_STORAGE ? "There is not enough free storage for the update." : "Android refused the update: " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
            note(why);
            say(why, state != PackageInstaller.STATUS_FAILURE_ABORTED);
            if (!busy && popup != null) show(Page.UPDATE);
        }
    };

    // --- 1. pick -----------------------------------------------------------------------------------

    private void pickFolder() {
        wantsDriver = false;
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
        motion.start();
        sounds.start();
        if (popup != null && !busy) show(Page.UPDATE);
        if (page == Page.ALLOW && Environment.isExternalStorageManager()) { if (folders().isEmpty()) pickFolder(); else { rescan(() -> show(Page.HOME)); return; } }
        if (!busy) rescan(null);
        if (looksForUpdates() && (asked == 0 || SystemClock.elapsedRealtime() - asked > 3_600_000)) lookForUpdate(false);
    }

    @Override protected void onPause() { motion.stop(); sounds.stop(); super.onPause(); }

    private void browsePage() {
        title(browsing == null ? wantsDriver ? "Where is the driver?" : "Where is your game?" : isStorage(browsing) ? storageName(browsing) : browsing.getName());
        List<File> folders = new ArrayList<>();
        if (browsing == null) for (StorageVolume v : getSystemService(StorageManager.class).getStorageVolumes()) { if (v.getDirectory() != null) folders.add(v.getDirectory()); }
        else {
            File[] all = browsing.listFiles(f -> !f.getName().startsWith(".") && (f.isDirectory() || (wantsDriver ? isZip(f) : GameFolder.isArchive(f) || GameFolder.isDiscImage(f))));
            if (all != null) folders.addAll(Arrays.asList(all));
            folders.sort((x, y) -> x.getName().compareToIgnoreCase(y.getName()));
        }
        String[] here = browsing == null ? null : browsing.list();
        if (!notice.isEmpty()) line(notice, noticeIsBad ? Look.GARNET : Look.HAZE);
        else if (browsing != null && folders.isEmpty()) line(here == null ? "Cannot read this folder." : wantsDriver ? "No .zip file in here." : GameFolder.whyNot(here), Look.GARNET);
        else line(wantsDriver ? "Pick the driver's .zip file. Do not unpack it." : "Wii U games are gold.", Look.HAZE);

        LinearLayout list = list();
        for (File f : folders) {
            if (wantsDriver && f.isFile()) { entry(list, f.getName(), () -> addDriver(f)).setTextColor(Look.GOLD); continue; }
            boolean archive = f.isFile() && GameFolder.isArchive(f), image = f.isFile() && !archive, isGame = archive || browsing != null && !image && !wantsDriver && GameFolder.looksLikeOne(f);
            Button b = entry(list, browsing == null ? storageName(f) : archive ? Library.withoutEnding(f) : image ? f.getName() + "  (encrypted)" : isGame ? GameFolder.title(f, f.getName()) : f.getName(), () -> {
                if (isGame) add(f);
                else if (image) { say(GameFolder.ENCRYPTED, true); cameFrom = f.getName(); show(Page.BROWSE); say("", false); }
                else { browsing = f; cameFrom = ""; show(Page.BROWSE); }
            });
            if (isGame) b.setTextColor(Look.GOLD);
            if (image) b.setTextColor(Look.HAZE);
            if (f.getName().equals(cameFrom)) first = b;
        }
        if (browsing == null) row("Back", (Runnable) this::endBrowsing);
        else row("Up one folder", (Runnable) this::up, "Close", (Runnable) this::endBrowsing);
    }
    private void endBrowsing() { boolean d = wantsDriver; wantsDriver = false; show(d ? Page.DRIVERS : Page.HOME); }
    private static boolean isZip(File f) { return f.getName().toLowerCase(Locale.ROOT).endsWith(".zip"); }
    private void up() {
        cameFrom = browsing.getName();
        browsing = isStorage(browsing) ? null : browsing.getParentFile();
        show(Page.BROWSE);
    }
    private boolean isStorage(File f) { StorageVolume v = getSystemService(StorageManager.class).getStorageVolume(f); return v == null || f.equals(v.getDirectory()); }
    private String storageName(File f) { StorageVolume v = getSystemService(StorageManager.class).getStorageVolume(f); return v == null ? f.getName() : v.isPrimary() ? "This device" : v.getDescription(this); }

    /** Puts this game on the shelf, and all games next to it. */
    private void add(File picked) {
        addFolder(picked.getParentFile());
        getPreferences(MODE_PRIVATE).edit().putString("path", picked.getPath()).apply();
        browsing = picked.getParentFile();
        cameFrom = picked.getName();
        say("", false);
        rescan(() -> show(Page.HOME));
    }

    // --- 2. build, 3. run --------------------------------------------------------------------------

    private void build() {
        begin("Building " + game.title, game.title);
        sounds.play(Sounds.Sound.START);
        built = entry.built = false;
        building = true;
        entry.gem = library.gem(entry.hash);  // the cut parts already show it
        stone.set(fingerprint, 0, entry.gem);
        int[] code = {0};
        work(true, Page.OUTPUT, () -> {
            Files.deleteIfExists(saved.toPath());
            code[0] = tool.run(new Progress(), "build", game.program.getPath(), saved.getPath(), "progress");
            new File(saved.getPath() + ".part").delete();  // left behind by a cancel
        }, () -> {
            building = false;
            built = entry.built = code[0] == 0 && saved.exists();
            home.refresh();
            tellFrontends();
            if (built) note("Build finished");
            else if (!noticeIsBad) { say(ended("Build", code[0]), code[0] != Tool.CANCELLED); note(notice); }
            if (built || code[0] == Tool.CANCELLED) show(Page.GAME);
            else { outputTitle = notice; show(Page.OUTPUT); }
            if (built) { motion.celebrate(); sounds.play(Sounds.Sound.COLOR); }
            else if (code[0] != Tool.CANCELLED) sounds.play(Sounds.Sound.WRONG);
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
                    sounds.grow(percent / 100f);
                    motion.wake();
                    if (progressText != null) progressText.setText(percent < 100 ? percent + "% translated" : "Saving the build");
                    tellLower();
                });
            }
        }
    }

    private void play() {
        sounds.play(Sounds.Sound.PLAY);
        if (entry.report.contains("It draws")) {  // it draws
            File saves = new File(getFilesDir(), "saves/" + game.id(entry.hash));
            saves.mkdirs();
            begin("Running " + game.title, game.title);
            onScreen("play", game.program.getPath(), saved.getPath(), "files=" + entry.source.getPath(), "save=" + saves.getPath(), "graphics=vulkan", "first", drawsAsGame() ? "skip" : "messages");
            return;
        }
        begin("Running " + game.title, game.title);
        motion.calm(true);
        int[] code = {0};
        work(true, Page.OUTPUT, () -> {
            File saves = new File(getFilesDir(), "saves/" + game.id(entry.hash));
            saves.mkdirs();
            List<String> how = new ArrayList<>(List.of("play", game.program.getPath(), saved.getPath(), "files=" + entry.source.getPath(), "save=" + saves.getPath()));
            if (isOurs(game.program)) how.add("messages");  // a real game's messages can hold game text: only their number is shown
            code[0] = tool.run(this::addLater, how.toArray(new String[0]));
        }, () -> {
            motion.calm(false);
            outputTitle = noticeIsBad ? notice : code[0] == 0 ? "The program finished" : ended("Run", code[0]);
            say("", false);
            note(outputTitle);
            show(Page.OUTPUT);
        });
    }

    /** Starts a game that cannot be played yet, 10 times, until its first call for graphics. The log says how far it came. */
    private void tryStart() {
        final int starts = 10;
        begin("Trying to start " + game.title, game.title);
        motion.calm(true);
        int[] reached = {0}, code = {0};
        work(true, Page.OUTPUT, () -> {
            File saves = new File(getFilesDir(), "saves/" + game.id(entry.hash));
            saves.mkdirs();
            for (int n = 1; n <= starts; n++) {
                addLater("Start " + n + " of " + starts + "\n");
                List<String> how = new ArrayList<>(List.of("play", game.program.getPath(), saved.getPath(), "files=" + entry.source.getPath(), "save=" + saves.getPath(), "until=gx2.GX2Init"));
                if (n == 1) how.add("list");  // which system functions it called: once is enough
                code[0] = tool.run(this::addLater, how.toArray(new String[0]));
                if (code[0] != 0) return;  // the next one would most likely stop at the same place
                reached[0]++;
            }
        }, () -> {
            motion.calm(false);
            outputTitle = noticeIsBad ? notice : code[0] == Tool.CANCELLED ? "Start cancelled" : reached[0] == starts ? "It reached the graphics, " + starts + " times out of " + starts : code[0] > 128 ? ended("Start " + (reached[0] + 1), code[0]) : "It stopped before the graphics";
            say("", false);
            note(outputTitle);
            show(Page.OUTPUT);
        });
    }

    /** A real game that draws. What RocsU cannot draw yet is then left out and listed, instead of ending the game. */
    private boolean drawsAsGame() {
        try { return entry.report.contains("It draws") && !isOurs(game.program); } catch (IOException e) { return true; }
    }
    /** One of our own test programs? */
    private boolean isOurs(File program) throws IOException {
        for (String f : new String[] {"hello.rpx", "cancel.rpx", "triangle.rpx", "cube.rpx", "textured.rpx", "states.rpx", "sound.rpx", "mix.rpx"})
            try (InputStream in = getAssets().open("tests/" + f)) { if (Arrays.equals(in.readAllBytes(), Files.readAllBytes(program.toPath()))) return true; }
        return false;
    }

    private static String ended(String what, int code) {
        if (code == Tool.CANCELLED) return what + " cancelled";
        return what + " failed: " + (code > 128 ? "crashed, signal " + (code - 128) : "error code " + code);
    }

    // --- 4. log ------------------------------------------------------------------------------------

    private void saveLog() {
        File[] saved = {null};
        say("", false);
        work(false, Page.LOG, () -> saved[0] = writeLog(), () -> {
            if (!noticeIsBad) { say("Saved: Documents/RocsU Logs/" + saved[0].getName(), false); sounds.play(Sounds.Sound.SAVED); }
            show(Page.LOG);
            say("", false);
        });
    }
    static File logFolder() { return new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS), "RocsU Logs"); }
    private String logGame() { return game != null ? game.title : log.only(); }
    private String logText() { return log.text(game != null ? game.title : null); }
    private File writeLog() throws IOException { return Logs.save(logFolder(), logGame(), logText(), opened); }

    private void shareLog() {
        try { shareLog(this, writeLog(), this::shareText); } catch (IOException e) { shareText(); }  // no access to files yet
    }
    /** As a file: a log is too long for a message, and then its end is cut off. */
    static void shareLog(Activity from, File f, Runnable otherwise) {
        android.media.MediaScannerConnection.scanFile(from, new String[] {f.getPath()}, new String[] {"text/plain"}, (path, uri) -> from.runOnUiThread(() -> {
            if (from.isDestroyed()) return;
            if (uri == null) { otherwise.run(); return; }
            Intent i = new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            i.setClipData(android.content.ClipData.newRawUri("", uri));
            from.startActivity(Intent.createChooser(i, "Share the log"));
        }));
    }
    private void shareText() {
        String s = logText();
        if (s.length() > 100_000) s = "(the start is left out; save the log for all of it)\n" + s.substring(s.length() - 100_000);  // Android's limit
        startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, s), "Share the log"));
    }

    // --- test programs and device tests -------------------------------------------------------------

    private void copySamples() {
        begin("Copying our test programs");
        String[] made = {"", "", ""};
        work(false, Page.OUTPUT, () -> {
            made[0] = sample("RocsU Test Program", "hello.rpx");
            made[1] = sample("RocsU Cancel Test", "cancel.rpx");
            made[2] = sample("RocsU Triangle", "triangle.rpx");
        }, () -> {
            if (!noticeIsBad) {
                note("Saved in Documents: " + made[0] + ", " + made[1] + ", " + made[2]);
                File documents = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS);
                addFolder(documents);
                getPreferences(MODE_PRIVATE).edit().putString("path", new File(documents, made[0]).getPath()).apply();
                game = null;
                if (Environment.isExternalStorageManager()) { rescan(() -> show(Page.HOME)); return; }
                show(Page.ALLOW);  // without it we cannot read them back
                return;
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
                byte[] want = in.readAllBytes();
                if (Files.isReadable(to) && Arrays.equals(Files.readAllBytes(to), want)) return folder;
                Files.createDirectories(to.getParent());
                Files.write(to, want);
                return folder;
            } catch (IOException e) {
                if (n == 20) throw e;
            }
        }
    }

    private void remember(String test, boolean passed) { getPreferences(MODE_PRIVATE).edit().putString(test, (passed ? "Passed with " : "Failed with ") + version()).apply(); }
    private void testDevice() {
        begin("Testing this device");
        game = null;
        add("Can it run code we generate? " + codeTest() + "\n");
        boolean[] ok = {false};
        work(false, Page.OUTPUT, () -> {
            File files = new File(getFilesDir(), "tests"), work = new File(getCacheDir(), "tests");
            work.mkdirs();
            for (String name : getAssets().list("tests")) unpack(name, files);
            ok[0] = new DeviceTests(new File(getApplicationInfo().nativeLibraryDir), files, work, line -> addLater(line + "\n")).runAll();
        }, () -> { outputTitle = ok[0] ? "This device passed all tests" : "Some tests failed"; sounds.play(ok[0] ? Sounds.Sound.DONE : Sounds.Sound.WRONG); remember("deviceTest", ok[0]); say("", false); show(Page.OUTPUT); });
    }

    private void unpack(String name, File to) throws IOException {
        to.mkdirs();
        try (InputStream in = getAssets().open("tests/" + name)) { Files.copy(in, new File(to, name).toPath(), StandardCopyOption.REPLACE_EXISTING); }
    }

    /** Our program with textures, on the screen. Its last picture must be exactly the one we calculated on Linux. */
    private void testGraphics() {
        begin("Testing the graphics");
        game = null;
        File files = new File(getFilesDir(), "tests"), program = new File(files, "textured.rpx"), build = new File(files, "textured.rocsu");
        int[] code = {0};
        work(false, Page.OUTPUT, () -> {
            unpack("textured.rpx", files);
            unpack("textured.ppm", files);
            code[0] = newTool().run(this::addLater, "build", program.getPath(), build.getPath());
        }, () -> {
            if (noticeIsBad || code[0] != 0) { outputTitle = noticeIsBad ? notice : ended("Build", code[0]); show(Page.OUTPUT); return; }
            onScreen("play", program.getPath(), build.getPath(), "messages", "graphics=vulkan", "compare=150:" + new File(files, "textured.ppm").getPath());
        });
    }

    private File screenText() { return new File(getCacheDir(), "screen.txt"); }
    /** Opens the screen that programs draw on. Its result comes back in onActivityResult. */
    private void onScreen(String... words) {
        screenText().delete();
        List<String> all = new ArrayList<>(Arrays.asList(words));
        if (allCores()) all.add("at-once");
        driverFailed(null);  // the last time, if this app was closed too
        Drivers.Driver driver = driver();
        if (driver != null) try { drivers().tryNow(driver); all.add("driver=" + driver.library.getPath()); note("With the graphics driver " + driver.title); } catch (IOException e) { note("The graphics driver cannot be used: " + e.getMessage()); }
        note(allCores() ? "All three cores at once" : "The cores take turns");
        String[] command = all.toArray(new String[0]);
        getPreferences(MODE_PRIVATE).edit().putLong("screenSince", System.currentTimeMillis()).apply();
        Intent i = new Intent(this, GameActivity.class).putExtra(GameActivity.COMMAND, command).putExtra(GameActivity.TEXT, screenText().getPath());
        File before = new File(getCacheDir(), "before.txt"), cover = new File(getCacheDir(), "cover.png");
        cover.delete();
        try {
            Files.write(before.toPath(), logText().getBytes("UTF-8"));  // so that the log can be shared from inside the game
            if (game != null && entry != null && entry.cover != null) try (java.io.OutputStream out = Files.newOutputStream(cover.toPath())) { entry.cover.compress(android.graphics.Bitmap.CompressFormat.PNG, 100, out); }
        } catch (IOException e) { note("The menu in the game will lack something: " + e.getMessage()); }
        if (game != null) i.putExtra(GameActivity.TITLE, game.title).putExtra(GameActivity.OPENED, opened);
        startActivityForResult(i.putExtra(GameActivity.LOG, before.getPath()).putExtra(GameActivity.COVER, cover.getPath()), SCREEN);
    }
    private static final int SCREEN = 7;
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != SCREEN) return;
        String text = "";
        try { if (screenText().exists()) text = new String(Files.readAllBytes(screenText().toPath()), "UTF-8"); } catch (IOException e) { note("Failed: " + e); }
        add(text.length() > 100_000 ? text.substring(0, 60_000) + "\n(too much text: a part is left out here)\n" + text.substring(text.length() - 40_000) : text);  // the end says how far it came
        int code = result - GameActivity.ENDED;
        boolean test = game == null;
        outputTitle = result == GameActivity.LEFT ? "You stopped it" : result == RESULT_CANCELED ? (test ? "The graphics test crashed" : "The program crashed")
                : code != 0 ? (test ? "The graphics test failed" : ended("Run", code)) : test ? "The graphics test passed" : "The program finished";
        if (test && result != GameActivity.LEFT) remember("graphicsTest", result == GameActivity.ENDED);
        if (test && result != GameActivity.LEFT) add((result == GameActivity.ENDED ? "PASSED" : "FAILED") + ": the picture on this screen\n");
        say("", false);
        note(outputTitle);
        if (result == GameActivity.ENDED) Drivers.trying(getFilesDir()).delete();  // it ran to its end
        Drivers.Driver used = driver();
        driverFailed(text);
        show(Page.OUTPUT);
        if (forFrontend && result >= RESULT_FIRST_USER && (result == GameActivity.LEFT || result == GameActivity.ENDED)) moveTaskToBack(true);  // the frontend is behind us
        forFrontend = false;
        if (result == RESULT_CANCELED) whyCrashed(getPreferences(MODE_PRIVATE).getLong("screenSince", 0), text, used);
    }
    /** Android needs a moment to write down what happened. */
    private void whyCrashed(long since, String said, Drivers.Driver driver) {
        new Thread(() -> {
            String s = "";
            for (int k = 0; k < 60 && (s.isEmpty() || s.contains("kept no more")); k++) { android.os.SystemClock.sleep(250); s = Crash.since(this, since); }
            String all = s.isEmpty() ? "Android does not say why it ended\n" : s;
            runOnUiThread(() -> {
                add(all);
                if (driver != null && Drivers.inside(said + all, driver.library.getName())) add("The crash happened inside the graphics driver that you added (" + driver.title + "). Please try the game once with the device's own driver: Settings, Graphics driver.\n");
                try { add("This log is saved: Documents/RocsU Logs/" + writeLog().getName() + "\n"); } catch (IOException e) { /* no access to files yet: it can still be shared */ }
            });
        }).start();
    }
    /** Goes back to the device's own graphics driver if the chosen one did not show pictures. `text`: what the program said, or null if that is gone. */
    private void driverFailed(String text) {
        boolean unused = text != null && (text.contains("NOTE: your graphics driver ") || text.contains("NOTE: Android could not load your graphics driver"));
        String tried = drivers().failed();
        Drivers.Driver d = driver();
        if (d == null || !unused && !tried.equals(d.id())) return;
        choose(null);
        note("The graphics driver " + d.title + (unused ? " cannot be used here" : " did not show pictures") + ". The next start uses the device's own.");
        Toast.makeText(this, d.title + (unused ? " cannot be used here." : " did not show pictures.") + " RocsU uses the device's own graphics driver again.", Toast.LENGTH_LONG).show();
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

    private int versionCode() {
        try {
            return (int) getPackageManager().getPackageInfo(getPackageName(), 0).getLongVersionCode();
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return 0;
        }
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
        return "RocsU Native " + version() + "\nMade by Lollipopps-Dev\n" + opened + "\n"
                + "\nDevice: " + Build.MANUFACTURER + " " + Build.MODEL
                + "\nChip: " + Build.SOC_MODEL
                + "\nAndroid: " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")"
                + "\nMemory: " + memory.totalMem / (1024 * 1024) + " MB\n"
                + nativeFacts();
    }
}
