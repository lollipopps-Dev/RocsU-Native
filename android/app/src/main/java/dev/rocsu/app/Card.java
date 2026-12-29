package dev.rocsu.app;

import android.content.Context;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.ViewGroup.LayoutParams;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/** One thing to set or do: a picture, a name, and how it is right now. The second screen explains the selected one. */
class Card extends LinearLayout {
    final Sign.Kind kind;
    final String title, about;
    final String[] facts;  // name, value, name, value...

    Card(Context c, Sign.Kind kind, String title, String now, String about, Runnable action, String... facts) {
        super(c);
        this.kind = kind;
        this.title = title;
        this.about = about;
        this.facts = facts;
        setGravity(Gravity.CENTER_VERTICAL);
        setPadding(dp(12), dp(9), dp(14), dp(9));
        setMinimumHeight(dp(62));
        setFocusable(true);
        setDefaultFocusHighlightEnabled(false);
        setBackground(new Look.Cut(dp(11), dp(3), 0x26FFFFFF, 0x4DFFFFFF, Look.GOLD));
        addView(picture(c, kind, 40));
        LinearLayout words = new LinearLayout(c);
        words.setOrientation(VERTICAL);
        TextView name = Look.text(c, title, 17, 700, Look.QUARTZ), state = Look.text(c, now, 14, 400, Look.HAZE);
        for (TextView t : new TextView[] {name, state}) { t.setSingleLine(true); t.setEllipsize(TextUtils.TruncateAt.END); words.addView(t); }
        LayoutParams at = new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1);
        at.leftMargin = dp(12);
        addView(words, at);
        setOnClickListener(v -> action.run());
    }
    private int dp(float v) { return Look.dp(getContext(), v); }

    /** The sign on its small gold tile. */
    static ImageView picture(Context c, Sign.Kind kind, int size) {
        ImageView v = new ImageView(c);
        v.setImageDrawable(new Sign(kind, Look.GOLD, Look.dp(c, size * 0.55f)));
        v.setScaleType(ImageView.ScaleType.CENTER);
        v.setBackground(new Look.Cut(Look.dp(c, size * 0.2f), 0, 0x2EF5BC4B, 0x2EF5BC4B, 0));
        v.setLayoutParams(new LayoutParams(Look.dp(c, size), Look.dp(c, size)));
        return v;
    }
}
