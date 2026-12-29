package dev.rocsu.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup.LayoutParams;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;

/**
 * The home page once there are games: the app's name and a bar of buttons, tabs with counts, and the covers as a shelf or a grid.
 * How it is arranged follows the idea of Peanuts Native's home. The code is our own.
 */
class HomeView extends LinearLayout {
    interface Host {
        void open(Library.Entry e);
        void act(Library.Entry e);     // the likely next step: build, run or check
        void chosen(Library.Entry e);  // may be null
        void addGames();
        void more();
        String version();
        void update();                 // shows the page for the new version
    }
    private static final int ALL = 0, READY = 1, BUILD = 2, NOT_YET = 3;
    private static final String[] TABS = {"All", "Ready", "Build needed", "Cannot run yet"};

    private final Host host;
    private final SharedPreferences notes;
    private final boolean wide;
    private final ShelfView shelf;
    private final LinearLayout tabs, details, keys;
    private final TextView[] tab = new TextView[TABS.length];
    private final TextView title, state;
    private final TextView version;
    private TextView keyA;
    private final View keyUpdate;
    private final BarButton view, update;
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
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.setPadding(dp(92), 0, dp(24), 0);  // the stone is in the free part
        LinearLayout names = new LinearLayout(c);
        names.setOrientation(VERTICAL);
        TextView name = Look.text(c, "RocsU Native", 22, 800, Look.QUARTZ);
        name.setSingleLine(true);
        names.addView(name);
        version = Look.text(c, host.version(), 13, 500, Look.HAZE);
        names.addView(version);
        top.addView(names, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        LinearLayout bar = new LinearLayout(c);
        bar.setBackground(new Look.Cut(dp(12), 0, 0x24FFFFFF, 0x24FFFFFF, 0));
        view = new BarButton(c, BarButton.Icon.GRID, "", this::toggle);
        update = new BarButton(c, BarButton.Icon.UPDATE, "Update", host::update);
        update.setVisibility(GONE);
        for (BarButton b : new BarButton[] {update, view, new BarButton(c, BarButton.Icon.ADD, "Add games", host::addGames), new BarButton(c, BarButton.Icon.MORE, "More", host::more)}) bar.addView(b, new LayoutParams(dp(56), dp(44)));
        top.addView(bar);
        addView(top, new LayoutParams(LayoutParams.MATCH_PARENT, dp(54)));

        tabs = new LinearLayout(c);
        tabs.setPadding(dp(16), dp(4), dp(16), 0);
        for (int k = 0; k < tab.length; k++) {
            final int which = k;
            TextView t = tab[k] = Look.text(c, TABS[k], wide ? 16 : 13, 500, Look.HAZE);
            t.setSingleLine(true);
            t.setGravity(Gravity.CENTER);
            t.setPadding(dp(wide ? 12 : 8), 0, dp(wide ? 12 : 8), 0);
            t.setFocusable(true);
            t.setDefaultFocusHighlightEnabled(false);
            t.setBackground(new Look.Tab(dp(8), dp(2.5f)));
            t.setOnClickListener(v -> filter(which));
            tabs.addView(t, new LayoutParams(LayoutParams.WRAP_CONTENT, dp(38)));
        }
        addView(tabs);

        FrameLayout body = new FrameLayout(c);
        body.setClipChildren(false);
        shelf = new ShelfView(c, new ShelfView.Listener() {
            @Override public void chosen(int k) { notes.edit().putString("path", shown.get(k).source.getPath()).apply(); words(true); }
            @Override public void open(int k) { if (shelf().isInTouchMode()) host.open(shown.get(k)); else host.act(shown.get(k)); }  // a finger has no Y button
            @Override public void placed(int left, int top, int width) {
                FrameLayout.LayoutParams at = (FrameLayout.LayoutParams) details.getLayoutParams();
                if (at.leftMargin == left && at.topMargin == top && at.width == width) return;
                at.leftMargin = left; at.topMargin = top; at.width = width;
                details.post(details::requestLayout);
            }
        });
        body.addView(shelf);
        details = new LinearLayout(c);
        details.setOrientation(VERTICAL);
        title = Look.text(c, "", wide ? 24 : 22, 800, Look.QUARTZ);
        title.setSingleLine(true);
        title.setEllipsize(TextUtils.TruncateAt.END);
        details.addView(title);
        state = Look.text(c, "", 16, 500, Look.HAZE);
        state.setMaxLines(2);
        state.setEllipsize(TextUtils.TruncateAt.END);
        state.setPadding(0, dp(3), 0, 0);
        details.addView(state);
        body.addView(details, new FrameLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT));
        shelf.setFocusedByDefault(true);  // the first button after a touch goes to the covers, not to a tab
        addView(body, new LayoutParams(LayoutParams.MATCH_PARENT, 0, 1));

        View line = new View(c);
        line.setBackgroundColor(0x2EFFFFFF);
        LayoutParams across = new LayoutParams(LayoutParams.MATCH_PARENT, dp(1));
        across.leftMargin = across.rightMargin = dp(24);
        addView(line, across);
        keys = new LinearLayout(c);
        keys.setGravity(Gravity.CENTER_VERTICAL | Gravity.END);
        keys.setPadding(dp(14), 0, dp(14), 0);
        keyUpdate = (View) key("Start", "Update", host::update).getParent();
        keyUpdate.setVisibility(GONE);
        keyA = key("A", "", () -> { if (chosen() != null) host.act(chosen()); });
        key("Y", "Game page", this::page);
        key("X", "More", host::more);
        addView(keys, new LayoutParams(LayoutParams.MATCH_PARENT, dp(40)));
    }
    private int dp(float v) { return Look.dp(getContext(), v); }

    void set(List<Library.Entry> games) {
        all = games;
        refresh();
        shelf.grid(notes.getString("view", "").equals("grid"), false);
        layoutWords();
    }
    Library.Entry chosen() { return shown.isEmpty() ? null : shown.get(shelf.chosen()); }
    /** The game's own page. */
    void page() { if (chosen() != null) host.open(chosen()); }
    private ShelfView shelf() { return shelf; }

    /** What a button does. It can also be touched. */
    private TextView key(String button, String what, Runnable action) {
        LinearLayout both = new LinearLayout(getContext());
        both.setGravity(Gravity.CENTER_VERTICAL);
        both.setPadding(dp(10), 0, dp(10), 0);
        TextView b = Look.text(getContext(), button, 13, 700, Look.INK), t = Look.text(getContext(), what, 15, 500, Look.QUARTZ);
        b.setGravity(Gravity.CENTER);
        b.setBackground(new Look.Cut(dp(6), 0, Look.GOLD, Look.GOLD, 0));
        b.setMinWidth(dp(22));
        if (button.length() > 1) b.setPadding(dp(7), 0, dp(7), 0);
        both.addView(b, new LayoutParams(LayoutParams.WRAP_CONTENT, dp(22)));
        t.setPadding(dp(8), 0, 0, 0);
        both.addView(t);
        both.setOnClickListener(v -> action.run());
        both.setFocusable(false);
        keys.addView(both, new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.MATCH_PARENT));
        return t;
    }
    /** A newer version of the app is out. */
    void offer(String newer) {
        version.setText(host.version() + ".  " + newer + " is out");
        version.setTextColor(Look.GOLD);
        update.setVisibility(VISIBLE);
        keyUpdate.setVisibility(VISIBLE);
    }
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
        tabs.setVisibility(kinds > 1 ? VISIBLE : GONE);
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
        shelf.grid(grid, true);
        layoutWords();
    }
    private void layoutWords() {
        boolean grid = shelf.isGrid();
        view.set(grid ? BarButton.Icon.SHELF : BarButton.Icon.GRID, grid ? "Show as a shelf" : "Show as a grid");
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
        state.setText(notice.isEmpty() ? e.brief() : notice);
        state.setTextColor(notice.isEmpty() ? e.stateColor() : noticeIsBad ? Look.GARNET : Look.HAZE);
        keyA.setText(e.action());
        if (moved && Motion.allowed())
            for (View v : new View[] {title, state}) { v.setAlpha(0); v.animate().alpha(1).setDuration(260).start(); }
    }
}
