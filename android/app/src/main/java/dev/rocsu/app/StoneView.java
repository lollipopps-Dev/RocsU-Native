package dev.rocsu.app;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.view.View;
import android.view.animation.DecelerateInterpolator;
import java.util.Random;

/**
 * A game's stone. Shape and colour come from the program's fingerprint, so every game has its own, without using any of its art.
 * Rough rock: not built. Being cut: building, and the cut part is the real progress. Finished gem: ready to run.
 */
class StoneView extends View {
    // Hue and saturation of ruby, garnet, topaz, peridot, emerald, aquamarine, amethyst, tourmaline
    private static final float[][] GEMS = {{352, .78f}, {14, .80f}, {40, .82f}, {82, .66f}, {156, .74f}, {186, .62f}, {276, .60f}, {322, .68f}};

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private float hue = 226, saturation = .22f, shown, light;
    private int sides = 8;
    private float narrow = 1;
    private float[] rough;  // how far each corner is from its place
    private int[] order;    // when each facet is cut
    private float[] grain;
    private ValueAnimator cutting, glint;

    StoneView(Context c) {
        super(c);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);  // the text next to it says the same
        shape("");
    }

    private void shape(String fingerprint) {
        Random r = new Random(fingerprint.hashCode() * 31L + 5);
        if (!fingerprint.isEmpty()) {
            float[] gem = GEMS[r.nextInt(GEMS.length)];
            hue = gem[0];
            saturation = gem[1];
            sides = new int[] {6, 8, 8, 10}[r.nextInt(4)];
            narrow = 0.80f + r.nextFloat() * 0.20f;
        }
        rough = new float[sides * 6];
        for (int k = 0; k < rough.length; k++) rough[k] = (r.nextFloat() - 0.5f) * (k < sides * 2 ? 0.30f : 0.20f);
        int facets = sides * 4 + 1;
        order = new int[facets];
        grain = new float[facets];
        for (int k = 0; k < facets; k++) { order[k] = k; grain[k] = r.nextFloat(); }
        for (int k = facets - 1; k > 0; k--) { int j = r.nextInt(k + 1), t = order[k]; order[k] = order[j]; order[j] = t; }
    }

    /** An empty fingerprint is the plain rock for "no game". */
    void set(String fingerprint, float cut) {
        shape(fingerprint);
        if (cutting != null) cutting.cancel();
        shown = cut;
        invalidate();
    }

    /** Moves on to `cut` (0 rough, 1 finished). */
    void cutTo(float cut) {
        if (cutting != null) cutting.cancel();
        cutting = ValueAnimator.ofFloat(shown, cut);
        cutting.setDuration(260);
        cutting.addUpdateListener(a -> { shown = (float) a.getAnimatedValue(); invalidate(); });
        cutting.start();
    }

    /** One turn of light over the finished stone. */
    void shine() {
        if (glint != null) glint.cancel();
        glint = ValueAnimator.ofFloat(0, 1);
        glint.setDuration(1600);
        glint.setInterpolator(new DecelerateInterpolator(2));
        glint.addUpdateListener(a -> { light = (float) a.getAnimatedValue(); invalidate(); });
        glint.start();
    }

    @Override protected void onDetachedFromWindow() {
        if (cutting != null) cutting.cancel();
        if (glint != null) glint.cancel();
        super.onDetachedFromWindow();
    }

    private float x(int ring, int k) { return point(ring, k, true); }
    private float y(int ring, int k) { return point(ring, k, false); }
    // Ring 0 is the outside, 1 the middle (turned half a step), 2 the flat top.
    private float point(int ring, int k, boolean wantX) {
        k = Math.floorMod(k, sides);
        double angle = 2 * Math.PI * (k + (ring == 1 ? 0.5 : 0) + 0.5) / sides - Math.PI / 2;
        float radius = ring == 0 ? 1 : ring == 1 ? 0.76f : 0.47f, left = 1 - shown;
        int at = (ring * sides + k) * 2;
        double v = wantX ? Math.cos(angle) * radius * narrow : Math.sin(angle) * radius;
        return (float) v * (1 - 0.06f * left) + rough[at + (wantX ? 0 : 1)] * left;
    }

    @Override protected void onDraw(Canvas c) {
        float size = Math.min(getWidth(), getHeight()) * 0.43f, cx = getWidth() / 2f, cy = getHeight() / 2f;
        if (size <= 0) return;
        if (shown > 0) {  // a cut stone throws some colour around it
            int glow = Color.HSVToColor((int) (95 * shown), new float[] {hue, saturation, 1});
            paint.setShader(new RadialGradient(cx, cy, size * 1.16f, new int[] {glow, glow, glow & 0xFFFFFF}, new float[] {0, .55f, 1}, Shader.TileMode.CLAMP));
            c.drawCircle(cx, cy, size * 1.16f, paint);
            paint.setShader(null);
        }
        c.save();
        c.translate(cx, cy);
        int facet = 0;
        for (int k = 0; k < sides; k++) {
            face(c, size, facet++, 0.92f, new int[] {0, k, 0, k + 1, 1, k});
            face(c, size, facet++, 0.80f, new int[] {0, k, 1, k, 1, k - 1});
            face(c, size, facet++, 0.55f, new int[] {1, k, 2, k, 2, k + 1});
            face(c, size, facet++, 0.45f, new int[] {1, k - 1, 1, k, 2, k});
        }
        int[] top = new int[sides * 2];
        for (int k = 0; k < sides; k++) { top[2 * k] = 2; top[2 * k + 1] = k; }
        face(c, size, facet, 0, top);
        c.restore();
    }

    private void face(Canvas c, float size, int n, float slope, int[] corners) {
        path.rewind();
        float mx = 0, my = 0;
        int count = corners.length / 2;
        for (int k = 0; k < count; k++) {
            float px = x(corners[2 * k], corners[2 * k + 1]), py = y(corners[2 * k], corners[2 * k + 1]);
            mx += px / count;
            my += py / count;
            if (k == 0) path.moveTo(px * size, py * size); else path.lineTo(px * size, py * size);
        }
        path.close();
        // Light comes from the upper left; shine() sends it round once.
        double at = Math.toRadians(-125 + 360 * light);
        float length = (float) Math.max(0.001, Math.hypot(mx, my));
        float lit = slope == 0 ? 0.35f : (float) ((mx * Math.cos(at) + my * Math.sin(at)) / length) * slope;
        boolean isCut = shown >= 1 || order[n] < shown * order.length;
        float value, sat, h = hue;
        if (isCut) {
            value = 0.70f + 0.30f * lit + (grain[n] - 0.5f) * 0.20f;
            sat = saturation * (1 - 0.55f * Math.max(0, lit)) + (value < 0.6f ? 0.10f : 0);
            h = hue + (grain[n] - 0.5f) * 16;
        } else {
            value = 0.52f + 0.16f * lit + (grain[n] - 0.5f) * 0.08f;
            sat = 0.20f;
            h = 226;
        }
        int color = Color.HSVToColor(new float[] {(h + 360) % 360, clamp(sat), clamp(value)});
        paint.setColor(color);
        paint.setStyle(Paint.Style.FILL_AND_STROKE);  // the thin edge closes the gaps between facets
        paint.setStrokeWidth(1);
        c.drawPath(path, paint);
        if (!isCut) return;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(size * 0.006f);
        paint.setColor(0x50FFFFFF);
        c.drawPath(path, paint);
        paint.setStyle(Paint.Style.FILL);
    }
    private static float clamp(float v) { return Math.max(0, Math.min(1, v)); }
}
