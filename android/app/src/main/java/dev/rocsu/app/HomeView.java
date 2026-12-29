package dev.rocsu.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup.LayoutParams;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;

/**
 * The home page once there are games: the app's name, tabs with counts, a small bar of buttons, and the covers as a shelf or a grid.
 * The tabs, the change of view and the button bar follow the idea of Peanuts Native's home. The code is our own.
 */
class HomeView extends LinearLayout {
    interface Host {
        void open(Library.Entry e);
        void act(Library.Entry e);     // the gold button
        void chosen(Library.Entry e);  // may be null
        void addGames();
        void more();
    }
    private static final int ALL = 0, READY = 1, BUILD = 2, NOT_YET = 3;
    private static final String[] TABS = {"All", "Ready", "Build needed", "Cannot run yet"};

    private final Host host;
    private final SharedPreferences notes;
    private final boolean wide;
    private final ShelfView shelf;
    private final LinearLayout tabs, details;
    private final TextView[] tab = new TextView[TABS.length];
    private final TextView title, state, keys;
    private final Button gold;
    private final BarButton view;
    private List<Library.Entry> all = new ArrayList<>(), shown = new ArrayList<>();
    private int filter = ALL;
    private String notice = "";
    private boolean noticeIsBad;

    HomeView(Context c, SharedPreferences notes, boolean wide, Host host) {
        super(c);
        this.host = host;
        this.notes = notes;
        this.wide = wide;
        setOrientation(VERTICAL);
        setClipChildren(false);
        setPadding(0, dp(14), 0, dp(8));

        LinearLayout top = new LinearLayout(c);
        top.setClipChildren(false);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.setPadding(dp(96), 0, dp(24), 0);  // the stone is in the free part
        TextView name = Look.text(c, wide ? "RocsU Native" : "RocsU", 22, 800, Look.QUARTZ);
        name.setSingleLine(true);
        top.addView(name);
        tabs = new LinearLayout(c);
        tabs.setGravity(Gravity.CENTER);
        for (int k = 0; k < tab.length; k++) {
            final int which = k;
            TextView t = tab[k] = Look.text(c, TABS[k], wide ? 15 : 13, 500, Look.HAZE);
            t.setSingleLine(true);
            t.setGravity(Gravity.CENTER);
            t.setPadding(dp(wide ? 12 : 8), 0, dp(wide ? 12 : 8), 0);
            t.setFocusable(true);
            t.setDefaultFocusHighlightEnabled(false);
            t.setBackground(new Look.Cut(dp(8), dp(2), 0, 0x2EFFFFFF, Look.GOLD));
            t.setOnClickListener(v -> filter(which));
            tabs.addView(t, new LayoutParams(LayoutParams.WRAP_CONTENT, dp(38)));
        }
        if (wide) top.addView(tabs, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        else top.addView(new View(c), new LayoutParams(0, 1, 1));
        view = new BarButton(c, BarButton.Icon.GRID, "", this::toggle);
        for (BarButton b : new BarButton[] {view, new BarButton(c, BarButton.Icon.ADD, "Add games", host::addGames), new BarButton(c, BarButton.Icon.MORE, "More", host::more)}) {
            LayoutParams at = new LayoutParams(dp(50), dp(42));
            at.leftMargin = dp(6);
            top.addView(b, at);
        }
        addView(top, new LayoutParams(LayoutParams.MATCH_PARENT, dp(56)));
        if (!wide) addView(tabs, new LayoutParams(LayoutParams.MATCH_PARENT, dp(44)));

        FrameLayout body = new FrameLayout(c);
        body.setClipChildren(false);
        shelf = new ShelfView(c, new ShelfView.Listener() {
            @Override public void chosen(int k) { notes.edit().putString("path", shown.get(k).source.getPath()).apply(); words(true); }
            @Override public void open(int k) { host.open(shown.get(k)); }
        });
        body.addView(shelf);
        details = new LinearLayout(c);
        details.setOrientation(VERTICAL);
        details.setClipChildren(false);
        details.setClipToPadding(false);
        details.setGravity(Gravity.CENTER_HORIZONTAL);
        details.setPadding(dp(28), 0, dp(28), dp(8));
        title = Look.text(c, "", 28, 800, Look.QUARTZ);
        title.setSingleLine(true);
        title.setEllipsize(TextUtils.TruncateAt.END);
        details.addView(title, new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT));
        state = Look.text(c, "", 16, 500, Look.HAZE);
        state.setGravity(Gravity.CENTER);
        state.setMaxLines(3);
        LayoutParams under = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT);
        under.topMargin = dp(2);
        details.addView(state, under);
        gold = Look.button(c, "", true, () -> { if (chosen() != null) host.act(chosen()); });
        gold.setGravity(Gravity.CENTER);
        gold.setMinWidth(dp(190));
        LayoutParams last = new LayoutParams(LayoutParams.WRAP_CONTENT, dp(54));
        last.topMargin = dp(12);
        details.addView(gold, last);
        details.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> shelf.room(b - t));
        body.addView(details, new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, Gravity.BOTTOM));
        gold.setId(View.generateViewId());
        shelf.setId(View.generateViewId());
        shelf.setNextFocusDownId(gold.getId());
        shelf.setFocusedByDefault(true);  // the first button after a touch goes to the covers, not to a tab
        gold.setNextFocusUpId(shelf.getId());
        addView(body, new LayoutParams(LayoutParams.MATCH_PARENT, 0, 1));

        keys = Look.text(c, "", 14, 500, Look.HAZE);
        keys.setGravity(Gravity.CENTER);
        keys.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        addView(keys, new LayoutParams(LayoutParams.MATCH_PARENT, dp(24)));
    }
    private int dp(float v) { return Look.dp(getContext(), v); }

    void set(List<Library.Entry> games) {
        all = games;
        refresh();
        String how = notes.getString("view", "");
        shelf.grid(how.equals("grid") || how.isEmpty() && games.size() > 4, false);  // with a few games, one large cover looks better
        layoutWords();
    }
    Library.Entry chosen() { return shown.isEmpty() ? null : shown.get(shelf.chosen()); }
    void focus() { shelf.requestFocus(); }
    void say(String s, boolean bad) { notice = s; noticeIsBad = bad; }

    private static int tabOf(Library.Entry e) { return !e.loaded ? ALL : !e.supported() ? NOT_YET : e.built ? READY : BUILD; }

    /** After any change: a game was read, built or added. */
    void refresh() {
        int[] count = new int[TABS.length];
        for (Library.Entry e : all) if (tabOf(e) != ALL) count[tabOf(e)]++;
        int kinds = 0;
        for (int k = 1; k < count.length; k++) if (count[k] > 0) kinds++;
        count[ALL] = all.size();
        if (filter != ALL && (count[filter] == 0 || kinds < 2)) filter = ALL;
        boolean held = false;
        for (int k = 0; k < tab.length; k++) {
            boolean on = kinds > 1 && count[k] > 0;  // one kind only: tabs would say nothing
            held |= tab[k].isFocused() && !on;
            tab[k].setVisibility(on ? VISIBLE : GONE);
            tab[k].setText(TABS[k] + " " + count[k]);
            tab[k].setTextColor(k == filter ? Look.GOLD : Look.HAZE);
            tab[k].setSelected(k == filter);
        }
        tabs.setVisibility(kinds > 1 || wide ? VISIBLE : GONE);
        Library.Entry before = chosen();
        String last = notes.getString("path", "");
        List<Library.Entry> now = new ArrayList<>();
        int at = 0;
        for (Library.Entry e : all) {
            if (filter != ALL && tabOf(e) != filter) continue;
            if (e == before || before == null && e.source.getPath().equals(last)) at = now.size();
            now.add(e);
        }
        if (!now.equals(shown)) { shown = now; shelf.set(shown, at); } else shelf.changed();
        if (held) shelf.requestFocus();
        words(false);
    }

    private void filter(int k) {
        if (k == filter) return;
        filter = k;
        refresh();
        if (Motion.allowed()) { shelf.setAlpha(0.2f); shelf.animate().alpha(1).setDuration(240).start(); }
    }
    /** L and R. */
    void step(int side) {
        for (int k = 1; k <= tab.length; k++) {
            int to = Math.floorMod(filter + side * k, tab.length);
            if (tab[to].getVisibility() == VISIBLE) { filter(to); return; }
        }
    }
    void toggle() {
        boolean grid = !shelf.isGrid();
        notes.edit().putString("view", grid ? "grid" : "shelf").apply();
        if (gold.isFocused()) shelf.requestFocus();
        shelf.grid(grid, true);
        layoutWords();
    }
    private void layoutWords() {
        boolean grid = shelf.isGrid();
        view.set(grid ? BarButton.Icon.SHELF : BarButton.Icon.GRID, grid ? "Show as a shelf" : "Show as a grid");
        layoutKeys();
        details.animate().cancel();
        if (!grid) details.setVisibility(VISIBLE);
        details.animate().alpha(grid ? 0 : 1).setDuration(Motion.allowed() ? grid ? 120 : 300 : 0).withEndAction(() -> { if (shelf.isGrid()) details.setVisibility(INVISIBLE); }).start();
    }

    /** The words under the covers. */
    private void words(boolean moved) {
        Library.Entry e = chosen();
        host.chosen(e);
        if (e == null) return;
        title.setText(e.title);
        state.setText(notice.isEmpty() ? e.state() : notice);
        state.setTextColor(!notice.isEmpty() ? noticeIsBad ? Look.GARNET : Look.HAZE : !e.problem.isEmpty() ? Look.GARNET : e.loaded && e.built && e.supported() ? Look.TURQUOISE : Look.HAZE);
        gold.setText(!e.built ? "Build" : e.supported() ? "Run" : "Check game");
        boolean usable = e.loaded && e.problem.isEmpty();
        if (!usable && gold.isFocused()) shelf.requestFocus();
        gold.setVisibility(usable ? VISIBLE : INVISIBLE);
        layoutKeys();
        if (moved && Motion.allowed())
            for (View v : new View[] {title, state}) { v.setAlpha(0); v.animate().alpha(1).setDuration(260).start(); }
    }
    private void layoutKeys() {
        keys.setText("A  Open      X  More      Y  " + (shelf.isGrid() ? "Shelf" : "Grid") + (tab[ALL].getVisibility() == VISIBLE ? "      L R  Tabs" : "") + "      B  Leave");
    }
}
