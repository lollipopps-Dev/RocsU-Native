package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Random;

/**
 * Rocks that drift through the dark, each in its own direction, each tumbling around its own axis. They are real 3D shapes.
 * All of them go to the graphics chip in one piece, because this runs on every frame.
 */
class RocksView extends View {
    private static final float LX = -0.54f, LY = -0.66f, LZ = 0.52f;  // the light, as on the game's stone
    private static final int DEEP = 0xFF18235F, LIT = 0xFF6C82D8, DARK = 0xFF141C50;

    private static final class Rock {
        float[] corner;             // x, y, z of every corner; the rock is about 1 wide
        int[] face;                 // three corners each
        float[] grain;              // every face is a little lighter or darker
        int vein = -1;              // a face of gold, or none
        float x, y, speedX, speedY, size, near, turn, start;
        float ax, ay, az;           // the axis it tumbles around
    }
    private final List<Rock> rocks = new ArrayList<>();
    private final Paint paint = new Paint();
    private final float[] points, turned;
    private final int[] colors;
    private float time, px, py;

    RocksView(Context c, int count) {
        super(c);
        Random r = new Random(41);  // always the same rocks
        int faces = 0, corners = 0;
        for (int k = 0; k < count; k++) {
            Rock a = rock(r, k >= count * 0.55f);
            float depth = k / (float) (count - 1);  // far ones first, so near ones pass in front
            a.near = 0.25f + 0.75f * depth * depth;
            a.size = 0.012f + 0.062f * a.near * (0.75f + 0.5f * r.nextFloat());
            a.x = (k * 0.618034f + 0.08f * r.nextFloat()) % 1;  // spread out, never in a pattern
            a.y = (k * 0.381966f * 1.7f + 0.2f * r.nextFloat()) % 1;
            double way = r.nextFloat() * 2 * Math.PI;
            float speed = (0.006f + 0.010f * r.nextFloat()) * (0.5f + a.near);
            a.speedX = (float) Math.cos(way) * speed;
            a.speedY = (float) Math.sin(way) * speed * 1.4f;
            a.turn = (0.10f + 0.22f * r.nextFloat()) * (r.nextBoolean() ? 1 : -1);
            a.start = r.nextFloat() * 6.28f;
            float ax = r.nextFloat() - 0.5f, ay = r.nextFloat() - 0.5f, az = (r.nextFloat() - 0.5f) * 0.6f, l = (float) Math.sqrt(ax * ax + ay * ay + az * az) + 1e-4f;
            a.ax = ax / l; a.ay = ay / l; a.az = az / l;
            rocks.add(a);
            faces += a.face.length / 3;
            corners = Math.max(corners, a.corner.length);
        }
        points = new float[faces * 6];
        colors = new int[faces * 3];
        turned = new float[corners];
    }
    @Override public boolean hasOverlappingRendering() { return false; }

    /** A ball of triangles, dented, with some flat breaks, and not equally long in all directions. */
    private static Rock rock(Random r, boolean fine) {
        final float g = 1.618034f;
        float[] v = {-1, g, 0, 1, g, 0, -1, -g, 0, 1, -g, 0, 0, -1, g, 0, 1, g, 0, -1, -g, 0, 1, -g, g, 0, -1, g, 0, 1, -g, 0, -1, -g, 0, 1};
        int[] f = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
        if (fine) {  // every triangle becomes four
            java.util.HashMap<Integer, Integer> middle = new java.util.HashMap<>();
            float[] more = Arrays.copyOf(v, 42 * 3);
            int[] out = new int[f.length * 4], next = {12};
            for (int k = 0, o = 0; k < f.length; k += 3) {
                int[] m = new int[3];
                for (int e = 0; e < 3; e++) {
                    int a = f[k + e], b = f[k + (e + 1) % 3], key = Math.min(a, b) * 64 + Math.max(a, b);
                    if (!middle.containsKey(key)) {
                        for (int d = 0; d < 3; d++) more[3 * next[0] + d] = (more[3 * a + d] + more[3 * b + d]) / 2;
                        middle.put(key, next[0]++);
                    }
                    m[e] = middle.get(key);
                }
                for (int n : new int[] {f[k], m[0], m[2], f[k + 1], m[1], m[0], f[k + 2], m[2], m[1], m[0], m[1], m[2]}) out[o++] = n;
            }
            v = more;
            f = out;
        }
        float[] cut = new float[5 * 4];
        for (int k = 0; k < cut.length; k += 4) {
            float x = r.nextFloat() - 0.5f, y = r.nextFloat() - 0.5f, z = r.nextFloat() - 0.5f, l = (float) Math.sqrt(x * x + y * y + z * z) + 1e-4f;
            cut[k] = x / l; cut[k + 1] = y / l; cut[k + 2] = z / l;
            cut[k + 3] = 0.58f + 0.25f * r.nextFloat();
        }
        float sx = 0.80f + 0.35f * r.nextFloat(), sy = 0.68f + 0.30f * r.nextFloat();
        for (int k = 0; k < v.length; k += 3) {
            float l = (float) Math.sqrt(v[k] * v[k] + v[k + 1] * v[k + 1] + v[k + 2] * v[k + 2]), to = (0.84f + 0.26f * r.nextFloat()) / l;
            for (int d = 0; d < 3; d++) v[k + d] *= to;
            for (int n = 0; n < cut.length; n += 4) {
                float over = v[k] * cut[n] + v[k + 1] * cut[n + 1] + v[k + 2] * cut[n + 2] - cut[n + 3];
                if (over > 0) for (int d = 0; d < 3; d++) v[k + d] -= over * cut[n + d];
            }
            v[k] *= sx;
            v[k + 1] *= sy;
        }
        Rock a = new Rock();
        a.corner = v;
        a.face = f;
        a.grain = new float[f.length / 3];
        for (int k = 0; k < a.grain.length; k++) a.grain[k] = r.nextFloat() - 0.5f;
        if (r.nextInt(3) > 0) a.vein = r.nextInt(a.grain.length);
        return a;
    }

    /** x and y: how far a button pushed everything. It also tips the rocks. */
    void tick(float t, float x, float y) { time = t; px = x; py = y; invalidate(); }

    @Override protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight(), unit = Math.max(w, h);
        int n = 0;
        for (Rock a : rocks) {
            float size = a.size * unit, wide = w + 2.6f * size, high = h + 2.6f * size;  // it leaves on one side and comes back on the other
            float x = fraction(a.x + a.speedX * time) * wide - 1.3f * size + px * w * 0.05f * a.near, y = fraction(a.y + a.speedY * time) * high - 1.3f * size + py * h * 0.07f * a.near;
            n = draw(a, x, y, size, a.start + a.turn * time + (px - py) * 0.9f, n);
        }
        if (n > 0) c.drawVertices(Canvas.VertexMode.TRIANGLES, n * 2, points, 0, null, 0, colors, 0, null, 0, 0, paint);
    }

    private int draw(Rock a, float x, float y, float size, float angle, int n) {
        float s = (float) Math.sin(angle), o = (float) Math.cos(angle), i = 1 - o, ax = a.ax, ay = a.ay, az = a.az;
        float m0 = o + ax * ax * i, m1 = ax * ay * i - az * s, m2 = ax * az * i + ay * s, m3 = ay * ax * i + az * s, m4 = o + ay * ay * i, m5 = ay * az * i - ax * s, m6 = az * ax * i - ay * s, m7 = az * ay * i + ax * s, m8 = o + az * az * i;
        float[] v = a.corner, t = turned;
        for (int k = 0; k < v.length; k += 3) {
            t[k] = m0 * v[k] + m1 * v[k + 1] + m2 * v[k + 2];
            t[k + 1] = m3 * v[k] + m4 * v[k + 1] + m5 * v[k + 2];
            t[k + 2] = m6 * v[k] + m7 * v[k + 1] + m8 * v[k + 2];
        }
        for (int k = 0; k < a.face.length; k += 3) {
            int p = 3 * a.face[k], q = 3 * a.face[k + 1], r = 3 * a.face[k + 2];
            float ux = t[q] - t[p], uy = t[q + 1] - t[p + 1], uz = t[q + 2] - t[p + 2], vx = t[r] - t[p], vy = t[r + 1] - t[p + 1], vz = t[r + 2] - t[p + 2];
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            if (nz <= 0) continue;  // looks away from us
            float lit = (nx * LX + ny * LY + nz * LZ) / (float) Math.sqrt(nx * nx + ny * ny + nz * nz);
            float light = Math.max(0, Math.min(1, 0.36f + 0.46f * lit + 0.10f * a.grain[k / 3]));
            int color = Look.mix(DARK, LIT, light);
            if (k / 3 == a.vein) color = Look.mix(color, Look.GOLD, 0.25f + 0.35f * light);
            color = Look.mix(DEEP, color, 0.30f + 0.36f * a.near) | 0xFF000000;  // far ones fade into the dark
            for (int j = 0, e = p; j < 3; j++, e = j == 1 ? q : r) {
                points[2 * n] = x + t[e] * size;
                points[2 * n + 1] = y + t[e + 1] * size;
                colors[n++] = color;
            }
        }
        return n;
    }
    private static float fraction(float v) { return v - (float) Math.floor(v); }
}
