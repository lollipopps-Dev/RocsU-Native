package dev.rocsu.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/** A small button with a drawn picture, for the bar at the top right. */
class BarButton extends View {
    enum Icon { GRID, SHELF, ADD, MORE }
    private Icon icon;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    BarButton(Context c, Icon i, String name, Runnable action) {
        super(c);
        set(i, name);
        setFocusable(true);
        setClickable(true);
        setDefaultFocusHighlightEnabled(false);
        setBackground(new Look.Cut(Look.dp(c, 9), Look.dp(c, 3), 0x24FFFFFF, 0x4DFFFFFF, Look.GOLD));
        setOnClickListener(v -> action.run());
    }
    void set(Icon i, String name) { icon = i; setContentDescription(name); setTooltipText(name); invalidate(); }

    @Override protected void onDraw(Canvas c) {
        float u = Look.dp(getContext(), 1), x = getWidth() / 2f, y = getHeight() / 2f;
        paint.setColor(Look.QUARTZ);
        switch (icon) {
            case GRID: for (int k = 0; k < 4; k++) box(c, x + (k % 2 == 0 ? -5.2f : 5.2f) * u, y + (k < 2 ? -5.2f : 5.2f) * u, 3.9f * u, 3.9f * u); break;
            case SHELF: box(c, x, y, 5.4f * u, 7.5f * u); box(c, x - 10 * u, y, 2 * u, 5 * u); box(c, x + 10 * u, y, 2 * u, 5 * u); break;
            case ADD: box(c, x, y, 8.5f * u, 1.4f * u); box(c, x, y, 1.4f * u, 8.5f * u); break;
            case MORE: for (int k = -1; k < 2; k++) box(c, x, y + k * 6 * u, 8.5f * u, 1.2f * u); break;
        }
    }
    private void box(Canvas c, float x, float y, float w, float h) { c.drawRect(x - w, y - h, x + w, y + h, paint); }
}
