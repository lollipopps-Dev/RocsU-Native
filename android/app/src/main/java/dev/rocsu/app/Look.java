package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.View;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.OvershootInterpolator;
import android.widget.Button;
import android.widget.TextView;

/** Colours, text and buttons. The idea is lapis lazuli: a deep blue stone with flecks of gold. */
final class Look {
    private Look() {}

    static final int LAPIS = 0xFF1D2B72, QUARTZ = 0xFFF1F3FB, HAZE = 0xFFC2CBF0, GOLD = 0xFFF5BC4B, INK = 0xFF1A1738,
            TURQUOISE = 0xFF6FE0C6, GARNET = 0xFFFFA39E;

    static int dp(Context c, float v) { return Math.round(v * c.getResources().getDisplayMetrics().density); }

    private static final Typeface[] FONTS = new Typeface[3];
    /** RocsU Cut, our own font: design/font/make_font.py draws it. Letters it does not have come from Android's font. */
    static Typeface font(Context c, int weight) {
        int k = weight >= 700 ? 2 : weight >= 500 ? 1 : 0;
        if (FONTS[k] == null) FONTS[k] = c.getResources().getFont(new int[] {R.font.rocsu_cut_regular, R.font.rocsu_cut_medium, R.font.rocsu_cut_bold}[k]);
        return FONTS[k];
    }

    static TextView text(Context c, String s, float size, int weight, int color) {
        TextView t = new TextView(c);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setTypeface(font(c, weight));
        t.setLineSpacing(0, size >= 24 ? 1.0f : 1.15f);
        return t;
    }

    /** The one gold button is the likely next step. All others are quiet. */
    static Button button(Context c, String name, boolean gold, Runnable action) {
        Button b = new Button(c);
        b.setText(name);
        b.setAllCaps(false);
        b.setTextSize(gold ? 20 : 16);
        b.setTypeface(font(c, gold ? 700 : 500));
        b.setTextColor(gold ? INK : QUARTZ);
        b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        b.setStateListAnimator(null);
        b.setDefaultFocusHighlightEnabled(false);  // we draw our own
        b.setMinHeight(0);
        b.setMinimumHeight(dp(c, gold ? 62 : 48));
        b.setPadding(dp(c, gold ? 24 : 18), 0, dp(c, gold ? 24 : 18), 0);
        b.setBackground(new Cut(dp(c, gold ? 14 : 10), dp(c, 3), gold ? GOLD : 0x24FFFFFF, gold ? 0xFFFFD27A : 0x4DFFFFFF, gold ? QUARTZ : GOLD));
        b.setOnFocusChangeListener((v, on) -> settle(v, on));
        b.setOnClickListener(v -> {  // a short dip, then it springs back
            if (Motion.allowed()) { v.setScaleX(0.965f); v.setScaleY(0.94f); }
            settle(v, v.isFocused());
            action.run();
        });
        return b;
    }

    private static void settle(View v, boolean on) {
        v.animate().scaleX(on ? 1.03f : 1).scaleY(on ? 1.03f : 1).setDuration(on ? 260 : 180).setInterpolator(on ? new OvershootInterpolator(2.2f) : new DecelerateInterpolator()).start();
    }
    static int mix(int a, int b, float t) {
        int out = 0;
        for (int s = 0; s < 32; s += 8) { int x = a >>> s & 255, y = b >>> s & 255; out |= Math.round(x + (y - x) * t) << s; }
        return out;
    }

    /** A tab: a gold line under the open one, and a quiet panel when the gamepad is on it. */
    static final class Tab extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final float inset, line;
        private boolean open, on;
        Tab(float inset, float line) { this.inset = inset; this.line = line; }
        @Override public void draw(Canvas c) {
            android.graphics.Rect b = getBounds();
            paint.setColor(0x2EFFFFFF);
            if (on) c.drawRect(b.left, b.top + inset / 2, b.right, b.bottom - line, paint);
            paint.setColor(on ? QUARTZ : GOLD);
            if (open || on) c.drawRect(b.left + inset, b.bottom - line, b.right - inset, b.bottom, paint);
        }
        @Override public boolean isStateful() { return true; }
        @Override protected boolean onStateChange(int[] state) {
            open = on = false;
            for (int s : state) { open |= s == android.R.attr.state_selected; on |= s == android.R.attr.state_focused || s == android.R.attr.state_activated || s == android.R.attr.state_pressed; }
            invalidateSelf();
            return true;
        }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    static Path cut(float l, float t, float r, float b, float cut, Path shape) {
        shape.reset();
        shape.moveTo(l + cut, t);
        shape.lineTo(r, t);
        shape.lineTo(r, b - cut);
        shape.lineTo(r - cut, b);
        shape.lineTo(l, b);
        shape.lineTo(l, t + cut);
        shape.close();
        return shape;
    }

    /** A panel with two corners cut off, like a cut stone. It gets a bright edge when the gamepad is on it. */
    static final class Cut extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path shape = new Path();
        private final float cut, edge;
        private final int fill, active, line;
        private boolean on, pressed;
        private float lit;  // 0 quiet, 1 selected; it glides between them
        private long last;

        Cut(float cut, float edge, int fill, int active, int line) { this.cut = cut; this.edge = edge; this.fill = fill; this.active = active; this.line = line; }

        @Override public void draw(Canvas c) {
            float e = edge / 2, l = getBounds().left + e, t = getBounds().top + e, r = getBounds().right - e, b = getBounds().bottom - e;
            cut(l, t, r, b, cut, shape);
            float want = on || pressed ? 1 : 0;
            long now = SystemClock.uptimeMillis();
            float step = Motion.allowed() ? Math.min(40, now - last) / (want > lit ? 110f : 190f) : 1;
            last = now;
            lit = want > lit ? Math.min(want, lit + step) : Math.max(want, lit - step);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(mix(fill, active, lit));
            c.drawPath(shape, paint);
            if (lit > 0) {
                paint.setStyle(Paint.Style.STROKE);
                paint.setStrokeWidth(edge);
                paint.setColor(mix(line & 0xFFFFFF, line, lit));
                c.drawPath(shape, paint);
            }
            if (lit != want) invalidateSelf();
        }
        @Override public boolean isStateful() { return true; }
        @Override protected boolean onStateChange(int[] state) {
            boolean f = false, p = false;
            for (int s : state) { f |= s == android.R.attr.state_focused || s == android.R.attr.state_activated; p |= s == android.R.attr.state_pressed; }
            boolean changed = f != on || p != pressed;
            on = f;
            pressed = p;
            if (changed) { last = SystemClock.uptimeMillis(); invalidateSelf(); }
            return changed;
        }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
}
