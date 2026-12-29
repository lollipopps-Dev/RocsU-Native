package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.View;
import android.widget.FrameLayout;
import java.util.Random;

/**
 * The background: layers of lapis with flecks of gold along the seams. The layers slide past each other like slow
 * water, near ones more than far ones, and gold dust floats over them. A layer is drawn once and then only moved.
 */
class BackdropView extends FrameLayout {
    private static final int[] LAYERS = {0xFF24358A, 0xFF1F2E7B, 0xFF1A2769, 0xFF162158, 0xFF121B49};
    private final Layer[] layers = new Layer[LAYERS.length - 1];
    private final Dust dust;
    private final View tint;  // the chosen game's colour, very soft
    private int tinted;
    private float x, y, speedX, speedY;  // where the last pushes moved the layers to

    BackdropView(Context c) {
        super(c);
        setBackgroundColor(LAYERS[0]);
        setClipChildren(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        for (int n = 1; n < LAYERS.length; n++) addView(layers[n - 1] = new Layer(c, n));
        addView(tint = new View(c));
        tint.setAlpha(0.42f);
        addView(dust = new Dust(c));
    }

    /** 0: none. Dark enough to read on, whatever the picture is. */
    void tint(int color) {
        float[] hsv = new float[3];
        android.graphics.Color.colorToHSV(color, hsv);
        hsv[1] = Math.min(0.85f, hsv[1] * 1.5f);
        hsv[2] = 0.30f;
        int to = color == 0 ? 0 : android.graphics.Color.HSVToColor(hsv);
        if (to == tinted) return;
        android.animation.ValueAnimator a = android.animation.ValueAnimator.ofArgb(tinted, to);
        tinted = to;
        a.setDuration(Motion.allowed() ? 500 : 0);
        a.addUpdateListener(v -> { if (tinted == to) tint.setBackgroundColor((int) v.getAnimatedValue()); });
        a.start();
    }
    void push(float px, float py) { speedX += px * 5; speedY += py * 5; }
    void burst(float px, float py, float size) { dust.burst(px, py, size); }
    boolean busy() { return Math.abs(speedX) + Math.abs(speedY) + Math.abs(x) + Math.abs(y) > 0.01f || dust.sparks > 0; }

    void tick(float time, float dt) {
        speedX += (-26 * x - 7 * speedX) * dt;
        speedY += (-26 * y - 7 * speedY) * dt;
        x += speedX * dt;
        y += speedY * dt;
        float w = getWidth(), h = getHeight();
        for (int n = 0; n < layers.length; n++) {
            float near = (n + 1f) / layers.length;
            double slow = time * (0.24 + 0.06 * n);
            layers[n].setTranslationX(w * ((float) Math.sin(slow + n * 1.7) * 0.055f * (0.5f + near) + x * 0.022f * near));
            layers[n].setTranslationY(h * ((float) Math.sin(slow * 1.31 + n * 2.3) * 0.042f * (0.5f + near) + y * 0.030f * near));
        }
        dust.tick(time, dt, x, y);
    }

    private static class Layer extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final int n;
        Layer(Context c, int n) { super(c); this.n = n; }
        @Override public boolean hasOverlappingRendering() { return false; }

        @Override protected void onDraw(Canvas c) {
            // Wider and higher than the screen, so that moving it never shows an end.
            float w = getWidth(), h = getHeight(), unit = Math.max(w, h);
            Random r = new Random(11 + 97 * n);  // always the same stone
            final int steps = 9, extra = 2, points = steps + 2 * extra + 1;
            float[] seam = new float[points];
            for (int k = 0; k < points; k++) seam[k] = h * (0.27f * n - 0.12f) + (0.5f - (k - extra) / (float) steps) * h * 0.55f + (r.nextFloat() - 0.5f) * h * 0.09f;
            Path layer = new Path();
            layer.moveTo(-w * extra / steps, h * 1.3f);
            for (int k = 0; k < points; k++) layer.lineTo(w * (k - extra) / steps, seam[k]);
            layer.lineTo(w * (steps + extra) / steps, h * 1.3f);
            layer.close();
            paint.setColor(LAYERS[n]);
            c.drawPath(layer, paint);
            for (int k = 0; k < 32; k++) {
                float x = r.nextFloat() * (points - 1);
                int at = Math.min(points - 2, (int) x);
                float y = seam[at] + (seam[at + 1] - seam[at]) * (x - at) + (float) r.nextGaussian() * h * 0.022f, size = unit * (0.0008f + r.nextFloat() * r.nextFloat() * 0.0030f);
                float px = w * (x - extra) / steps;
                paint.setColor(Look.GOLD);
                paint.setAlpha((60 + r.nextInt(130)) / (px > w * 0.42f ? 3 : 1));  // quieter behind the words
                Path fleck = new Path();
                fleck.moveTo(px - size, y);
                fleck.lineTo(px + size * 0.3f, y - size * (0.6f + r.nextFloat()));
                fleck.lineTo(px + size * 1.4f, y + size * 0.4f);
                fleck.lineTo(px, y + size);
                fleck.close();
                c.drawPath(fleck, paint);
            }
        }
    }

    /** Specks that float up and glitter, and the sparks when a stone is finished. */
    private static class Dust extends View {
        private static final int COUNT = 34, SPARKS = 46;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final float[] at = new float[COUNT * 4], spark = new float[SPARKS * 5];
        private final Path diamond = new Path();
        private float time, px, py;
        int sparks;
        private float age;

        Dust(Context c) {
            super(c);
            Random r = new Random(23);
            for (int k = 0; k < at.length; k++) at[k] = r.nextFloat();
            diamond.moveTo(0, -1);
            diamond.lineTo(0.7f, 0);
            diamond.lineTo(0, 1);
            diamond.lineTo(-0.7f, 0);
            diamond.close();
            paint.setColor(Look.GOLD);
        }
        void tick(float t, float dt, float x, float y) {
            time = t;
            px = x;
            py = y;
            if (sparks > 0 && (age += dt) > 1.5f) sparks = 0;
            invalidate();
        }
        void burst(float x, float y, float size) {
            Random r = new Random();
            for (int k = 0; k < SPARKS; k++) {
                double way = r.nextFloat() * 2 * Math.PI;
                float speed = size * (0.5f + r.nextFloat() * 1.1f);
                spark[5 * k] = x + (float) Math.cos(way) * size * 0.3f;
                spark[5 * k + 1] = y + (float) Math.sin(way) * size * 0.3f;
                spark[5 * k + 2] = (float) Math.cos(way) * speed;
                spark[5 * k + 3] = (float) Math.sin(way) * speed;
                spark[5 * k + 4] = 0.5f + r.nextFloat();
            }
            sparks = SPARKS;
            age = 0;
        }
        private void speck(Canvas c, float x, float y, float size, float turn, float alpha) {
            if (alpha <= 0.01f) return;
            paint.setAlpha((int) (255 * Math.min(1, alpha)));
            c.save();
            c.translate(x, y);
            c.rotate(turn);
            c.scale(size, size);
            c.drawPath(diamond, paint);
            c.restore();
        }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight(), unit = Math.max(w, h);
            for (int k = 0; k < COUNT; k++) {
                float near = 0.35f + 0.65f * at[4 * k + 2], phase = at[4 * k + 3] * 6.283f;
                float y = 1 - fraction(at[4 * k + 1] + time * 0.014f * near), x = fraction(at[4 * k] + 0.02f * (float) Math.sin(time * 0.3 + phase) + time * 0.004f * near);
                float edge = Math.min(1, Math.min(Math.min(x, 1 - x), Math.min(y, 1 - y)) * 14);  // fade in and out at the sides
                float glitter = 0.5f + 0.5f * (float) Math.sin(time * (0.9 + near) + phase * 3);
                speck(c, x * w + px * w * 0.035f * near, y * h + py * h * 0.05f * near, unit * 0.0034f * near, time * 14 * near + phase * 57,
                        edge * (0.12f + 0.75f * glitter * glitter) * (x > 0.42f ? 0.32f : 1));
            }
            if (sparks == 0) return;
            float gone = (float) (1 - Math.exp(-2.4 * age)) / 2.4f;
            for (int k = 0; k < sparks; k++)
                speck(c, spark[5 * k] + spark[5 * k + 2] * gone, spark[5 * k + 1] + spark[5 * k + 3] * gone + h * 0.10f * age * age,
                        unit * 0.0042f * spark[5 * k + 4], age * 260 * spark[5 * k + 4] + k * 40, 1 - age / 1.5f);
        }
        private static float fraction(float v) { return v - (float) Math.floor(v); }
    }
}
