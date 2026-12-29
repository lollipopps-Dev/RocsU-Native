package dev.rocsu.app;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Rect;
import android.view.MotionEvent;
import android.view.View;
import android.view.animation.DecelerateInterpolator;
import android.widget.ScrollView;

/** A list that glides, so the selected button stays near the middle. Android's own list jumps. */
class GlideScroll extends ScrollView {
    private ValueAnimator glide;

    GlideScroll(Context c) { super(c); setFocusable(false); }

    @Override protected int computeScrollDeltaToGetChildRectOnScreen(Rect r) { return 0; }  // we do that ourselves
    @Override public void requestChildFocus(View child, View focused) {
        super.requestChildFocus(child, focused);
        boolean first = !isLaidOut();
        post(() -> to(focused, first));
    }
    private void to(View v, boolean atOnce) {
        if (getChildCount() == 0 || !v.isAttachedToWindow()) return;
        Rect r = new Rect(0, 0, v.getWidth(), v.getHeight());
        offsetDescendantRectToMyCoords(v, r);  // the place in the whole list
        int max = Math.max(0, getChildAt(0).getHeight() + getPaddingTop() + getPaddingBottom() - getHeight());
        int want = Math.max(0, Math.min(max, r.centerY() - getHeight() / 2));
        if (glide != null) glide.cancel();
        if (atOnce || !Motion.allowed()) { scrollTo(0, want); return; }
        glide = ValueAnimator.ofInt(getScrollY(), want);
        glide.setDuration(280);
        glide.setInterpolator(new DecelerateInterpolator(2));
        glide.addUpdateListener(a -> scrollTo(0, (int) a.getAnimatedValue()));
        glide.start();
    }
    @Override public boolean onInterceptTouchEvent(MotionEvent e) { if (glide != null) glide.cancel(); return super.onInterceptTouchEvent(e); }
}
