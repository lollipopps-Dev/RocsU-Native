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
import android.graphics.Shader;
import android.graphics.Typeface;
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

/** The games as a row of covers. The chosen one is large and in the middle. Left and right glide along, a finger can swipe. */
class ShelfView extends View {
    interface Listener { void chosen(int k); void open(int k); }

    private final Listener listener;
    private List<Library.Entry> games = new ArrayList<>();
    private int chosen;
    private float place, speed, dip;  // place: which cover is in the middle, with parts of a cover while it glides
    private long last;
    private boolean gliding;

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Path shape = new Path(), facet = new Path();
    private final Matrix fit = new Matrix();
    private float width, height;  // of the large cover

    private final int slop, fling;
    private VelocityTracker finger;
    private float downX, downPlace;
    private boolean dragging;

    ShelfView(Context c, Listener l) {
        super(c);
        listener = l;
        setFocusable(true);
        setClickable(true);
        setDefaultFocusHighlightEnabled(false);
        slop = ViewConfiguration.get(c).getScaledTouchSlop();
        fling = Look.dp(c, 300);
    }

    void set(List<Library.Entry> all, int k) {
        games = all;
        chosen = Math.max(0, Math.min(all.size() - 1, k));
        place = chosen;
        speed = 0;
        say();
        invalidate();
    }
    int chosen() { return chosen; }
    void changed() { say(); invalidate(); }  // a name or a picture arrived

    private void say() { setContentDescription(games.isEmpty() ? "" : games.get(chosen).title + ", " + (chosen + 1) + " of " + games.size()); }
    private void choose(int k) {
        k = Math.max(0, Math.min(games.size() - 1, k));
        if (k != chosen) { chosen = k; say(); listener.chosen(k); }
        if (!Motion.allowed()) { place = k; speed = 0; }
        glide();
    }
    private void glide() { if (!gliding) { gliding = true; last = 0; } invalidate(); }

    // --- drawing -------------------------------------------------------------------------------------

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        height = Math.min(h * 0.86f, w * (w > h * 1.6f ? 0.46f : 0.74f) * 9 / 16);
        width = height * 16 / 9;
    }

    @Override protected void onDraw(Canvas c) {
        long now = getDrawingTime();
        if (gliding && !dragging) {
            float left = last == 0 ? 0.008f : Math.min(0.05f, (now - last) / 1000f);
            for (; left > 0; left -= 1 / 240f) {  // a spring, just short of swinging over
                float h = Math.min(left, 1 / 240f);
                speed += (260 * (chosen - place) - 30 * speed) * h;
                place += speed * h;
                dip -= dip * 14 * h;
            }
            if (Math.abs(chosen - place) < 0.0008f && Math.abs(speed) < 0.01f && dip < 0.004f) { place = chosen; speed = 0; dip = 0; gliding = false; }
        }
        last = now;
        int middle = Math.round(place);
        for (int far = 4; far >= 0; far--) {  // the middle one last, so it lies on top
            if (middle - far >= 0) cover(c, middle - far);
            if (far > 0 && middle + far < games.size()) cover(c, middle + far);
        }
        if (gliding) postInvalidateOnAnimation();
    }

    private void cover(Canvas c, int k) {
        Library.Entry g = games.get(k);
        float away = k - place, far = Math.abs(away), near = Math.max(0, 1 - far), scale = 0.66f + 0.34f * near * near * (3 - 2 * near);
        if (k == chosen) scale *= 1 - 0.05f * dip;
        float x = getWidth() / 2f + Math.signum(away) * (Math.min(far, 1) * width * 0.87f + Math.max(0, far - 1) * width * 0.71f);
        if (x + width / 2 < 0 || x - width / 2 > getWidth()) return;
        c.save();
        c.translate(x, getHeight() / 2f);
        c.scale(scale, scale);
        float w = width / 2, h = height / 2, cut = height * 0.09f;
        outline(w, h, cut);
        paint.setStyle(Paint.Style.FILL);
        if (g.cover != null && g.wide) {
            picture(g.cover, -w, -h, width, height);
            c.drawPath(shape, paint);
        } else {
            stone(c, g, w, h);
            if (g.cover != null) {
                paint.setColor(0xFFFFFFFF);  // not the see-through one from the stone
                float s = height * 0.62f;
                c.drawBitmap(g.cover, null, new android.graphics.RectF(-s / 2, -s / 2, s / 2, s / 2), paint);
            } else name(c, g);
        }
        paint.setShader(null);
        if (near < 1) {  // the others step back into the dark
            paint.setColor(Math.round(120 * (1 - near)) << 24 | 0x0B1033);
            c.drawPath(shape, paint);
        }
        paint.setStyle(Paint.Style.STROKE);
        boolean lit = isFocused() && !isInTouchMode();
        paint.setStrokeWidth(Look.dp(getContext(), 1) + Look.dp(getContext(), lit ? 3 : 1) * near);
        paint.setColor(Look.mix(0x40FFFFFF, lit ? Look.GOLD : 0xB3FFFFFF, near));
        c.drawPath(shape, paint);
        c.restore();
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
    private void picture(Bitmap b, float x, float y, float w, float h) {
        BitmapShader s = new BitmapShader(b, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
        float zoom = Math.max(w / b.getWidth(), h / b.getHeight());
        fit.setScale(zoom, zoom);
        fit.postTranslate(x + (w - b.getWidth() * zoom) / 2, y + (h - b.getHeight() * zoom) / 2);
        s.setLocalMatrix(fit);
        paint.setShader(s);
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
        t.setTypeface(Typeface.create(Typeface.SANS_SERIF, 700, false));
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
        float step = width * 0.87f;
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: downX = e.getX(); downPlace = place; dragging = false; break;
            case MotionEvent.ACTION_MOVE: drag(e.getX(), step); break;
            case MotionEvent.ACTION_UP:
                drag(e.getX(), step);
                if (dragging) {
                    finger.computeCurrentVelocity(1000);
                    float v = finger.getXVelocity();
                    dragging = false;
                    speed = -v / step;
                    choose(Math.round(place + (Math.abs(v) > fling ? -v / step * 0.16f : 0)));
                } else {
                    float side = (e.getX() - getWidth() / 2f) / step;
                    int k = chosen + Math.round(side);
                    if (k == chosen) performClick(); else if (k >= 0 && k < games.size()) choose(k);
                }
                letGo();
                break;
            case MotionEvent.ACTION_CANCEL: dragging = false; choose(Math.round(place)); letGo(); break;
        }
        return true;
    }
    private void drag(float x, float step) {
        if (!dragging && Math.abs(x - downX) > slop) { dragging = true; downX += Math.signum(x - downX) * slop; downPlace = place; }
        if (!dragging) return;
        float p = downPlace + (downX - x) / step, end = games.size() - 1;
        place = p < 0 ? p * 0.3f : p > end ? end + (p - end) * 0.3f : p;  // the ends pull back
        invalidate();
    }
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
