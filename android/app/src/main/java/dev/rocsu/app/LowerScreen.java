package dev.rocsu.app;

import android.app.Presentation;
import android.content.Context;
import android.os.Bundle;
import android.text.TextUtils;
import android.view.Display;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup.LayoutParams;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * The second screen of a handheld with two, such as the AYN Thor: a card about the chosen game, with buttons to touch.
 * It never takes the gamepad away from the main screen. That a second screen shows such a card is an idea from Peanuts Native; the code is our own.
 */
class LowerScreen extends Presentation {
    interface Host { void act(); void gamePage(); void check(); void cancel(); }

    private final Host host;
    BackdropView backdrop;
    private ImageView cover;
    private TextView title, state, hint;
    private LinearLayout game, about, numbers, row;  // two cards: about the chosen game, or about what is selected on the main screen
    private final TextView[] number = new TextView[3], label = new TextView[3];
    private Button gold;
    private boolean busy;

    LowerScreen(Context c, Display d, Host host) { super(c, d, android.R.style.Theme_DeviceDefault_NoActionBar); this.host = host; }
    private int dp(float v) { return Look.dp(getContext(), v); }

    @Override protected void onCreate(Bundle state0) {
        super.onCreate(state0);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
        setCancelable(false);
        Context c = getContext();
        FrameLayout root = new FrameLayout(c);
        root.addView(backdrop = new BackdropView(c, 8));
        LinearLayout card = game = new LinearLayout(c);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setPadding(dp(24), dp(24), dp(24), dp(24));
        card.setBackground(new Look.Cut(dp(20), 0, 0xA60D1440, 0xA60D1440, 0));

        LinearLayout top = new LinearLayout(c);
        top.setGravity(Gravity.CENTER_VERTICAL);
        cover = new ImageView(c);
        cover.setScaleType(ImageView.ScaleType.CENTER_CROP);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(dp(192), dp(108));
        at.rightMargin = dp(16);
        top.addView(cover, at);
        LinearLayout words = new LinearLayout(c);
        words.setOrientation(LinearLayout.VERTICAL);
        words.addView(title = Look.text(c, "", 24, 700, Look.QUARTZ));
        title.setMaxLines(2);
        title.setEllipsize(TextUtils.TruncateAt.END);
        words.addView(state = Look.text(c, "", 16, 500, Look.HAZE));
        state.setPadding(0, dp(4), 0, 0);
        top.addView(words, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        card.addView(top);

        numbers = new LinearLayout(c);
        for (int k = 0; k < 3; k++) {
            LinearLayout box = new LinearLayout(c);
            box.setOrientation(LinearLayout.VERTICAL);
            box.setGravity(Gravity.CENTER);
            box.setPadding(dp(6), dp(13), dp(6), dp(13));
            box.setBackground(new Look.Cut(dp(9), 0, 0x1FFFFFFF, 0x1FFFFFFF, 0));
            box.addView(number[k] = Look.text(c, "", 24, 700, Look.QUARTZ));
            box.addView(label[k] = Look.text(c, "", 13, 500, Look.HAZE));
            label[k].setGravity(Gravity.CENTER);
            number[k].setGravity(Gravity.CENTER);
            at = new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1);
            if (k > 0) at.leftMargin = dp(8);
            numbers.addView(box, at);
        }
        card.addView(numbers, below(20));
        gold = Look.button(c, "", true, () -> { if (busy) host.cancel(); else host.act(); });
        gold.setGravity(Gravity.CENTER);
        card.addView(gold, below(14));
        row = new LinearLayout(c);
        Button page = Look.button(c, "Game page", false, host::gamePage), check = Look.button(c, "Check game", false, host::check);
        for (Button b : new Button[] {page, check}) {
            b.setGravity(Gravity.CENTER);
            at = new LinearLayout.LayoutParams(0, dp(54), 1);
            if (b == check) at.leftMargin = dp(8);
            row.addView(b, at);
        }
        card.addView(row, below(8));
        card.addView(hint = Look.text(c, "Your games will show up here. Add them on the other screen.", 16, 500, Look.HAZE), below(8));
        FrameLayout.LayoutParams middle = new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, Gravity.CENTER);
        middle.setMargins(dp(18), dp(14), dp(18), dp(14));
        root.addView(card, middle);
        about = new LinearLayout(c);
        about.setOrientation(LinearLayout.VERTICAL);
        about.setPadding(dp(24), dp(22), dp(24), dp(22));
        about.setBackground(new Look.Cut(dp(20), 0, 0xA60D1440, 0xA60D1440, 0));
        about.setVisibility(View.GONE);
        FrameLayout.LayoutParams all = new FrameLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT);
        all.setMargins(dp(18), dp(14), dp(18), dp(14));
        root.addView(about, all);
        setContentView(root);
    }
    private LinearLayout.LayoutParams below(int space) {
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT);
        at.topMargin = dp(space);
        return at;
    }

    /** Explains a card of the main screen. `of`: the game it belongs to, or the app. */
    void explain(Card what, String of) {
        Context c = getContext();
        game.setVisibility(View.GONE);
        about.setVisibility(View.VISIBLE);
        about.removeAllViews();
        LinearLayout top = new LinearLayout(c);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.addView(Card.picture(c, what.kind, 52));
        LinearLayout words = new LinearLayout(c);
        words.setOrientation(LinearLayout.VERTICAL);
        words.setPadding(dp(14), 0, 0, 0);
        words.addView(Look.text(c, what.title, 24, 700, Look.QUARTZ));
        TextView whose = Look.text(c, of, 14, 500, Look.HAZE);
        whose.setSingleLine(true);
        whose.setEllipsize(TextUtils.TruncateAt.END);
        words.addView(whose);
        top.addView(words, new LinearLayout.LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        about.addView(top);
        about.addView(Look.text(c, what.about, 16, 400, Look.HAZE), below(16));
        for (int k = 0; k + 1 < what.facts.length; k += 2) {
            about.addView(Look.text(c, what.facts[k], 14, 700, Look.QUARTZ), below(k == 0 ? 18 : 12));
            TextView value = Look.text(c, what.facts[k + 1], 15, 400, Look.HAZE);
            value.setMaxLines(3);
            value.setEllipsize(TextUtils.TruncateAt.END);
            about.addView(value, below(1));
        }
    }

    /** `doing`: what runs right now, or "". */
    void show(Library.Entry e, String doing) {
        busy = !doing.isEmpty();
        about.setVisibility(View.GONE);
        game.setVisibility(View.VISIBLE);
        boolean usable = e != null && e.loaded && e.problem.isEmpty();
        hint.setVisibility(e == null && !busy ? View.VISIBLE : View.GONE);
        cover.setVisibility(e != null && e.cover != null ? View.VISIBLE : View.GONE);
        if (e != null) cover.setImageBitmap(e.cover);
        title.setText(e == null ? "RocsU Native" : e.title);
        state.setVisibility(e == null && !busy ? View.GONE : View.VISIBLE);
        state.setText(busy ? doing : e == null ? "" : e.brief());
        state.setTextColor(busy ? Look.GOLD : e == null ? Look.HAZE : e.stateColor());
        numbers.setVisibility(usable ? View.VISIBLE : View.GONE);
        if (usable) {
            number(0, e.needs - e.missing + " of " + e.needs, "system functions");
            number(1, "" + e.unknown, "unknown instructions");
            number(2, e.built ? "Yes" : "No", "built");
        }
        gold.setVisibility(usable || busy ? View.VISIBLE : View.GONE);
        gold.setText(busy ? "Cancel" : e == null ? "" : e.action());
        row.setVisibility(usable && !busy ? View.VISIBLE : View.GONE);
        backdrop.tint(e == null ? 0 : e.color);
    }
    private void number(int k, String n, String what) { number[k].setText(n); label[k].setText(what); }
}
