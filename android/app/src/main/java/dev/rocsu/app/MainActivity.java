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
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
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
    private enum Page { HOME, GAME, FOLDERS, ALLOW, BROWSE, OUTPUT, LOG, MORE }

    // The screen
    private Page page = Page.HOME;
    private FrameLayout stage;    // holds the page, and for a moment also the page that leaves
    private LinearLayout column;  // the page
    private StoneView stone;
    private LinearLayout shelfPage, shelfButtons;  // the home page, once there are games. It stays, so the row of covers does too
    private ShelfView shelf;
    private TextView shelfTitle, shelfState, shelfCount;
    private Button shelfGold;
    private boolean onShelf;
    private Motion motion;
    private String shownPlace = "";
    private int shownDepth;
    private TextView output, progressText;
    private ScrollView outputScroll;
    private String notice = "";  // one line under the title of the home page
    private boolean noticeIsBad;
    private String outputTitle = "";
    private Button first;

    // The state
    private final StringBuilder log = new StringBuilder(), shownOutput = new StringBuilder();  // only touched on the main thread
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

    // --- frame ---------------------------------------------------------------------------------------

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().setStatusBarColor(0);
        getWindow().setNavigationBarColor(0);
        getWindow().setNavigationBarContrastEnforced(false);
        FrameLayout root = new FrameLayout(this);
        BackdropView backdrop = new BackdropView(this);
        root.addView(backdrop);
        wide = getResources().getConfiguration().screenWidthDp >= 600;
        LinearLayout frame = new LinearLayout(this);
        frame.setOrientation(wide ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        stone = new StoneView(this);
        motion = new Motion(backdrop, stone);
        frame.setClipChildren(false);
        frame.addView(stone, wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.42f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.32f));
        stage = new FrameLayout(this);
        stage.setClipChildren(false);
        frame.addView(stage, wide ? new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 0.58f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 0.68f));
        FrameLayout pages = new FrameLayout(this);
        pages.setClipChildren(false);
        shelfPage(pages);
        stone.addOnLayoutChangeListener((v, l, t, w, b, ol, ot, ow, ob) -> { if (w - l != ow - ol || b - t != ob - ot) moveStone(false); });
        pages.setOnApplyWindowInsetsListener((v, insets) -> {  // keep clear of system bars and camera holes
            android.graphics.Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return WindowInsets.CONSUMED;
        });
        pages.addView(frame, 0);
        root.addView(pages);
        setContentView(root);
        fastestRefresh();

        log.append(facts());
        SharedPreferences notes = getPreferences(MODE_PRIVATE);
        library = new Library(getFilesDir(), getSharedPreferences("library", MODE_PRIVATE));
        String last = notes.getString("path", null);
        if (last != null && !notes.contains("folders") && new File(last).getParent() != null) addFolder(new File(last).getParentFile());  // from 0.0.2-e or older
        show(Page.HOME);
    }

    // --- the shelf -----------------------------------------------------------------------------------

    private void shelfPage(FrameLayout pages) {
        shelfPage = new LinearLayout(this);
        shelfPage.setOrientation(LinearLayout.VERTICAL);
        shelfPage.setClipChildren(false);
        shelfPage.setGravity(Gravity.CENTER_HORIZONTAL);
        shelfPage.setPadding(0, dp(14), 0, dp(14));
        LinearLayout top = new LinearLayout(this);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.setPadding(dp(96), 0, dp(28), 0);  // the stone is in the free part
        top.addView(Look.text(this, "RocsU Native", 22, 800, Look.QUARTZ), new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        top.addView(shelfCount = Look.text(this, "", 15, 500, Look.HAZE));
        shelfPage.addView(top, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, dp(56)));
        shelf = new ShelfView(this, new ShelfView.Listener() {
            @Override public void chosen(int k) { getPreferences(MODE_PRIVATE).edit().putString("path", games.get(k).source.getPath()).apply(); shelfWords(true); motion.wake(); }
            @Override public void open(int k) { MainActivity.this.open(games.get(k)); }
        });
        shelfPage.addView(shelf, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1));
        shelfTitle = Look.text(this, "", 28, 800, Look.QUARTZ);
        shelfTitle.setSingleLine(true);
        shelfTitle.setEllipsize(TextUtils.TruncateAt.END);
        shelfTitle.setPadding(dp(28), 0, dp(28), 0);
        shelfPage.addView(shelfTitle, new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
        shelfState = Look.text(this, "", 16, 500, Look.HAZE);
        shelfState.setGravity(Gravity.CENTER);
        shelfState.setMaxLines(3);
        shelfState.setPadding(dp(28), dp(2), dp(28), 0);
        shelfPage.addView(shelfState, new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
        shelfButtons = new LinearLayout(this);
        shelfButtons.setClipChildren(false);
        shelfButtons.setGravity(Gravity.CENTER);
        shelfButtons.setPadding(dp(16), 0, dp(16), 0);
        shelfGold = Look.button(this, "", true, () -> {
            Library.Entry e = games.get(shelf.chosen());
            open(e);
            if (page == Page.GAME && game != null) { if (built) play(); else build(); }
        });
        shelfGold.setId(View.generateViewId());
        shelf.setNextFocusDownId(shelfGold.getId());  // not the button that happens to be nearest
        Button add = Look.button(this, "Add games", false, this::pickFolder), more = Look.button(this, "More", false, () -> show(Page.MORE));
        for (Button b : new Button[] {shelfGold, add, more}) {
            b.setMinWidth(dp(b == shelfGold ? 150 : 90));
            b.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.WRAP_CONTENT, dp(52));
            at.leftMargin = at.rightMargin = dp(6);
            shelfButtons.addView(b, at);
        }
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(12);
        shelfPage.addView(shelfButtons, at);
        shelfPage.setVisibility(View.INVISIBLE);
        pages.addView(shelfPage);
    }

    /** The words under the covers. */
    private void shelfWords(boolean moved) {
        if (games.isEmpty()) return;
        Library.Entry e = games.get(shelf.chosen());
        shelfTitle.setText(e.title);
        shelfCount.setText(games.size() == 1 ? "1 game" : (shelf.chosen() + 1) + " of " + games.size() + " games");
        shelfState.setText(!notice.isEmpty() ? notice : !e.problem.isEmpty() ? e.problem : !e.loaded ? "Reading this game" : e.built ? "Built and ready to run" : "Not built yet");
        shelfState.setTextColor(!notice.isEmpty() ? noticeIsBad ? Look.GARNET : Look.HAZE : !e.problem.isEmpty() ? Look.GARNET : e.built ? Look.TURQUOISE : Look.HAZE);
        shelfGold.setText(e.built ? "Run" : "Build");
        boolean usable = e.loaded && e.problem.isEmpty();
        if (!usable && shelfGold.isFocused()) shelf.requestFocus();
        shelfGold.setVisibility(usable ? View.VISIBLE : View.GONE);
        if (onShelf) stone.set(e.hash, e.built ? 1 : 0);
        if (moved && Motion.allowed())
            for (View v : new View[] {shelfTitle, shelfState}) { v.setAlpha(0); v.animate().alpha(1).setDuration(260).start(); }
    }

    /** The shelf comes and goes; the stone travels between the app's name and its place on the other pages. */
    private void showShelf(boolean on) {
        if (on == onShelf && shelfPage.getVisibility() == (on ? View.VISIBLE : View.INVISIBLE)) return;
        onShelf = on;
        moveStone(true);
        shelfPage.animate().cancel();
        shelfPage.setDescendantFocusability(on ? ViewGroup.FOCUS_AFTER_DESCENDANTS : ViewGroup.FOCUS_BLOCK_DESCENDANTS);
        if (on) shelfPage.setVisibility(View.VISIBLE);
        if (!Motion.allowed()) { shelfPage.setAlpha(1); if (!on) shelfPage.setVisibility(View.INVISIBLE); return; }
        if (on) { shelfPage.setAlpha(0); shelfPage.setScaleX(1.06f); shelfPage.setScaleY(1.06f); }
        shelfPage.animate().alpha(on ? 1 : 0).scaleX(on ? 1 : 1.08f).scaleY(on ? 1 : 1.08f).setDuration(on ? 300 : 170).setInterpolator(new DecelerateInterpolator(1.6f))
                .withEndAction(() -> { if (!onShelf) shelfPage.setVisibility(View.INVISIBLE); }).start();
    }
    private void moveStone(boolean glide) {
        int w = stone.getWidth(), h = stone.getHeight();
        if (w == 0 || h == 0) return;
        float size = onShelf ? dp(84) / (float) Math.min(w, h) : 1, x = onShelf ? dp(56) - stone.getLeft() - w / 2f : 0, y = onShelf ? dp(42) - stone.getTop() - h / 2f : 0;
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
        shelf.set(games, k);
        shelfWords(false);
        if (page == Page.HOME && !busy && (first || games.isEmpty())) show(Page.HOME);
        List<Library.Entry> todo = new ArrayList<>(games);
        if (!todo.isEmpty()) todo.add(0, todo.get(k));  // the chosen one first
        new Thread(() -> {
            for (Library.Entry e : todo) {
                if (mine != scans) return;
                if (e.loaded) continue;
                library.load(e, newTool());
                runOnUiThread(() -> {
                    e.loaded = true;
                    if (mine != scans) return;
                    note(e.title + "\nFile: " + e.source.getName() + (e.problem.isEmpty() ? "\nProgram: " + e.game.program.getName() + ", " + e.game.program.length() + " bytes\nSHA-256: " + e.hash + "\n" + (e.built ? "Built" : "Not built") + (e.told.isEmpty() ? "" : "\n" + e.told.trim()) : "\n" + e.problem));
                    shelf.changed();
                    shelfWords(false);
                });
            }
            try { if (mine == scans) library.tidy(todo); } catch (Exception e) { /* only space, next time again */ }
        }).start();
        if (then != null) then.run();
    }

    private void open(Library.Entry e) {
        if (busy || !e.loaded) return;
        if (!e.problem.isEmpty()) { shelfWords(true); return; }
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
        page = p;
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
            shelfWords(false);
            shelf.requestFocus();
            motion.wake();
            return;
        }
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_VERTICAL);
        column.setClipChildren(false);
        column.setClipToPadding(false);
        column.setPadding(dp(16), dp(20), dp(28), dp(16));
        output = null;
        outputScroll = null;
        progressText = null;
        first = null;
        switch (p) {
            case HOME: welcome(); break;
            case GAME: gamePage(); break;
            case FOLDERS: foldersPage(); break;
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
            stage.setLayoutParams(panel ? new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1.3f) : new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        }
        stage.addView(column);
        showShelf(false);
        if (first != null) {
            first.setFocusedByDefault(true);
            first.requestFocus();
        }
        change(old);
        motion.wake();
    }

    /** Going deeper, pages come from the right; going back, from the left. The same page again just changes. */
    private void change(LinearLayout old) {
        String place = page + (page == Page.BROWSE ? String.valueOf(browsing) : page == Page.GAME ? fingerprint : "");
        int depth = page == Page.HOME ? 0 : page == Page.BROWSE ? 2 + (browsing == null ? 0 : browsing.getPath().length()) : page == Page.OUTPUT || page == Page.LOG || page == Page.FOLDERS ? 2 : 1;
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
        for (int k = 0; k < column.getChildCount(); k++) enter(column.getChildAt(k), side * dp(64), 40 + 32 * k);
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

    private void welcome() {
        stone.set("", 0);
        title("Add your Wii U games");
        line(notice.isEmpty() ? "Choose a game you dumped yourself: a .wua file, or a decrypted folder with code, content and meta inside. All games next to it are added too." : notice, noticeIsBad ? Look.GARNET : Look.HAZE);
        gold("Add games", this::pickFolder);
        row("Get our test programs", (Runnable) this::copySamples, "More", (Runnable) () -> show(Page.MORE));
        early();
    }
    private void early() {
        TextView early = line("Early test version: games cannot run yet, but our test programs can.", Look.HAZE);
        early.setTextSize(14);
        ((LinearLayout.LayoutParams) early.getLayoutParams()).topMargin = dp(16);
    }

    private void gamePage() {
        stone.set(fingerprint, built ? 1 : 0);
        title(game.title);
        line(!notice.isEmpty() ? notice : built ? "Built and ready to run." : "Not built yet. You only need to build it once.",
                noticeIsBad ? Look.GARNET : built ? Look.TURQUOISE : Look.HAZE);
        if (built) gold("Run", this::play); else gold("Build", this::build);
        if (built) row("Build again", (Runnable) this::build, "Log", (Runnable) () -> show(Page.LOG));
        else row("Log", (Runnable) () -> show(Page.LOG));
        row("All games", (Runnable) () -> show(Page.HOME));
        early();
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
        textPanel(log);
        toEnd();
        row("Save the log", (Runnable) this::saveLog, "Share", (Runnable) this::shareLog, "Back", (Runnable) this::back);
    }

    private void more() {
        title("RocsU Native " + version());
        line("Made by Lollipopps-Dev. Free and open source.", Look.HAZE);
        row("Game folders", (Runnable) () -> show(Page.FOLDERS), "Get our test programs", (Runnable) this::copySamples);
        row("Test this device", (Runnable) this::testDevice, "Log", (Runnable) () -> { game = null; show(Page.LOG); });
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

    private void cancel() { Tool t = tool; if (t != null) t.cancel(); }
    /** A and B work as "select" and "back", whatever this device makes of them. */
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getAction() == KeyEvent.ACTION_DOWN && (e.getFlags() & KeyEvent.FLAG_FALLBACK) == 0) {
            int k = e.getKeyCode();
            motion.press(k == KeyEvent.KEYCODE_BUTTON_A ? KeyEvent.KEYCODE_DPAD_CENTER : k == KeyEvent.KEYCODE_BUTTON_B ? KeyEvent.KEYCODE_BACK : k, e.getRepeatCount() > 0);
        }
        int key = e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A ? KeyEvent.KEYCODE_DPAD_CENTER : e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B ? KeyEvent.KEYCODE_BACK : 0;
        // Android would turn X, Y, the shoulder buttons and others into "select" or "back". Here they only move the stone.
        if (key == 0 && KeyEvent.isGamepadButton(e.getKeyCode())) return true;
        if (key == 0) return super.dispatchKeyEvent(e);
        return super.dispatchKeyEvent(new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(), key, e.getRepeatCount(), e.getMetaState(), e.getDeviceId(), e.getScanCode(), e.getFlags(), e.getSource()));
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) {  // the stone turns towards a finger
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            float x = e.getX() - stone.getX() - stone.getWidth() / 2f, y = e.getY() - stone.getY() - stone.getHeight() / 2f, far = Math.max(1, (float) Math.hypot(x, y));
            motion.push(x / far, y / far, 0.4f, 0, 1);
        }
        return super.dispatchTouchEvent(e);
    }
    @Override public void onBackPressed() {
        if (busy) cancel();
        else if (page == Page.BROWSE && browsing != null) up();
        else if (page != Page.HOME) back();
        else super.onBackPressed();
    }
    private void back() { say("", false); show((page == Page.OUTPUT || page == Page.LOG) && game != null ? Page.GAME : page == Page.FOLDERS || page == Page.LOG || page == Page.OUTPUT ? Page.MORE : Page.HOME); }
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
        motion.start();
        if (page == Page.ALLOW && Environment.isExternalStorageManager()) { if (folders().isEmpty()) pickFolder(); else { rescan(() -> show(Page.HOME)); return; } }
        if (!busy) rescan(null);
    }

    @Override protected void onPause() { motion.stop(); super.onPause(); }

    private void browsePage() {
        title(browsing == null ? "Where is your game?" : isStorage(browsing) ? storageName(browsing) : browsing.getName());
        List<File> folders = new ArrayList<>();
        if (browsing == null) for (StorageVolume v : getSystemService(StorageManager.class).getStorageVolumes()) { if (v.getDirectory() != null) folders.add(v.getDirectory()); }
        else {
            File[] all = browsing.listFiles(f -> !f.getName().startsWith(".") && (f.isDirectory() || GameFolder.isArchive(f) || GameFolder.isDiscImage(f)));
            if (all != null) folders.addAll(Arrays.asList(all));
            folders.sort((x, y) -> x.getName().compareToIgnoreCase(y.getName()));
        }
        String[] here = browsing == null ? null : browsing.list();
        if (!notice.isEmpty()) line(notice, noticeIsBad ? Look.GARNET : Look.HAZE);
        else if (browsing != null && folders.isEmpty()) line(here == null ? "Cannot read this folder." : GameFolder.whyNot(here), Look.GARNET);
        else line("Wii U games are gold.", Look.HAZE);

        LinearLayout list = list();
        for (File f : folders) {
            boolean archive = f.isFile() && GameFolder.isArchive(f), image = f.isFile() && !archive, isGame = archive || browsing != null && !image && GameFolder.looksLikeOne(f);
            Button b = entry(list, browsing == null ? storageName(f) : archive ? Library.withoutEnding(f) : image ? f.getName() + "  (encrypted)" : isGame ? GameFolder.title(f, f.getName()) : f.getName(), () -> {
                if (isGame) add(f);
                else if (image) { say(GameFolder.ENCRYPTED, true); cameFrom = f.getName(); show(Page.BROWSE); say("", false); }
                else { browsing = f; cameFrom = ""; show(Page.BROWSE); }
            });
            if (isGame) b.setTextColor(Look.GOLD);
            if (image) b.setTextColor(Look.HAZE);
            if (f.getName().equals(cameFrom)) first = b;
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
        begin("Building " + game.title);
        built = entry.built = false;
        building = true;
        stone.set(fingerprint, 0);
        int[] code = {0};
        work(true, Page.OUTPUT, () -> {
            Files.deleteIfExists(saved.toPath());
            code[0] = tool.run(new Progress(), "build", game.program.getPath(), saved.getPath(), "progress");
            new File(saved.getPath() + ".part").delete();  // left behind by a cancel
        }, () -> {
            building = false;
            built = entry.built = code[0] == 0 && saved.exists();
            shelf.changed();
            if (built) note("Build finished");
            else if (!noticeIsBad) { say(ended("Build", code[0]), code[0] != Tool.CANCELLED); note(notice); }
            if (built || code[0] == Tool.CANCELLED) show(Page.GAME);
            else { outputTitle = notice; show(Page.OUTPUT); }
            if (built) motion.celebrate();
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
                    motion.wake();
                    if (progressText != null) progressText.setText(percent < 100 ? percent + "% translated" : "Saving the build");
                });
            }
        }
    }

    private void play() {
        begin("Running " + game.title);
        motion.calm(true);
        int[] code = {0};
        work(true, Page.OUTPUT, () -> code[0] = tool.run(this::addLater, "play", game.program.getPath(), saved.getPath()), () -> {
            motion.calm(false);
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
                note("Saved in Documents: " + made[0] + ", " + made[1]);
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

    private void testDevice() {
        begin("Testing this device");
        game = null;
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
