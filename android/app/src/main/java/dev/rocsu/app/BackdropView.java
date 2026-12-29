package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.View;
import java.util.Random;

/** The background: layers of lapis with flecks of gold along the seams. Drawn once, it does not move. */
class BackdropView extends View {
    private static final int[] LAYERS = {0xFF24358A, 0xFF1F2E7B, 0xFF1A2769, 0xFF162158, 0xFF121B49};
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    BackdropView(Context c) { super(c); }

    @Override protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight(), unit = Math.max(w, h);
        Random r = new Random(11);  // always the same stone
        c.drawColor(LAYERS[0]);
        paint.setStyle(Paint.Style.FILL);
        for (int n = 1; n < LAYERS.length; n++) {
            Path layer = new Path();
            final int steps = 9;
            float[] seam = new float[steps + 1];
            for (int k = 0; k <= steps; k++) seam[k] = h * (0.27f * n - 0.12f) + (0.5f - k / (float) steps) * h * 0.55f + (r.nextFloat() - 0.5f) * h * 0.09f;
            layer.moveTo(0, h);
            for (int k = 0; k <= steps; k++) layer.lineTo(w * k / steps, seam[k]);
            layer.lineTo(w, h);
            layer.close();
            paint.setColor(LAYERS[n]);
            c.drawPath(layer, paint);
            for (int k = 0; k < 26; k++) {
                float x = r.nextFloat() * steps;
                int at = Math.min(steps - 1, (int) x);
                float y = seam[at] + (seam[at + 1] - seam[at]) * (x - at) + (float) r.nextGaussian() * h * 0.022f, size = unit * (0.0008f + r.nextFloat() * r.nextFloat() * 0.0030f);
                paint.setColor(Look.GOLD);
                paint.setAlpha((60 + r.nextInt(130)) / (x > steps * 0.42f ? 3 : 1));  // quieter behind the words
                Path fleck = new Path();
                fleck.moveTo(w * x / steps - size, y);
                fleck.lineTo(w * x / steps + size * 0.3f, y - size * (0.6f + r.nextFloat()));
                fleck.lineTo(w * x / steps + size * 1.4f, y + size * 0.4f);
                fleck.lineTo(w * x / steps, y + size);
                fleck.close();
                c.drawPath(fleck, paint);
            }
        }
    }
}
