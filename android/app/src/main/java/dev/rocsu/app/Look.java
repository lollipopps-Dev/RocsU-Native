package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.view.Gravity;
import android.widget.Button;
import android.widget.TextView;

/** Colours, text and buttons. The idea is lapis lazuli: a deep blue stone with flecks of gold. */
final class Look {
    private Look() {}

    static final int LAPIS = 0xFF1D2B72, QUARTZ = 0xFFF1F3FB, HAZE = 0xFFC2CBF0, GOLD = 0xFFF5BC4B, INK = 0xFF1A1738,
            TURQUOISE = 0xFF6FE0C6, GARNET = 0xFFFFA39E;

    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }

    static TextView text(Context c, String s, float size, int weight, int color) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setTypeface(Typeface.create(Typeface.SANS_SERIF, weight, false));
        if (size >= 24) t.setLetterSpacing(-0.02f);
        t.setLineSpacing(0, size >= 24 ? 1.0f : 1.15f);
        return t;
    }

    /** The one gold button is the likely next step. All others are quiet. */
    static Button button(Context c, String name, boolean gold, Runnable action) {
        Button b = new Button(c);
        b.setText(name);
        b.setAllCaps(false);
        b.setTextSize(gold ? 20 : 16);
        b.setTypeface(Typeface.create(Typeface.SANS_SERIF, gold ? 700 : 500, false));
        b.setTextColor(gold ? INK : QUARTZ);
        b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        b.setStateListAnimator(null);
        b.setDefaultFocusHighlightEnabled(false);  // we draw our own
        b.setMinHeight(0);
        b.setMinimumHeight(dp(c, gold ? 62 : 48));
        b.setPadding(dp(c, gold ? 24 : 18), 0, dp(c, gold ? 24 : 18), 0);
        b.setBackground(new Cut(dp(c, gold ? 14 : 10), dp(c, 3), gold ? GOLD : 0x24FFFFFF, gold ? 0xFFFFD27A : 0x4DFFFFFF, gold ? QUARTZ : GOLD));
        b.setOnFocusChangeListener((v, on) -> v.animate().scaleX(on ? 1.03f : 1).scaleY(on ? 1.03f : 1).setDuration(120).start());
        b.setOnClickListener(v -> action.run());
        return b;
    }

    /** A panel with two corners cut off, like a cut stone. It gets a bright edge when the gamepad is on it. */
    static final class Cut extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path shape = new Path();
        private final float cut, edge;
        private final int fill, active, line;
        private boolean on, pressed;

        Cut(float cut, float edge, int fill, int active, int line) { this.cut = cut; this.edge = edge; this.fill = fill; this.active = active; this.line = line; }

        @Override public void draw(Canvas c) {
            float e = edge / 2, l = getBounds().left + e, t = getBounds().top + e, r = getBounds().right - e, b = getBounds().bottom - e;
            shape.reset();
            shape.moveTo(l + cut, t);
            shape.lineTo(r, t);
            shape.lineTo(r, b - cut);
            shape.lineTo(r - cut, b);
            shape.lineTo(l, b);
            shape.lineTo(l, t + cut);
            shape.close();
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(on || pressed ? active : fill);
            c.drawPath(shape, paint);
            if (!on) return;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(edge);
            paint.setColor(line);
            c.drawPath(shape, paint);
        }
        @Override public boolean isStateful() { return true; }
        @Override protected boolean onStateChange(int[] state) {
            boolean f = false, p = false;
            for (int s : state) { f |= s == android.R.attr.state_focused; p |= s == android.R.attr.state_pressed; }
            boolean changed = f != on || p != pressed;
            on = f;
            pressed = p;
            if (changed) invalidateSelf();
            return changed;
        }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
}
