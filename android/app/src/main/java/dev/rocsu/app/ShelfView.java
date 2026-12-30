package dev.rocsu.app;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityNodeInfo;
import java.util.ArrayList;
import java.util.List;
import java.util.Random;

/**
 * The games as covers, in two layouts: a shelf (the chosen one large and on the left) and a grid with names. When the
 * layout changes, every cover flies to its new place. A gamepad, a finger and TalkBack can all move through it.
 */
class ShelfView extends View {
    interface Listener {
        void chosen(int k);
        void open(int k);
        void placed(int left, int top, int width);  // where the shelf leaves room for words
    }

    private final Listener listener;
    private List<Library.Entry> games = new ArrayList<>();
    private int chosen;
    private float place, speed, dip;  // place: which cover is in the middle, with parts of a cover while it glides
    private long last;
    private boolean gliding;

    private boolean grid;
    private float blend, scroll, wanted;  // blend: 0 shelf, 1 grid. scroll: how far down the grid is
    private int columns = 4;
    private boolean beside;  // the words are next to the chosen cover, not under it
    private float floor;     // where the covers stand
    private static final float SMALL = 0.58f;
    private float cell, line, side, gap;   // one cover's width and one row's height in the grid

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Path shape = new Path(), facet = new Path();
    private final Matrix fit = new Matrix();
    private final TextPaint words = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private float width, height, label;  // of the large cover; and the room for a name in the grid

    private final int slop, fling;
    private VelocityTracker finger;
    private float downX, downY, downPlace, downScroll;
    private boolean dragging, flung;

    ShelfView(Context c, Listener l) {
        super(c);
        listener = l;
        setFocusable(true);
        setClickable(true);
        setDefaultFocusHighlightEnabled(false);
        setVerticalFadingEdgeEnabled(true);
        setFadingEdgeLength(Look.dp(c, 26));
        slop = ViewConfiguration.get(c).getScaledTouchSlop();
        fling = Look.dp(c, 300);
    }

    void set(List<Library.Entry> all, int k) {
        games = all;
        chosen = Math.max(0, Math.min(all.size() - 1, k));
        place = chosen;
        speed = 0;
        scroll = wanted = rowScroll();
        say();
        invalidate();
    }
    boolean isGrid() { return grid; }
    void grid(boolean on, boolean fly) {
        if (on == grid && fly) return;
        grid = on;
        wanted = rowScroll();
        if (on && blend == 0) scroll = wanted;
        if (!fly || !Motion.allowed()) blend = on ? 1 : 0;
        glide();
    }
    int chosen() { return chosen; }
    void changed() { say(); invalidate(); }  // a name or a picture arrived

    private void say() { setContentDescription(games.isEmpty() ? "" : games.get(chosen).title + ", " + (chosen + 1) + " of " + games.size()); }
    private void choose(int k) {
        k = Math.max(0, Math.min(games.size() - 1, k));
        if (k != chosen) { chosen = k; say(); listener.chosen(k); }
        wanted = rowScroll();
        if (!Motion.allowed()) { place = k; speed = 0; scroll = wanted; }
        glide();
    }
    private float most() { return Math.max(0, (games.size() + columns - 1) / columns * line - gap + 2 * side - getHeight()); }
    /** The grid scrolls so that the chosen row is near the middle. */
    private float rowScroll() { return Math.max(0, Math.min(most(), (chosen / columns + 0.5f) * line + side - getHeight() / 2f)); }
    private void glide() { if (!gliding) { gliding = true; last = 0; } invalidate(); }

    // The grid fades out at the top and bottom instead of ending in a hard line.
    @Override protected float getTopFadingEdgeStrength() { return blend * Math.max(0, Math.min(1, scroll / getVerticalFadingEdgeLength())); }
    @Override protected float getBottomFadingEdgeStrength() { return blend * Math.max(0, Math.min(1, (most() - scroll) / getVerticalFadingEdgeLength())); }

    // --- drawing -------------------------------------------------------------------------------------

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { sizes(w, h); }
    private void sizes(int w, int h) {
        if (w == 0) return;
        side = Look.dp(getContext(), 24);
        gap = Look.dp(getContext(), 14);
        beside = w > h * 1.3f;
        int words = beside ? 0 : Look.dp(getContext(), 92);
        height = Math.min((h - words) * 0.90f, w * (beside ? 0.45f : 0.76f) * 9 / 16);
        width = height * 16 / 9;
        floor = (h - words + height) / 2;
        if (beside) listener.placed(Math.round(side + width + gap), Math.round(floor - height), Math.round(w - 2 * side - width - gap));
        else listener.placed(Math.round(side), Math.round(floor + Look.dp(getContext(), 12)), Math.round(w - 2 * side));
        int dp = Math.round(w / getResources().getDisplayMetrics().density);
        columns = dp >= 700 ? 4 : dp >= 540 ? 3 : 2;
        cell = (w - 2 * side - (columns - 1) * gap) / columns;
        label = Look.dp(getContext(), 32);
        line = cell * 9 / 16 + label + gap * 0.7f;
        wanted = rowScroll();
        if (!gliding) scroll = wanted;
    }

    @Override protected void onDraw(Canvas c) {
        long now = getDrawingTime();
        if (gliding) {
            float left = last == 0 ? 0.008f : Math.min(0.05f, (now - last) / 1000f), t = left;
            for (; left > 0 && !dragging; left -= 1 / 240f) {  // a spring, just short of swinging over
                float h = Math.min(left, 1 / 240f);
                speed += (260 * (chosen - place) - 30 * speed) * h;
                place += speed * h;
            }
            dip *= Math.exp(-14 * t);
            float to = grid ? 1 : 0;
            blend = Math.abs(to - blend) < 0.002f ? to : to + (blend - to) * (float) Math.exp(-9.5 * t);
            if (!dragging) scroll = Math.abs(wanted - scroll) < 0.4f ? wanted : wanted + (scroll - wanted) * (float) Math.exp(-(flung ? 4.5 : 12) * t);
            if (Math.abs(chosen - place) < 0.0008f && Math.abs(speed) < 0.01f && dip < 0.004f && blend == to && scroll == wanted) { place = chosen; speed = 0; dip = 0; gliding = false; flung = false; }
        }
        last = now;
        c.save();
        if (blend > 0) c.clipRect(0, 0, getWidth(), getHeight());  // the grid scrolls away under the bar
        int middle = Math.round(place);
        for (int k = 0; k < games.size(); k++) if (k != chosen && k != middle) cover(c, k);
        if (middle != chosen && middle >= 0 && middle < games.size()) cover(c, middle);
        if (!games.isEmpty()) cover(c, chosen);  // the large one last, so it lies on top
        c.restore();
        if (gliding) postInvalidateOnAnimation();
    }

    /** On the shelf: 1 for the chosen cover, less for the others, and in between while they glide. */
    private float size(int k) { float t = Math.max(0, 1 - Math.abs(k - place)); return SMALL + (1 - SMALL) * t; }
    private float left(int k) {
        float away = k - place, step = width * SMALL + gap;
        return away <= 0 ? side + away * step : side + Math.min(away, 1) * (width + gap) + Math.max(0, away - 1) * step;
    }

    private void cover(Canvas c, int k) {
        Library.Entry g = games.get(k);
        // where it is on the shelf, where in the grid, and where between the two
        float size = size(k), near = (size - SMALL) / (1 - SMALL);
        float x = left(k) + width * size / 2, y = floor - height * size / 2;
        boolean on = k == chosen, lit = isFocused() && !isInTouchMode();
        float gx = side + cell / 2 + k % columns * (cell + gap), gy = side + cell * 9 / 32 + k / columns * line - scroll, small = cell / width * (on && lit ? 1.05f : 1);
        x += (gx - x) * blend;
        y += (gy - y) * blend;
        float scale = size + (small - size) * blend;
        near += (1 - near) * blend;
        if (on) scale *= 1 - 0.05f * dip;
        float hw = width * scale / 2, hh = height * scale / 2;
        if (x + hw < 0 || x - hw > getWidth() || y + hh + label < 0 || y - hh > getHeight()) return;
        c.save();
        c.translate(x, y);
        c.scale(scale, scale);
        float w = width / 2, h = height / 2;
        outline(w, h, height * 0.09f);
        paint.setStyle(Paint.Style.FILL);
        if (g.cover != null && g.wide) {
            picture(g);
            c.drawPath(shape, paint);
        } else {
            stone(c, g, w, h);
            if (g.cover != null) {
                float s = height * 0.62f;
                paint.setColor(0xFFFFFFFF);  // not the see-through one from the stone
                c.drawBitmap(g.cover, null, new RectF(-s / 2, -s / 2, s / 2, s / 2), paint);
            } else name(c, g);
        }
        paint.setShader(null);
        if (near < 1) {  // the others step back into the dark
            paint.setColor(Math.round(70 * (1 - near)) << 24 | 0x0B1033);
            c.drawPath(shape, paint);
        }
        float bright = near * (1 - blend) + (on ? blend : 0), thin = Look.dp(getContext(), 1);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth((thin + thin * (lit ? 3 : 1) * bright) / (1 + (scale - 1) * blend));
        paint.setColor(Look.mix(0x40FFFFFF, lit ? Look.GOLD : 0xB3FFFFFF, bright));
        c.drawPath(shape, paint);
        c.restore();
        if (blend > 0.3f) under(c, g, x - cell / 2, y + hh, on && lit, (blend - 0.3f) / 0.7f);
    }

    /** In the grid: a gem that tells the state, and the name. */
    private void under(Canvas c, Library.Entry g, float x, float y, boolean lit, float seen) {
        float u = Look.dp(getContext(), 1), my = y + 19 * u, r = 5.5f * u, mx = x + r;
        int color = !g.loaded ? 0x66C2CBF0 : !g.supported() ? 0xFF8791BD : g.built ? g.gem == null ? Look.TURQUOISE : g.gem.color() : Look.GOLD;
        paint.setStyle(g.loaded && g.supported() && g.built ? Paint.Style.FILL : Paint.Style.STROKE);  // not by colour alone: only a finished stone is filled
        paint.setStrokeWidth(1.6f * u);
        paint.setColor(color);
        paint.setAlpha(Math.round((color >>> 24) * seen));
        facet.reset();
        facet.moveTo(mx, my - r); facet.lineTo(mx + r * 0.85f, my); facet.lineTo(mx, my + r); facet.lineTo(mx - r * 0.85f, my);
        facet.close();
        c.drawPath(facet, paint);
        words.setTypeface(Look.font(getContext(), 500));
        words.setTextSize(15 * getResources().getDisplayMetrics().scaledDensity);
        words.setColor(lit ? Look.GOLD : Look.QUARTZ);
        words.setAlpha(Math.round(255 * seen));
        CharSequence s = TextUtils.ellipsize(g.title, words, cell - 18 * u, TextUtils.TruncateAt.END);
        c.drawText(s, 0, s.length(), x + 17 * u, my + words.getTextSize() * 0.35f, words);
    }

    /** The same cut corners as the buttons. */
    private void outline(float w, float h, float cut) {
        shape.reset();
        shape.moveTo(-w + cut, -h);
        shape.lineTo(w, -h);
        shape.lineTo(w, h - cut);
        shape.lineTo(w - cut, h);
        shape.lineTo(-w, h);
        shape.lineTo(-w, -h + cut);
        shape.close();
    }
    private void picture(Library.Entry g) {
        Bitmap b = g.cover;
        if (g.shader == null) g.shader = new BitmapShader(b, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
        float zoom = Math.max(width / b.getWidth(), height / b.getHeight());
        fit.setScale(zoom, zoom);
        fit.postTranslate(-b.getWidth() * zoom / 2, -b.getHeight() * zoom / 2);
        g.shader.setLocalMatrix(fit);
        paint.setShader(g.shader);
        paint.setColor(0xFFFFFFFF);
    }

    /** No picture in the dump: a cut stone face, always the same for the same game. */
    private void stone(Canvas c, Library.Entry g, float w, float h) {
        Random r = new Random(g.source.getName().hashCode() * 31L + 7);
        float hue = 205 + r.nextFloat() * 95;
        paint.setColor(0xFFFFFFFF);
        paint.setShader(new LinearGradient(-w, -h, w, h, Color.HSVToColor(new float[] {hue, .62f, .62f}), Color.HSVToColor(new float[] {hue + 18, .78f, .30f}), Shader.TileMode.CLAMP));
        c.drawPath(shape, paint);
        paint.setShader(null);
        c.save();
        c.clipPath(shape);
        float px = (r.nextFloat() - 0.5f) * w, py = (r.nextFloat() - 0.5f) * h;
        float[] x = {-w, -w * 0.2f, w * 0.5f, w, w, w * 0.3f, -w * 0.4f, -w}, y = {-h, -h, -h, -h * 0.3f, h, h, h, h * 0.2f};
        for (int k = 0; k < 8; k++) {
            facet.reset();
            facet.moveTo(px, py);
            facet.lineTo(x[k], y[k]);
            facet.lineTo(x[(k + 1) % 8], y[(k + 1) % 8]);
            facet.close();
            boolean light = r.nextBoolean();
            paint.setColor((8 + r.nextInt(30)) << 24 | (light ? 0xFFFFFF : 0x000022));
            c.drawPath(facet, paint);
        }
        c.restore();
    }
    private void name(Canvas c, Library.Entry g) {
        TextPaint t = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        t.setColor(Look.QUARTZ);
        t.setTextSize(height * 0.115f);
        t.setTypeface(Look.font(getContext(), 700));
        int room = Math.round(width * 0.78f);
        StaticLayout l = StaticLayout.Builder.obtain(g.title, 0, g.title.length(), t, room).setAlignment(Layout.Alignment.ALIGN_CENTER).setMaxLines(3).setEllipsize(TextUtils.TruncateAt.END).build();
        c.save();
        c.translate(-room / 2f, -l.getHeight() / 2f);
        l.draw(c);
        c.restore();
    }

    // --- buttons and fingers ---------------------------------------------------------------------------

    @Override protected void onFocusChanged(boolean on, int direction, android.graphics.Rect from) { super.onFocusChanged(on, direction, from); invalidate(); }

    @Override public boolean onKeyDown(int key, KeyEvent e) {
        if (key == KeyEvent.KEYCODE_DPAD_LEFT) { choose(chosen - 1); return true; }
        if (key == KeyEvent.KEYCODE_DPAD_RIGHT) { choose(chosen + 1); return true; }
        if (grid && key == KeyEvent.KEYCODE_DPAD_UP && chosen >= columns) { choose(chosen - columns); return true; }  // from the top row up to the bar
        if (grid && key == KeyEvent.KEYCODE_DPAD_DOWN) { if (chosen / columns < (games.size() - 1) / columns) choose(chosen + columns); return true; }
        return super.onKeyDown(key, e);
    }
    /** "Select" on a gamepad, and TalkBack's double tap. */
    @Override public boolean performClick() {
        super.performClick();
        if (games.isEmpty()) return false;
        if (Motion.allowed()) { dip = 1; glide(); }
        listener.open(chosen);
        return true;
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (games.isEmpty()) return false;
        if (finger == null) finger = VelocityTracker.obtain();
        finger.addMovement(e);
        float step = width * SMALL + gap;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: downX = e.getX(); downY = e.getY(); downPlace = place; downScroll = scroll; dragging = false; if (grid) wanted = scroll; break;
            case MotionEvent.ACTION_MOVE: drag(e, step); break;
            case MotionEvent.ACTION_UP:
                drag(e, step);
                finger.computeCurrentVelocity(1000);
                if (dragging && grid) {
                    dragging = false;
                    flung = true;
                    wanted = Math.max(0, Math.min(most(), scroll - finger.getYVelocity() * 0.22f));
                    glide();
                } else if (dragging) {
                    float v = finger.getXVelocity();
                    dragging = false;
                    speed = -v / step;
                    choose(Math.round(place + (Math.abs(v) > fling ? -v / step * 0.16f : 0)));
                } else if (grid) {
                    int col = (int) ((e.getX() - side + gap / 2) / (cell + gap)), row = (int) Math.floor((e.getY() + scroll - side) / line), k = row * columns + col;
                    if (col >= 0 && col < columns && row >= 0 && k < games.size()) {
                        float stay = scroll;
                        choose(k);
                        wanted = stay;  // do not move away under the finger
                        performClick();
                    }
                } else {
                    for (int k = 0; k < games.size(); k++) {
                        float x = e.getX() - left(k), y = floor - e.getY();
                        if (x < 0 || x > width * size(k) || y < 0 || y > height * size(k)) continue;
                        if (k == chosen) performClick(); else choose(k);
                        break;
                    }
                }
                letGo();
                break;
            case MotionEvent.ACTION_CANCEL: dragging = false; if (!grid) choose(Math.round(place)); letGo(); break;
        }
        return true;
    }
    private void drag(MotionEvent e, float step) {
        float way = grid ? e.getY() - downY : e.getX() - downX;
        if (!dragging && Math.abs(way) > slop) {
            dragging = true;
            if (grid) downY += Math.signum(way) * slop; else downX += Math.signum(way) * slop;
        }
        if (!dragging) return;
        if (grid) scroll = wanted = pulled(downScroll + downY - e.getY(), most());
        else place = pulled(downPlace + (downX - e.getX()) / step, games.size() - 1);
        invalidate();
    }
    /** The ends pull back. */
    private static float pulled(float p, float end) { return p < 0 ? p * 0.3f : p > end ? end + (p - end) * 0.3f : p; }
    private void letGo() { finger.recycle(); finger = null; }

    // TalkBack: one thing you can move forwards and backwards through
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo i) {
        super.onInitializeAccessibilityNodeInfo(i);
        i.setScrollable(games.size() > 1);
        if (chosen < games.size() - 1) i.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
        if (chosen > 0) i.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
    }
    @Override public boolean performAccessibilityAction(int action, android.os.Bundle b) {
        if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) { choose(chosen + 1); return true; }
        if (action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) { choose(chosen - 1); return true; }
        return super.performAccessibilityAction(action, b);
    }
}
