package dev.rocsu.app;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.drawable.Drawable;

/** The small pictures on cards. All drawn by us, on a field of 24 x 24, with the straight lines and cut corners of the rest. */
class Sign extends Drawable {
    enum Kind { BUILD, CHECK, ROCK, FILES, LOG, FOLDERS, UPDATE, CLOCK, SCREENS, DEVICE, PICTURE, PROGRAMS, ABOUT, GAUGE, PAD, SLIDERS, PAUSE, STOP, PLAY, SAVE, SOUND, MUSIC, GAMEPAD, SHELF }
    private static final String[] LINES = {  // lines: x y x y ...; a "z" closes a shape
        "4 9 9 4 16 4 13 7 15 9 12 12 9 9 7 11z 12 11 20 19 18 21 10 13",
        "4 6 6 8 9 4;12 6 20 6;4 13 6 15 9 11;12 13 20 13;5 19 8 19;12 19 20 19",
        "8 4 16 4 21 10 12 21 3 10z;3 10 21 10;8 4 9 10 12 21 15 10 16 4",
        "6 3 14 3 19 8 19 21 6 21z;14 3 14 8 19 8;9 13 16 13;9 17 16 17",
        "4 5 20 5;4 10 16 10;4 15 20 15;4 20 12 20",
        "3 6 10 6 12 8 21 8 21 19 3 19z;3 11 21 11",
        "12 3 12 15;7 10 12 15 17 10;4 17 4 21 20 21 20 17",
        "8 3 16 3 21 8 21 16 16 21 8 21 3 16 3 8z;12 7 12 12 16 15",
        "4 3 20 3 20 11 4 11z;7 14 17 14 17 21 7 21z",
        "7 7 17 7 17 17 7 17z;10 7 10 3;14 7 14 3;10 17 10 21;14 17 14 21;7 10 3 10;7 14 3 14;17 10 21 10;17 14 21 14",
        "3 4 21 4 21 20 3 20z;6 17 12 8 18 17z",
        "4 4 20 4 20 20 4 20z;10 8 16 12 10 16z",
        "8 3 16 3 21 8 21 16 16 21 8 21 3 16 3 8z;12 11 12 17;12 7 12 7.6",
        "3 18 3 12 8 6 16 6 21 12 21 18z;12 15 16 10",
        "6 7 18 7 21 11 21 18 17 18 15 15 9 15 7 18 3 18 3 11z;8 9 8 13;6 11 10 11;16 11 16 11.6",
        "4 7 20 7;4 17 20 17;14 4 17 4 17 10 14 10z;7 14 10 14 10 20 7 20z",
        "8 5 8 19;16 5 16 19",
        "7 5 19 5 19 17 17 19 5 19 5 7z",
        "8 4 19 12 8 20z",
        "4 4 17 4 20 7 20 20 4 20z;8 4 8 9 15 9 15 4;8 20 8 14 16 14 16 20",
        "3 9 7 9 12 4 12 20 7 15 3 15z;15 9 17 12 15 15;18 6 21 12 18 18",
        "9 18 9 5 20 3 20 16;9 9 20 7;4 18 6 15 9 15 9 18 7 21 5 21z;15 16 17 13 20 13 20 16 18 19 16 19z",
        "2 6 22 6 22 18 2 18z;7 8 17 8 17 16 7 16z;4 11 5 11;19 11 20 11;19 14 20 14",
        "3 4 10 4 10 11 3 11z;14 4 21 4 21 11 14 11z;3 15 21 15;3 20 21 20"
    };
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final int size;

    Sign(Kind kind, int color, int size) {
        this.size = size;
        paint.setColor(color);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeJoin(Paint.Join.MITER);
        paint.setStrokeCap(Paint.Cap.SQUARE);
        float u = size / 24f;
        paint.setStrokeWidth(1.7f * u);
        for (String part : LINES[kind.ordinal()].replace("z ", "z;").split(";")) {
            String[] n = part.replace("z", "").trim().split(" ");
            for (int k = 0; k + 1 < n.length; k += 2) {
                float x = Float.parseFloat(n[k]) * u, y = Float.parseFloat(n[k + 1]) * u;
                if (k == 0) path.moveTo(x, y); else path.lineTo(x, y);
            }
            if (part.endsWith("z")) path.close();
        }
    }
    @Override public void draw(Canvas c) {
        c.save();
        c.translate(getBounds().exactCenterX() - size / 2f, getBounds().exactCenterY() - size / 2f);
        c.drawPath(path, paint);
        c.restore();
    }
    @Override public int getIntrinsicWidth() { return size; }
    @Override public int getIntrinsicHeight() { return size; }
    @Override public void setAlpha(int a) { paint.setAlpha(a); }
    @Override public void setColorFilter(ColorFilter f) { paint.setColorFilter(f); }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
}
