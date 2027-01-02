package dev.rocsu.app;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewGroup.LayoutParams;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Supplier;

/**
 * The menu inside a running game: what to do on the left, and pages with facts and settings on the right.
 * It can sit on a second screen, whose window never gets the gamepad, so it finds the next thing to select by itself.
 */
class GameMenu extends FrameLayout {
    /** What the menu shows and does. The texts are asked for again whenever something may have changed. */
    interface Host {
        boolean canFeel();  // how the device is turned
        Sounds sounds();
        void back(); void pause(); void arrange(); void backUp(); void share(); void stop();
        boolean paused();
        String title(); String session(); String total(); String lastTime(); String speed(); String power(); String skipped(); String saves(); String lastBackup(); String controllers(); String arrangement();
        Bitmap cover(); Bitmap leftOff();
        PlaySettings settings();
        void changed();  // a setting
    }
    private static final Sign.Kind[] SIGNS = {Sign.Kind.CLOCK, Sign.Kind.GAUGE, Sign.Kind.PICTURE, Sign.Kind.GAMEPAD, Sign.Kind.PAD, Sign.Kind.SLIDERS};
    private static final String[] NAMES = {"Your game", "Performance", "Display", "Wii U controls", "Buttons", "Menu settings"};

    private final Host host;
    private final LinearLayout page;
    private final TextView heading, note, pauseName, stopName;
    private final ImageView pauseSign;
    private final ScrollView scroll;
    private final View[] tabs = new View[SIGNS.length];
    private final List<View> actions = new ArrayList<>(), rows = new ArrayList<>();
    private final List<Runnable> live = new ArrayList<>(), always = new ArrayList<>();  // bring texts up to date: of the open page, and of the rest
    private final View first;
    private View chosen;
    private int open;
    private final boolean low;  // a small screen: everything on the left must fit without scrolling
    private boolean sure;  // "Stop the game" was pressed once

    GameMenu(Context c, Host host) {
        super(c);
        this.host = host;
        low = c.getResources().getDisplayMetrics().heightPixels < dp(436);
        setClickable(true);  // touches do not go through to the game
        setFocusable(false);  // we select by ourselves; Android would lay a grey field over what it has selected
        setDescendantFocusability(FOCUS_BLOCK_DESCENDANTS);
        LinearLayout all = new LinearLayout(c);
        all.setPadding(dp(14), dp(12), dp(14), dp(12));
        addView(all, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));

        LinearLayout left = new LinearLayout(c);
        left.setOrientation(LinearLayout.VERTICAL);
        LinearLayout top = new LinearLayout(c);
        top.setGravity(Gravity.CENTER_VERTICAL);
        ImageView cover = new ImageView(c);
        cover.setScaleType(ImageView.ScaleType.CENTER_CROP);
        if (host.cover() != null) cover.setImageBitmap(host.cover()); else cover.setImageDrawable(new Sign(Sign.Kind.ROCK, Look.GOLD, dp(26)));
        top.addView(cover, new LinearLayout.LayoutParams(dp(64), dp(48)));
        LinearLayout words = new LinearLayout(c);
        words.setOrientation(LinearLayout.VERTICAL);
        words.setPadding(dp(10), 0, 0, 0);
        TextView title = Look.text(c, host.title(), 15, 700, Look.QUARTZ), time = Look.text(c, "", 13, 500, Look.HAZE);
        title.setMaxLines(2);
        title.setEllipsize(TextUtils.TruncateAt.END);
        words.addView(title);
        words.addView(time);
        always.add(() -> time.setText(host.session()));
        top.addView(words, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        left.addView(top, below(0));
        first = action(left, Sign.Kind.PLAY, "Back to the game", true, host::back);
        View pause = action(left, Sign.Kind.PAUSE, "Pause the game", false, host::pause);
        pauseSign = (ImageView) ((ViewGroup) pause).getChildAt(0);
        pauseName = (TextView) ((ViewGroup) pause).getChildAt(1);
        action(left, Sign.Kind.SCREENS, "Arrange screens", false, host::arrange);
        action(left, Sign.Kind.SAVE, "Back up save", false, host::backUp);
        action(left, Sign.Kind.GAMEPAD, "Wii U controls", false, () -> show(3));
        action(left, Sign.Kind.UPDATE, "Share log", false, host::share);
        View stop = action(left, Sign.Kind.STOP, "Stop the game", false, () -> { if (sure) this.host.stop(); else { sure = true; refresh(); say("What the game has not saved is lost. Press again to stop it."); } });
        stopName = (TextView) ((ViewGroup) stop).getChildAt(1);
        ScrollView leftScroll = new ScrollView(c);
        leftScroll.setVerticalScrollBarEnabled(false);
        leftScroll.addView(left);
        all.addView(leftScroll, new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 41));

        LinearLayout right = new LinearLayout(c);
        right.setOrientation(LinearLayout.VERTICAL);
        right.setPadding(dp(14), dp(4), dp(14), dp(10));
        right.setBackground(new Look.Cut(dp(16), 0, 0xA60D1440, 0xA60D1440, 0));
        LinearLayout bar = new LinearLayout(c);
        for (int k = 0; k < tabs.length; k++) {
            final int n = k;
            ImageView v = new ImageView(c);
            v.setImageDrawable(new Sign(SIGNS[k], Look.QUARTZ, dp(22)));
            v.setScaleType(ImageView.ScaleType.CENTER);
            v.setBackground(new Look.Tab(dp(7), dp(3)));
            v.setContentDescription(NAMES[k]);
            v.setOnClickListener(x -> { host.sounds().play(Sounds.Sound.VIEW); show(n); });
            tabs[k] = v;
            bar.addView(v, new LinearLayout.LayoutParams(0, dp(48), 1));
        }
        right.addView(bar);
        right.addView(heading = Look.text(c, "", 20, 700, Look.QUARTZ), below(8));
        scroll = new ScrollView(c);
        scroll.setVerticalScrollBarEnabled(false);
        page = new LinearLayout(c);
        page.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(page);
        right.addView(scroll, new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, 0, 1));
        right.addView(note = Look.text(c, "", 13, 500, Look.GOLD), below(6));
        note.setMaxLines(3);
        note.setVisibility(GONE);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(0, LayoutParams.MATCH_PARENT, 59);
        at.leftMargin = dp(12);
        all.addView(right, at);
        show(0);
        choose(first);
    }
    private int dp(float v) { return Look.dp(getContext(), v); }
    private LinearLayout.LayoutParams below(int space) {
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(space);
        return at;
    }

    private View action(LinearLayout to, Sign.Kind sign, String name, boolean gold, Runnable what) {
        Context c = getContext();
        LinearLayout v = new LinearLayout(c);
        v.setGravity(Gravity.CENTER_VERTICAL);
        v.setPadding(dp(10), 0, dp(8), 0);
        v.setMinimumHeight(dp(low ? 38 : 44));
        v.setBackground(new Look.Cut(dp(9), dp(3), gold ? Look.GOLD : 0x24FFFFFF, gold ? 0xFFFFD27A : 0x4DFFFFFF, gold ? Look.QUARTZ : Look.GOLD));
        ImageView s = new ImageView(c);
        s.setImageDrawable(new Sign(sign, gold ? Look.INK : Look.GOLD, dp(18)));
        v.addView(s, new LinearLayout.LayoutParams(dp(18), dp(18)));
        TextView t = Look.text(c, name, 15, gold ? 700 : 500, gold ? Look.INK : Look.QUARTZ);
        t.setPadding(dp(9), 0, 0, 0);
        v.addView(t, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        v.setOnClickListener(x -> { host.sounds().play(Sounds.Sound.SELECT); if (what != null) { if (!name.startsWith("Stop")) calm(); what.run(); } });
        to.addView(v, below(actions.isEmpty() ? low ? 6 : 10 : low ? 4 : 6));
        actions.add(v);
        return v;
    }
    private void calm() { asked = null; sure = false; note.setVisibility(GONE); refresh(); }

    /** One line of the page: a name and how it is. With `next`, pressing it takes the next choice. */
    private void row(String name, Supplier<String> now, Runnable next) {
        Context c = getContext();
        LinearLayout v = new LinearLayout(c);
        v.setGravity(Gravity.CENTER_VERTICAL);
        v.setMinimumHeight(dp(next == null ? 30 : 44));
        TextView n = Look.text(c, name, 14, 500, next == null ? Look.HAZE : Look.QUARTZ), s = Look.text(c, "", 14, 700, next == null ? Look.QUARTZ : Look.GOLD);
        s.setGravity(Gravity.END);
        s.setPadding(dp(10), 0, 0, 0);
        v.addView(n, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        v.addView(s, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1.15f));
        if (next != null) {
            v.setPadding(dp(11), dp(4), dp(11), dp(4));
            v.setBackground(new Look.Cut(dp(9), dp(3), 0x1FFFFFFF, 0x4DFFFFFF, Look.GOLD));
            v.setOnClickListener(x -> { host.sounds().play(Sounds.Sound.ON); calm(); next.run(); host.changed(); refresh(); });
            rows.add(v);
        }
        live.add(() -> s.setText(now.get()));
        page.addView(v, below(next == null ? 0 : 6));
    }
    private void choice(String name, PlaySettings.Choice of) { row(name, () -> host.settings().text(of), () -> host.settings().next(of)); }
    private static final PlaySettings.Choice[] SPECIAL = {PlaySettings.Choice.TOUCH, PlaySettings.Choice.MOTION, PlaySettings.Choice.BLOWING, PlaySettings.Choice.VIBRATION};
    private String special() {
        int off = 0;
        for (PlaySettings.Choice c : SPECIAL) off += host.settings().get(c);
        return off == 0 ? "On" : off == SPECIAL.length ? "Off" : "Some are on";
    }
    private Buttons.Wii asked;  // the next button of the gamepad is for this one
    private void button(Buttons.Wii w) { row(w.text, () -> asked == w ? "Press a button..." : host.settings().buttons.text(w), () -> { asked = w; say("Press the button that you want for this. Back: change nothing."); }); }
    boolean waitsForKey() { return asked != null; }
    /** 0: nothing changes. */
    void key(int code) {
        if (code != 0) host.settings().buttons.set(asked, code);
        host.sounds().play(code != 0 ? Sounds.Sound.ON : Sounds.Sound.BACK);
        calm();
    }
    private void part(String name) { page.addView(Look.text(getContext(), name, 15, 700, Look.QUARTZ), below(page.getChildCount() == 0 ? 6 : 14)); }
    private void words(String s) { page.addView(Look.text(getContext(), s, 13, 400, Look.HAZE), below(8)); }

    void show(int n) {
        asked = null;
        open = n;
        boolean onRow = rows.contains(chosen);
        page.removeAllViews();
        rows.clear();
        live.clear();
        heading.setText(NAMES[n]);
        for (int k = 0; k < tabs.length; k++) tabs[k].setSelected(k == n);
        if (n == 0) {
            part("Where you left off");
            if (host.leftOff() != null) {
                ImageView v = new ImageView(getContext());
                v.setImageBitmap(host.leftOff());
                v.setAdjustViewBounds(true);
                v.setMaxHeight(dp(120));
                v.setScaleType(ImageView.ScaleType.FIT_START);
                page.addView(v, below(6));
            }
            row("Last time", host::lastTime, null);
            part("This session");
            row("Played now", host::session, null);
            row("Played in all", host::total, null);
            part("Right now");
            row("Pictures per second", host::speed, null);
            row("Battery", host::power, null);
            part("Saves");
            row("Save", host::saves, null);
            row("Last backup", host::lastBackup, null);
        } else if (n == 1) {
            row("Pictures per second", host::speed, null);
            row("Battery", host::power, null);
            row("Drawing left out", host::skipped, null);
            row("Frame rate", () -> "As the game wants", null);
            row("Picture quality", () -> "Like a console", null);
            choice("Smooth motion in this game", PlaySettings.Choice.SMOOTH);
            words("Some games only draw 30 pictures in a second, also on a Wii U. Smooth motion makes one more between each two of them, so you see 60. The game itself stays the same, and its picture comes a moment later (about 1/60 of a second). If you see shimmering edges, turn it off. It rests while the game itself does not keep its pace. Games with 60 pictures do not need it.\n\n\"Drawing left out\" is what RocsU cannot draw yet.");
        } else if (n == 2) {
            choice("Performance overlay", PlaySettings.Choice.OVERLAY);
            choice("Place", PlaySettings.Choice.CORNER);
            choice("Picture", PlaySettings.Choice.SHAPE);
            choice("Edges", PlaySettings.Choice.EDGES);
            choice("Filter", PlaySettings.Choice.FILTER);
            row("Screens", host::arrangement, host::arrange);
            choice("Other screen in this game", PlaySettings.Choice.IDLE);
            words("The GamePad's picture is what a Wii U showed on the GamePad in your hands: in some games the same as the TV, in others a map or your things. You can touch it there. It needs a second screen, and a little more battery. Each game remembers its own choice.");
        } else if (n == 3) {
            row("All of these", this::special, () -> { int to = special().equals("Off") ? 0 : 1; for (PlaySettings.Choice c : SPECIAL) host.settings().set(c, to); });
            part("One by one");
            choice("Touch screen", PlaySettings.Choice.TOUCH);
            if (host.canFeel()) choice("Turning the GamePad", PlaySettings.Choice.MOTION); else row("Turning the GamePad", () -> "No sensor", null);
            choice("Microphone", PlaySettings.Choice.BLOWING);
            choice("Vibration", PlaySettings.Choice.VIBRATION);
            part("Instead of the microphone");
            button(Buttons.Wii.BLOW);
            words("Only the Wii U's GamePad had these. Touch: tap or drag on the game's picture. Turning: turn your device. Microphone: hold the button above when a game wants you to blow. Does something react by accident? Turn that one off.");
        } else if (n == 4) {
            part("Connected");
            row("Controllers", host::controllers, null);
            part("Camera (right stick)");
            choice("Left and right", PlaySettings.Choice.CAMERA_X);
            choice("Up and down", PlaySettings.Choice.CAMERA_Y);
            part("Buttons");
            row("A, B, X and Y", () -> host.settings().text(PlaySettings.Choice.BUTTONS), () -> { host.settings().next(PlaySettings.Choice.BUTTONS); host.settings().buttons.reset(); });
            for (Buttons.Wii w : Buttons.Wii.values()) if (w != Buttons.Wii.BLOW) button(w);
            row("All buttons as at the beginning", () -> "Reset", () -> host.settings().buttons.reset());
            choice("Holding + and \u2212", PlaySettings.Choice.HOLD);
            words("Left: the button on a Wii U. Right: yours. Select one, and then press the button that you want for it. If another one had it, the two change places.");
        } else {
            choice("When it opens", PlaySettings.Choice.PAUSES);
            words("The Back button opens and closes this menu. L and R change the page.");
        }
        scroll.scrollTo(0, 0);
        if (onRow || chosen != null && !actions.contains(chosen)) choose(tabs[n]);
        refresh();
    }

    /** Brings all texts up to date. */
    void refresh() {
        for (Runnable r : live) r.run();
        for (Runnable r : always) r.run();
        pauseName.setText(host.paused() ? "Unpause the game" : "Pause the game");
        pauseSign.setImageDrawable(new Sign(host.paused() ? Sign.Kind.PLAY : Sign.Kind.PAUSE, Look.GOLD, dp(18)));
        stopName.setText(sure ? "Really stop?" : "Stop the game");
    }
    void say(String s) { note.setText(s); note.setVisibility(VISIBLE); }
    /** It comes up: the likely next step is chosen. */
    void opened() { calm(); choose(first); }

    // --- the gamepad --------------------------------------------------------------------------------

    void press() { if (chosen != null) chosen.performClick(); }
    void turn(int by) { calm(); host.sounds().play(by < 0 ? Sounds.Sound.PREVIOUS : Sounds.Sound.NEXT); choose(tabs[(open + by + tabs.length) % tabs.length]); show((open + by + tabs.length) % tabs.length); }
    private void choose(View v) {
        if (chosen != null) chosen.setActivated(false);
        chosen = v;
        v.setActivated(true);
        v.requestRectangleOnScreen(new Rect(0, 0, v.getWidth(), v.getHeight()));
    }
    /** Selects the nearest thing in this direction; straight ahead counts more than to the side. */
    void move(int x, int y) {
        if (sure) calm();
        List<View> all = new ArrayList<>(actions);
        for (View t : tabs) all.add(t);
        all.addAll(rows);
        Rect from = place(chosen);
        View best = null;
        long least = Long.MAX_VALUE;
        for (View v : all) {
            if (v == chosen) continue;
            Rect r = place(v);
            long ahead = x > 0 ? r.left - from.right : x < 0 ? from.left - r.right : y > 0 ? r.top - from.bottom : from.top - r.bottom;
            if (ahead < -dp(4)) continue;
            long side = x != 0 ? Math.max(0, Math.max(r.top - from.bottom, from.top - r.bottom)) + Math.abs(r.centerY() - from.centerY()) / 8
                    : Math.max(0, Math.max(r.left - from.right, from.left - r.right)) * 8L + Math.abs(r.centerX() - from.centerX()) / 8;
            long cost = Math.max(0, ahead) + 2 * side;
            if (cost < least) { least = cost; best = v; }
        }
        if (best != null) { host.sounds().play(x > 0 ? Sounds.Sound.RIGHT : x < 0 ? Sounds.Sound.LEFT : y > 0 ? Sounds.Sound.DOWN : Sounds.Sound.UP); choose(best); }
        else if (y != 0) scroll.smoothScrollBy(0, y * dp(90));  // a page with nothing to select can still be read
    }
    private Rect place(View v) {
        Rect r = new Rect(0, 0, v.getWidth(), v.getHeight());
        offsetDescendantRectToMyCoords(v, r);
        return r;
    }
}
