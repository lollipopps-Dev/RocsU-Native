package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.view.View;
import java.util.Random;

/**
 * A game's stone. The shape comes from the program's fingerprint, the colour from the game's Gem, so every game has its own, without using any of its art.
 * Rough rock: not built. Being cut: building, and the cut part is the real progress. Finished gem: ready to run.
 * It is a real 3D shape. It sways by itself, and every button pushes it; springs bring it back.
 */
class StoneView extends View {
    // Rings of corners from front to back: flat top, middle, widest part, and the point behind
    private static final float[] RADIUS = {1, 0.76f, 0.47f, 0}, DEPTH = {0, 0.27f, 0.42f, -0.80f};
    private static final float LX = -0.54f, LY = -0.76f, LZ = 0.36f, HX = -0.33f, HY = -0.46f, HZ = 0.82f;  // the light, and where it glints

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final float[] hsv = new float[3];
    private String now = "";
    private Gem gem = Gem.AMBER;
    private float hue = Gem.AMBER.hue, saturation = Gem.AMBER.saturation, light = Gem.AMBER.light, shown, target;
    private int sides;
    private float narrow;
    private float[] rough;    // how far each corner is from its place
    private int[] order;      // when each facet is cut
    private float[] grain, flash;  // flash: 1 just cut, 0 normal, -1 still rough
    private int[][] facets;   // corner numbers
    private float[] corner;   // x, y, z of every corner, turned
    private Shader glow;
    private float glowSize;

    // Springs: value and speed. Yaw turns left and right, pitch up and down, roll like a wheel.
    private final float[] spring = new float[8];
    private static final int YAW = 0, PITCH = 1, ROLL = 2, SIZE = 3;
    private float spin, swayYaw, swayPitch, swayRoll, lift;

    StoneView(Context c) {
        super(c);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);  // the text next to it says the same
        shape("");
    }

    private void shape(String fingerprint) {
        now = fingerprint;
        Random r = new Random(fingerprint.hashCode() * 31L + 5);
        sides = 8;
        narrow = 1;
        if (!fingerprint.isEmpty()) {
            sides = new int[] {6, 8, 8, 10}[r.nextInt(4)];
            narrow = 0.80f + r.nextFloat() * 0.20f;
        }
        int corners = sides * 3 + 1, count = sides * 5 + 1;
        rough = new float[corners * 3];
        for (int k = 0; k < rough.length; k++) rough[k] = (r.nextFloat() - 0.5f) * (k < sides * 3 ? 0.26f : 0.20f);
        corner = new float[corners * 3];
        order = new int[count];
        grain = new float[count];
        flash = new float[count];
        for (int k = 0; k < count; k++) { order[k] = k; grain[k] = r.nextFloat(); }
        for (int k = count - 1; k > 0; k--) { int j = r.nextInt(k + 1), t = order[k]; order[k] = order[j]; order[j] = t; }
        facets = new int[count][];
        int n = 0;
        for (int k = 0; k < sides; k++) facets[n++] = new int[] {at(0, k), at(0, k + 1), sides * 3};  // behind first, so the front covers it
        for (int k = 0; k < sides; k++) {
            facets[n++] = new int[] {at(0, k), at(0, k + 1), at(1, k)};
            facets[n++] = new int[] {at(0, k), at(1, k), at(1, k - 1)};
            facets[n++] = new int[] {at(1, k), at(2, k), at(2, k + 1)};
            facets[n++] = new int[] {at(1, k - 1), at(1, k), at(2, k)};
        }
        int[] top = new int[sides];
        for (int k = 0; k < sides; k++) top[k] = at(2, k);
        facets[n] = top;
        glow = null;
    }
    private int at(int ring, int k) { return ring * sides + Math.floorMod(k, sides); }

    /** An empty fingerprint is the plain rock for "no game". No gem: gold, the app's own color. */
    void set(String fingerprint, float cut, Gem gem) {
        if (gem == null) gem = Gem.AMBER;
        if (gem != this.gem) {
            this.gem = gem;
            hue = gem.hue;
            saturation = gem.saturation;
            light = gem.light;
            glow = null;
            invalidate();
        }
        if (!fingerprint.equals(now)) {
            shape(fingerprint);
            shown = cut;
            if (Motion.allowed()) { spring[SIZE] = -0.22f; spring[4 + YAW] += 5; }  // the new one turns into view
        }
        cutTo(cut);
    }

    /** Moves on to `cut` (0 rough, 1 finished). */
    void cutTo(float cut) {
        target = cut;
        if (!Motion.allowed()) shown = cut;
        invalidate();
    }

    void push(float x, float y, float in, float turn) {
        spring[4 + YAW] += x * 5.2f;
        spring[4 + PITCH] += y * 4.6f;
        spring[4 + ROLL] += turn * 2.6f + x * 0.7f;
        spring[4 + SIZE] -= in * 1.5f;
    }
    /** One whole turn for a finished stone. */
    void celebrate() { spin = (float) (2 * Math.PI); spring[4 + SIZE] += 1.6f; }

    /** False when nothing moves any more. */
    boolean tick(float time, float dt, float pace) {
        for (float left = dt; left > 0; left -= 1 / 240f) {  // small steps keep the springs smooth at any refresh rate
            float h = Math.min(left, 1 / 240f);
            for (int k = 0; k < 4; k++) {
                spring[4 + k] += (-(k == SIZE ? 150 : 46) * spring[k] - (k == SIZE ? 11 : 5.2f) * spring[4 + k]) * h;
                spring[k] += spring[4 + k] * h;
            }
        }
        spin *= (float) Math.exp(-2.6 * dt);
        if (spin < 0.002f) spin = 0;
        shown += (target - shown) * (1 - (float) Math.exp(-7 * dt));
        if (Math.abs(target - shown) < 0.002f) shown = target;
        swayYaw = 0.20f * (float) Math.sin(time * 0.62);
        swayPitch = 0.13f * (float) Math.sin(time * 0.47 + 1);
        swayRoll = 0.05f * (float) Math.sin(time * 0.35 + 2);
        lift = 0.018f * (float) Math.sin(time * 0.9);
        float moving = spin + Math.abs(target - shown);
        for (float v : spring) moving += Math.abs(v);
        for (int k = 0; k < flash.length; k++) { if (flash[k] > 0) moving += flash[k] = Math.max(0, flash[k] - dt * 2.2f); }
        invalidate();
        return moving > 0.01f;
    }

    private void turnCorners() {
        float left = 1 - shown;
        double yaw = spring[YAW] + swayYaw + spin, pitch = spring[PITCH] + swayPitch, roll = spring[ROLL] + swayRoll;
        float cy = (float) Math.cos(yaw), sy = (float) Math.sin(yaw), cp = (float) Math.cos(pitch), sp = (float) Math.sin(pitch), cr = (float) Math.cos(roll), sr = (float) Math.sin(roll);
        for (int n = 0; n < corner.length / 3; n++) {
            int ring = n / sides, k = n % sides;
            double angle = 2 * Math.PI * (k + (ring == 1 ? 0.5 : 0) + 0.5) / sides - Math.PI / 2;
            float even = 1 - 0.06f * left;
            float x = (float) Math.cos(angle) * RADIUS[ring] * narrow * even + rough[3 * n] * left, y = (float) Math.sin(angle) * RADIUS[ring] * even + rough[3 * n + 1] * left,
                    z = DEPTH[ring] + rough[3 * n + 2] * left;
            float x1 = x * cr - y * sr, y1 = x * sr + y * cr;
            float x2 = x1 * cy + z * sy, z2 = z * cy - x1 * sy;
            float y3 = y1 * cp + z2 * sp, z3 = z2 * cp - y1 * sp;
            float near = 1 / (1 - 0.16f * z3);
            corner[3 * n] = x2 * near;
            corner[3 * n + 1] = y3 * near;
            corner[3 * n + 2] = z3;
        }
    }

    @Override protected void onDraw(Canvas c) {
        float size = Math.min(getWidth(), getHeight()) * 0.42f * (1 + Math.max(-0.5f, spring[SIZE])), cx = getWidth() / 2f, cy = getHeight() / 2f + lift * getHeight();
        if (size <= 0) return;
        turnCorners();
        float full = Math.min(getWidth(), getHeight()) * 0.49f;
        if (shown > 0) {  // a cut stone throws some colour around it
            if (glow == null || glowSize != full) {
                int strong = Color.HSVToColor(light < -.2f ? 60 : 105, new float[] {hue, saturation, 1});
                glow = new RadialGradient(0, 0, full, new int[] {strong, strong, strong & 0xFFFFFF}, new float[] {0, .5f, 1}, Shader.TileMode.CLAMP);
                glowSize = full;
            }
            c.save();
            c.translate(cx, cy);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xFF000000);
            paint.setAlpha((int) (255 * shown));
            paint.setShader(glow);
            c.drawCircle(0, 0, full, paint);
            paint.setShader(null);
            c.restore();
        }
        c.save();
        c.translate(cx, cy);
        for (int n = 0; n < facets.length; n++) face(c, size, n);
        c.restore();
    }

    private void face(Canvas c, float size, int n) {
        // The direction the facet looks in, from all its corners, because a rough one is not quite flat.
        int[] f = facets[n];
        float nx = 0, ny = 0, nz = 0, mx = 0, my = 0, mz = 0;
        for (int k = 0; k < f.length; k++) {
            int a = 3 * f[k], b = 3 * f[(k + 1) % f.length];
            nx += (corner[a + 1] - corner[b + 1]) * (corner[a + 2] + corner[b + 2]);
            ny += (corner[a + 2] - corner[b + 2]) * (corner[a] + corner[b]);
            nz += (corner[a] - corner[b]) * (corner[a + 1] + corner[b + 1]);
            mx += corner[a];
            my += corner[a + 1];
            mz += corner[a + 2];
        }
        float length = (float) Math.sqrt(nx * nx + ny * ny + nz * nz);
        if (length < 1e-6f) return;
        if (nx * mx + ny * my + nz * (mz + 0.15f * f.length) < 0) length = -length;  // always outwards
        nx /= length;
        ny /= length;
        nz /= length;
        if (nz <= 0) return;  // looks away from us

        boolean isCut = shown >= 1 || order[n] < shown * order.length;
        if (!isCut) flash[n] = -1;
        else if (flash[n] < 0) flash[n] = Motion.allowed() && target > shown ? 1 : 0;  // it was cut just now
        float lit = nx * LX + ny * LY + nz * LZ, value, sat, h = hue;
        if (isCut) {
            value = 0.70f + 0.36f * lit + (grain[n] - 0.5f) * 0.20f + light;
            sat = saturation * (1 - 0.55f * Math.max(0, lit)) + (value < 0.6f && saturation > 0.2f ? 0.10f : 0);
            float glint = Math.max(0, nx * HX + ny * HY + nz * HZ);
            glint *= glint; glint *= glint; glint *= glint; glint *= glint;  // only a small angle shines
            float white = Math.min(1, glint * 0.75f + Math.max(0, flash[n]) * 0.9f);
            sat *= 1 - white;
            value += white * 0.5f;
            h = hue + (grain[n] - 0.5f) * 16;
        } else {
            value = 0.52f + 0.20f * lit + (grain[n] - 0.5f) * 0.08f;
            sat = 0.20f;
            h = 226;
        }
        hsv[0] = (h + 360) % 360;
        hsv[1] = clamp(sat);
        hsv[2] = clamp(value);
        path.rewind();
        for (int k = 0; k < f.length; k++) {
            float px = corner[3 * f[k]] * size, py = corner[3 * f[k] + 1] * size;
            if (k == 0) path.moveTo(px, py); else path.lineTo(px, py);
        }
        path.close();
        paint.setColor(Color.HSVToColor(hsv));
        paint.setStyle(Paint.Style.FILL_AND_STROKE);  // the thin edge closes the gaps between facets
        paint.setStrokeWidth(1);
        c.drawPath(path, paint);
        if (!isCut) return;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(size * 0.006f);
        paint.setColor(0x50FFFFFF);
        c.drawPath(path, paint);
    }
    private static float clamp(float v) { return Math.max(0, Math.min(1, v)); }
}
